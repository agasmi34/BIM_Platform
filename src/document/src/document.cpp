#include "bim/document/document.hpp"

#include "bim/dependency_graph/dependency_graph.hpp"
#include "bim/persistence/document_store.hpp"
#include "bim/transactions/journal.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// P1-T002 Document Runtime & Dependency Recompute - implementation of
// bim::document (Architecture Gate BIM-AG-P1-T002; Implementation Brief
// P1-T002-IB), extended by P1-T003 (Architecture Gate BIM-AG-P1-T003 sections
// 5, 6 and 8) with deletion and the two ordered list reads.
//
// Everything graph-related lives in this file only. The public header never
// names a runtime graph type; ElementId is the only identity a caller sees.
//
// Strong atomicity: every mutation copies the whole committed runtime into a
// private staged State, performs every step (validation, runtime identity
// registration, graph mutation, recompute planning, derived-geometry
// evaluation, graph recompute commit) against that staged copy, and replaces
// the live State by a noexcept pointer move only after the complete operation
// succeeded and the runtime invariants hold. A failure at any step - a
// project-owned failure code or a contained exception - simply discards the
// staged copy, so no live container, mapping, graph revision, geometry-cache
// entry or identity-allocator value is ever changed before success. There is
// no mutate-then-rollback path anywhere.
//
// P1-T004 extends the same law to two more things. (1) Journal coordination:
// every successful production mutation prepares exactly one pending journal
// transaction - one record, its kind naming the mutation, its payload the 16
// bytes of the affected ElementId, its id a freshly generated canonical UUID-v4
// text - inside the SAME staged State, so the pending queue is published (or
// discarded) together with the domain state and a failed mutation leaves no
// journal trace. (2) Lifecycle: Save hands the committed state and the pending
// queue to the persistence layer in one atomic durable step and clears the
// queue only after that step succeeded; Open builds a complete document from the
// loaded authoritative state on the side and publishes it by the same noexcept
// pointer move. The journal is audit / transaction-boundary data only: it is
// never replayed, it is not authoritative state and it is not undo/redo. This
// file is the only place that names persistence or transaction types; neither
// appears in the public header.
//
// P1-VS2-T002 (Architecture Gate BIM-AG-P1-VS2-T002) adds hosted Door and Window
// ownership to the same staged State, with the same law. A Door or Window owns
// one private runtime node and one ExplicitSemantic hosted -> StraightWall edge;
// there is never a StraightWall -> hosted edge, an opening pseudo-node or a
// derived node. A hosted node has no geometry of its own, but it is a valid
// planned node, and its dirtiness propagates downstream to the host wall, which
// is then re-evaluated. Hosting rules (strict fit, strict separation) are exact
// comparisons with no tolerance and are checked on the staged copy before any
// staged value is replaced; a wall edit revalidates every hosted child, so an
// invalid hosted result can never be published.
//
// P1-VS2-T004 (Persistence Schema v3) persists the hosted state: Save writes
// Levels, StraightWalls, Doors and Windows in one atomic step, and Open rebuilds
// them in that order through the same staged primitives (identity, host
// existence and kind, strict fit, conflict, graph edge, recompute). Every
// successful hosted mutation prepares exactly one pending journal transaction
// with one record, like the five frozen P1-T004 mutations; the four hosted
// kinds are appended below and a Door / Window delete uses the existing
// delete_element kind.

namespace bim::document {

namespace dg = bim::dependency_graph;

using bim::geometry_api::LinearExtrusionSpec;
using bim::geometry_api::Point3;
using bim::geometry_api::RectangleProfile3;
using bim::geometry_api::Vector3;
using bim::model::Door;
using bim::model::ElementId;
using bim::model::Level;
using bim::model::StraightWall;
using bim::model::ValidationCode;
using bim::model::Window;

namespace detail {

// The complete private runtime of one document. Copyable on purpose: the
// copy is the staging mechanism (every member is a value container or a
// copyable graph, so a copy shares nothing with the original).
struct State {
    std::map<ElementId, Level> levels;
    std::map<ElementId, StraightWall> walls;
    // Hosted openings (P1-VS2-T002). Each names a live wall as its host. They
    // have no cached geometry: only walls do.
    std::map<ElementId, Door> doors;
    std::map<ElementId, Window> windows;
    // Strict one-to-one runtime association between the durable ElementId and
    // the graph's runtime-only node identity. Levels, walls, Doors and Windows
    // share one ElementId namespace, so one pair of maps covers all four kinds.
    std::map<ElementId, dg::NodeId> element_to_node;
    std::map<dg::NodeId, ElementId> node_to_element;
    dg::DependencyGraph graph;
    std::map<ElementId, LinearExtrusionSpec> wall_geometry;
    // Next runtime node value to hand out. The first value is 1; zero is never
    // emitted. After the largest value is handed out the counter wraps to 0,
    // which marks the identity space exhausted: values are never reused.
    std::uint64_t next_node_value = 1;
    // Journal transactions prepared by successful mutations and not yet saved,
    // oldest first. It is part of the State on purpose: the whole-State staged
    // copy therefore stages it, and publication makes it visible atomically with
    // the domain state it describes. Never persisted as BIM state, never
    // replayed.
    std::vector<bim::transactions::JournalTransaction> pending_journal;
};

} // namespace detail

namespace {

[[nodiscard]] constexpr DocumentResult Fail(DocumentResultCode code) noexcept {
    return DocumentResult{.code = code, .validation = ValidationCode::Ok};
}

[[nodiscard]] constexpr DocumentResult FailInvalid(ValidationCode validation) noexcept {
    return DocumentResult{.code = DocumentResultCode::InvalidElement, .validation = validation};
}

[[nodiscard]] bool AllFinite(std::initializer_list<double> values) noexcept {
    for (const double value : values) {
        if (!std::isfinite(value)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool IsFiniteSpec(const LinearExtrusionSpec& spec) noexcept {
    const RectangleProfile3& p = spec.profile;
    return AllFinite({p.origin.x, p.origin.y, p.origin.z, p.u_axis.x, p.u_axis.y, p.u_axis.z,
                      p.v_axis.x, p.v_axis.y, p.v_axis.z, p.size_u, p.size_v, spec.direction.x,
                      spec.direction.y, spec.direction.z, spec.distance});
}

// Derives the neutral extrusion specification of a wall hosted by `level`
// (Architecture Gate section 12). Returns an empty optional when any derived
// scalar or vector component is not finite or the axis has no positive finite
// length. There is no tolerance and no clamping anywhere: an overflowing or
// non-finite intermediate is a failure, never a corrected value.
//
//   D = E - S, L = |D|, U = D / L, W = (0,0,1), V = W x U
//   origin = S - V * thickness / 2, at z = level.elevation + base_offset
//   u_axis = U, v_axis = V, size_u = L, size_v = thickness
//   direction = W, distance = height
[[nodiscard]] std::optional<LinearExtrusionSpec> DeriveWallGeometry(const StraightWall& wall,
                                                                    const Level& level) noexcept {
    const double dx = wall.end.x - wall.start.x;
    const double dy = wall.end.y - wall.start.y;
    if (!AllFinite({dx, dy})) {
        return std::nullopt;
    }

    // std::hypot avoids spurious intermediate overflow of dx*dx + dy*dy; a
    // genuinely unrepresentable length is still caught by the finiteness test.
    const double length = std::hypot(dx, dy);
    if (!std::isfinite(length) || !(length > 0.0)) {
        return std::nullopt;
    }

    const double ux = dx / length;
    const double uy = dy / length;
    if (!AllFinite({ux, uy})) {
        return std::nullopt;
    }

    // V = W x U with W = (0,0,1) and U = (ux, uy, 0):
    //   V = (0*0 - 1*uy, 1*ux - 0*0, 0*uy - 0*ux) = (-uy, ux, 0).
    // Written out so no signed zero is introduced into the z component.
    const double vx = 0.0 - uy;
    const double vy = ux - 0.0;
    if (!AllFinite({vx, vy})) {
        return std::nullopt;
    }

    // SideA is -V * thickness / 2 from the axis.
    const double half_thickness = wall.thickness / 2.0;
    const double offset_x = vx * half_thickness;
    const double offset_y = vy * half_thickness;
    if (!AllFinite({half_thickness, offset_x, offset_y})) {
        return std::nullopt;
    }

    const double origin_x = wall.start.x - offset_x;
    const double origin_y = wall.start.y - offset_y;
    const double base_z = level.elevation + wall.base_offset;
    if (!AllFinite({origin_x, origin_y, base_z})) {
        return std::nullopt;
    }

    const LinearExtrusionSpec spec{
        .profile = RectangleProfile3{.origin = Point3{origin_x, origin_y, base_z},
                                     .u_axis = Vector3{ux, uy, 0.0},
                                     .v_axis = Vector3{vx, vy, 0.0},
                                     .size_u = length,
                                     .size_v = wall.thickness},
        .direction = Vector3{0.0, 0.0, 1.0},
        .distance = wall.height,
    };
    if (!IsFiniteSpec(spec)) {
        return std::nullopt;
    }
    return spec;
}

// Hands out the next runtime node identity from the staged state. Fails
// (false) once the identity space is exhausted; the staged counter is left
// untouched on failure, and the live counter is never touched at all.
[[nodiscard]] bool AllocateNodeId(detail::State& state, dg::NodeId& out) noexcept {
    if (state.next_node_value == 0) {
        return false;
    }
    out = dg::NodeId{state.next_node_value};
    // Wraps to 0 after the largest value is issued: that is the deliberate
    // exhaustion marker (unsigned wrap-around is well defined).
    ++state.next_node_value;
    return true;
}

// Records the strict ElementId <-> node association in both directions.
[[nodiscard]] bool RegisterMapping(detail::State& state, const ElementId& id, dg::NodeId node) {
    const bool forward = state.element_to_node.emplace(id, node).second;
    const bool reverse = state.node_to_element.emplace(node, id).second;
    return forward && reverse;
}

[[nodiscard]] bool IsUsedElementId(const detail::State& state, const ElementId& id) {
    return state.levels.contains(id) || state.walls.contains(id) || state.doors.contains(id) ||
           state.windows.contains(id);
}

// --- hosted openings (P1-VS2-T002) ------------------------------------------

// Length of a wall's axis, computed exactly as DeriveWallGeometry computes it.
// Empty when the length is not finite or not positive, so a hosting comparison
// can never silently succeed against a degenerate wall.
[[nodiscard]] std::optional<double> WallAxisLength(const StraightWall& wall) noexcept {
    const double dx = wall.end.x - wall.start.x;
    const double dy = wall.end.y - wall.start.y;
    if (!AllFinite({dx, dy})) {
        return std::nullopt;
    }
    const double length = std::hypot(dx, dy);
    if (!std::isfinite(length) || !(length > 0.0)) {
        return std::nullopt;
    }
    return length;
}

// The shared, kind-independent view of an opening used by the hosting rules.
// `top` is the height of the opening's upper edge above the wall base: the door
// height, or sill_height + height for a window.
struct OpeningView {
    ElementId id;
    ElementId host_wall_id;
    double center_u = 0.0;
    double width = 0.0;
    double top = 0.0;
};

[[nodiscard]] OpeningView ViewOf(const Door& door) noexcept {
    return OpeningView{door.id, door.host_wall_id, door.center_u, door.width, door.height};
}

[[nodiscard]] OpeningView ViewOf(const Window& window) noexcept {
    return OpeningView{window.id, window.host_wall_id, window.center_u, window.width,
                       window.sill_height + window.height};
}

[[nodiscard]] bim::model::ValidationResult ValidateOpening(const Door& door) noexcept {
    return bim::model::ValidateDoor(door);
}

[[nodiscard]] bim::model::ValidationResult ValidateOpening(const Window& window) noexcept {
    return bim::model::ValidateWindow(window);
}

// The U interval [lo, hi] an opening occupies along its host wall.
struct UInterval {
    double lo = 0.0;
    double hi = 0.0;
};

[[nodiscard]] UInterval IntervalOf(const OpeningView& opening) noexcept {
    const double half = opening.width / 2.0;
    return UInterval{opening.center_u - half, opening.center_u + half};
}

// Strict fit inside `wall`: lo > 0, hi < axis length, top < wall height. Equality
// is invalid and there is no tolerance. Every comparison is written in the
// positive form, so a non-finite value (an overflowed sum, say) fails closed.
[[nodiscard]] bool OpeningFitsWall(const OpeningView& opening, const StraightWall& wall) noexcept {
    const std::optional<double> length = WallAxisLength(wall);
    if (!length.has_value()) {
        return false;
    }
    const UInterval interval = IntervalOf(opening);
    if (!AllFinite({interval.lo, interval.hi, opening.top, wall.height})) {
        return false;
    }
    return interval.lo > 0.0 && interval.hi < *length && opening.top < wall.height;
}

// Two openings on one wall are legal only when their U intervals are strictly
// separated: touching is a conflict, and so is any comparison that is not
// decidable (NaN), which keeps the rule fail-closed.
[[nodiscard]] bool StrictlySeparated(const UInterval& a, const UInterval& b) noexcept {
    return a.hi < b.lo || b.hi < a.lo;
}

// Calls `visit(const OpeningView&)` for every Door and Window hosted by
// `wall_id`, in the deterministic order Doors (ElementId ascending) then
// Windows (ElementId ascending).
template <typename Visitor>
void ForEachHostedOpening(const detail::State& state, const ElementId& wall_id, Visitor&& visit) {
    for (const auto& entry : state.doors) {
        if (entry.second.host_wall_id == wall_id) {
            visit(ViewOf(entry.second));
        }
    }
    for (const auto& entry : state.windows) {
        if (entry.second.host_wall_id == wall_id) {
            visit(ViewOf(entry.second));
        }
    }
}

// Whether `opening` is strictly separated from every other opening on its host
// wall. The opening itself (same ElementId, on an update) is never compared
// with itself.
[[nodiscard]] bool SeparatedFromOthers(const detail::State& state, const OpeningView& opening) {
    const UInterval mine = IntervalOf(opening);
    bool separated = true;
    ForEachHostedOpening(state, opening.host_wall_id, [&](const OpeningView& other) {
        if (other.id != opening.id && !StrictlySeparated(mine, IntervalOf(other))) {
            separated = false;
        }
    });
    return separated;
}

// Revalidates every opening hosted by `wall_id` against `wall` (the candidate
// wall of a wall edit, still unpublished): first every fit, then every pair
// separation. Returns Ok, HostedOpeningOutOfBounds or HostedOpeningConflict.
[[nodiscard]] DocumentResult
RevalidateHostedOn(const detail::State& state, const ElementId& wall_id, const StraightWall& wall) {
    std::vector<OpeningView> hosted;
    ForEachHostedOpening(state, wall_id,
                         [&hosted](const OpeningView& opening) { hosted.push_back(opening); });
    for (const OpeningView& opening : hosted) {
        if (!OpeningFitsWall(opening, wall)) {
            return Fail(DocumentResultCode::HostedOpeningOutOfBounds);
        }
    }
    for (std::size_t i = 0; i < hosted.size(); ++i) {
        for (std::size_t j = i + 1; j < hosted.size(); ++j) {
            if (!StrictlySeparated(IntervalOf(hosted[i]), IntervalOf(hosted[j]))) {
                return Fail(DocumentResultCode::HostedOpeningConflict);
            }
        }
    }
    return DocumentResult{};
}

// Resolves the host wall of an opening: Ok with the wall, ElementNotFound when
// the id names nothing, ElementKindMismatch when it names a non-wall element.
[[nodiscard]] DocumentResultCode ResolveHostWall(const detail::State& state,
                                                 const ElementId& host_wall_id,
                                                 const StraightWall*& out_wall) noexcept {
    const auto wall = state.walls.find(host_wall_id);
    if (wall != state.walls.end()) {
        out_wall = &wall->second;
        return DocumentResultCode::Ok;
    }
    return IsUsedElementId(state, host_wall_id) ? DocumentResultCode::ElementKindMismatch
                                                : DocumentResultCode::ElementNotFound;
}

// Strict fit, then strict separation, of `opening` against the staged state.
[[nodiscard]] DocumentResult CheckPlacement(const detail::State& state, const OpeningView& opening,
                                            const StraightWall& wall) {
    if (!OpeningFitsWall(opening, wall)) {
        return Fail(DocumentResultCode::HostedOpeningOutOfBounds);
    }
    if (!SeparatedFromOthers(state, opening)) {
        return Fail(DocumentResultCode::HostedOpeningConflict);
    }
    return DocumentResult{};
}

// The five frozen P1-T004 journal record kinds (Architecture Gate
// BIM-AG-P1-T004 section 12), one per production mutation, plus the four hosted
// kinds P1-VS2-T004 appends. Deleting a Door or Window uses the existing
// delete_element kind.
constexpr std::string_view kJournalKindAddLevel = "bim.document.add_level.v1";
constexpr std::string_view kJournalKindUpdateLevelElevation =
    "bim.document.update_level_elevation.v1";
constexpr std::string_view kJournalKindAddStraightWall = "bim.document.add_straight_wall.v1";
constexpr std::string_view kJournalKindUpdateStraightWall = "bim.document.update_straight_wall.v1";
constexpr std::string_view kJournalKindDeleteElement = "bim.document.delete_element.v1";
constexpr std::string_view kJournalKindAddDoor = "bim.document.add_door.v1";
constexpr std::string_view kJournalKindUpdateDoor = "bim.document.update_door.v1";
constexpr std::string_view kJournalKindAddWindow = "bim.document.add_window.v1";
constexpr std::string_view kJournalKindUpdateWindow = "bim.document.update_window.v1";

// Prepares the one pending journal transaction of a successful mutation on the
// staged state: a single record of `kind` whose payload is exactly the 16 bytes
// of the affected ElementId, under a freshly generated canonical UUID-v4
// transaction id from the project ElementId generator. Returns false - and
// appends nothing - when the generator cannot supply an identity; the caller
// then rejects the complete mutation. Allocation failure throws, which
// RunStaged contains.
[[nodiscard]] bool AppendPendingJournal(detail::State& state, std::string_view kind,
                                        const ElementId& target) {
    const std::optional<ElementId> transaction_id = bim::model::GenerateElementId();
    if (!transaction_id.has_value()) {
        return false;
    }
    bim::transactions::JournalRecord record;
    record.kind = std::string(kind);
    record.payload.reserve(target.bytes.size());
    for (const std::uint8_t byte : target.bytes) {
        record.payload.push_back(static_cast<std::byte>(byte));
    }
    bim::transactions::JournalTransaction transaction;
    transaction.id = bim::model::ToString(*transaction_id);
    transaction.records.push_back(std::move(record));
    state.pending_journal.push_back(std::move(transaction));
    return true;
}

// Evaluates every planned node in BuildRecomputePlan() order, then - only
// after every evaluation succeeded - commits the graph recompute and
// replaces the staged geometry-cache entries. No partial commit is ever
// issued: any evaluation failure returns before CommitRecompute() is called.
[[nodiscard]] DocumentResult RecomputeStaged(detail::State& state) {
    const dg::RecomputePlan plan = state.graph.BuildRecomputePlan();

    std::vector<dg::NodeEvaluationOutcome> outcomes;
    outcomes.reserve(plan.nodes.size());
    std::vector<std::pair<ElementId, LinearExtrusionSpec>> derived;
    derived.reserve(plan.nodes.size());

    for (const dg::NodeId node : plan.nodes) {
        const auto element = state.node_to_element.find(node);
        if (element == state.node_to_element.end()) {
            return Fail(DocumentResultCode::RecomputeFailed);
        }
        // A planned node is a StraightWall (evaluated below) or a hosted Door /
        // Window, which has no derived geometry of its own: evaluating it is a
        // trivially successful no-op whose only effect is that its dirtiness
        // propagated to the host wall. Anything else is inconsistent state.
        const auto wall = state.walls.find(element->second);
        if (wall == state.walls.end()) {
            if (!state.doors.contains(element->second) &&
                !state.windows.contains(element->second)) {
                return Fail(DocumentResultCode::RecomputeFailed);
            }
            outcomes.push_back(
                dg::NodeEvaluationOutcome{.node = node, .status = dg::EvaluationStatus::Success});
            continue;
        }
        const auto level = state.levels.find(wall->second.level_id);
        if (level == state.levels.end()) {
            return Fail(DocumentResultCode::RecomputeFailed);
        }
        const std::optional<LinearExtrusionSpec> spec =
            DeriveWallGeometry(wall->second, level->second);
        if (!spec.has_value()) {
            return Fail(DocumentResultCode::DerivedGeometryInvalid);
        }
        derived.emplace_back(element->second, *spec);
        outcomes.push_back(
            dg::NodeEvaluationOutcome{.node = node, .status = dg::EvaluationStatus::Success});
    }

    const dg::GraphResult commit = state.graph.CommitRecompute(plan, outcomes);
    // An empty plan is valid (nothing was dirty) and the graph reports it as
    // NoChange; a non-empty plan must commit cleanly.
    const bool commit_ok =
        plan.nodes.empty() ? commit.code == dg::GraphResultCode::NoChange : commit.ok();
    if (!commit_ok) {
        return Fail(DocumentResultCode::RecomputeFailed);
    }

    for (const auto& [wall_id, spec] : derived) {
        state.wall_geometry.insert_or_assign(wall_id, spec);
    }
    return DocumentResult{};
}

// Verifies the runtime invariants of a staged state before it is published:
// disjoint Level / wall / Door / Window namespaces; a strict reciprocal one-to-one
// ElementId <-> node mapping covering every element; one graph node per element,
// all Clean; exactly the semantic edge set - one ExplicitSemantic Level -> wall
// edge per wall and one ExplicitSemantic hosted -> wall edge per Door and Window,
// and nothing else (no reverse host edge, no pseudo-node); one cached geometry
// entry per wall (none for a Level or an opening); and every opening hosted by a
// live wall.
[[nodiscard]] bool InvariantsHold(const detail::State& state) {
    const std::size_t element_count =
        state.levels.size() + state.walls.size() + state.doors.size() + state.windows.size();
    if (state.element_to_node.size() != element_count ||
        state.node_to_element.size() != element_count ||
        state.wall_geometry.size() != state.walls.size()) {
        return false;
    }

    const auto mapped_both_ways = [&state](const ElementId& id) {
        const auto forward = state.element_to_node.find(id);
        if (forward == state.element_to_node.end() || !forward->second.is_valid()) {
            return false;
        }
        const auto reverse = state.node_to_element.find(forward->second);
        return reverse != state.node_to_element.end() && reverse->second == id;
    };

    // The expected semantic edge set, as (upstream, downstream) node pairs.
    std::set<std::pair<dg::NodeId, dg::NodeId>> expected_edges;
    const auto expect_edge = [&](const ElementId& upstream_id, const ElementId& downstream_id) {
        const auto upstream = state.element_to_node.find(upstream_id);
        const auto downstream = state.element_to_node.find(downstream_id);
        if (upstream == state.element_to_node.end() || downstream == state.element_to_node.end()) {
            return false;
        }
        return expected_edges.emplace(upstream->second, downstream->second).second;
    };

    for (const auto& [id, level] : state.levels) {
        if (level.id != id || state.walls.contains(id) || state.doors.contains(id) ||
            state.windows.contains(id) || !mapped_both_ways(id) ||
            state.wall_geometry.contains(id)) {
            return false;
        }
    }
    for (const auto& [id, wall] : state.walls) {
        if (wall.id != id || state.doors.contains(id) || state.windows.contains(id) ||
            !state.levels.contains(wall.level_id) || !mapped_both_ways(id) ||
            !state.wall_geometry.contains(id) || !expect_edge(wall.level_id, id)) {
            return false;
        }
    }
    for (const auto& [id, door] : state.doors) {
        if (door.id != id || state.windows.contains(id) ||
            !state.walls.contains(door.host_wall_id) || !mapped_both_ways(id) ||
            state.wall_geometry.contains(id) || !expect_edge(id, door.host_wall_id)) {
            return false;
        }
    }
    for (const auto& [id, window] : state.windows) {
        if (window.id != id || !state.walls.contains(window.host_wall_id) ||
            !mapped_both_ways(id) || state.wall_geometry.contains(id) ||
            !expect_edge(id, window.host_wall_id)) {
            return false;
        }
    }

    const dg::GraphSnapshot snapshot = state.graph.Snapshot();
    if (snapshot.nodes.size() != element_count || snapshot.edges.size() != expected_edges.size()) {
        return false;
    }
    for (const dg::SnapshotNode& node : snapshot.nodes) {
        if (node.state != dg::NodeState::Clean || !state.node_to_element.contains(node.id)) {
            return false;
        }
    }
    for (const dg::SnapshotEdge& edge : snapshot.edges) {
        if (edge.provenance != dg::DependencyProvenance::ExplicitSemantic ||
            !expected_edges.contains({edge.upstream, edge.downstream})) {
            return false;
        }
    }
    return true;
}

// Removes the strict ElementId <-> node association of one element from both
// directions of the staged state. The allocator is not touched: a removed node
// identity is retired for good and is never handed out again.
[[nodiscard]] bool UnregisterMapping(detail::State& state, const ElementId& id) {
    const auto forward = state.element_to_node.find(id);
    if (forward == state.element_to_node.end()) {
        return false;
    }
    const bool reverse_erased = state.node_to_element.erase(forward->second) == 1;
    state.element_to_node.erase(forward);
    return reverse_erased;
}

// Replaces the staged graph by a freshly constructed one built only from the
// surviving staged state (Architecture Gate BIM-AG-P1-T003 section 6, extended
// by BIM-AG-P1-VS2-T002 with the hosted -> wall edges). The
// graph has no node-removal operation and gets none: after a deletion a new
// private graph is registered from the surviving identity mapping and the
// surviving Level -> StraightWall relationships. Every survivor is registered
// under the runtime node identity it already has - no identity is allocated,
// so next_node_value is neither read nor written here, and the node identity
// of a deleted element is not among the survivors and is never reused. Every
// surviving wall receives exactly one ExplicitSemantic Level -> wall edge, the
// same edge AddStraightWallStaged() creates. All rebuilt nodes are Clean, which
// is correct: deleting an element changes no surviving element's derived
// geometry, so the cached geometry of the survivors stays valid and no recompute
// is needed. The result still has to satisfy InvariantsHold() before RunStaged()
// may publish it. This runs against the staged copy only; the live graph is
// never rebuilt in place.
[[nodiscard]] DocumentResult RebuildGraphStaged(detail::State& state) {
    dg::DependencyGraph rebuilt;
    for (const auto& association : state.node_to_element) {
        if (!rebuilt.AddNode(association.first).ok()) {
            return Fail(DocumentResultCode::GraphRejected);
        }
    }
    for (const auto& entry : state.walls) {
        const auto host = state.element_to_node.find(entry.second.level_id);
        const auto node = state.element_to_node.find(entry.first);
        if (host == state.element_to_node.end() || node == state.element_to_node.end()) {
            return Fail(DocumentResultCode::InternalFailure);
        }
        if (!rebuilt
                 .AddDependency(host->second, node->second,
                                dg::DependencyProvenance::ExplicitSemantic)
                 .ok()) {
            return Fail(DocumentResultCode::GraphRejected);
        }
    }
    // Every surviving Door and Window receives exactly one ExplicitSemantic
    // hosted -> wall edge, the same edge AddHostedStaged() creates.
    const auto add_hosted_edge = [&](const ElementId& hosted_id, const ElementId& wall_id) {
        const auto hosted = state.element_to_node.find(hosted_id);
        const auto wall = state.element_to_node.find(wall_id);
        if (hosted == state.element_to_node.end() || wall == state.element_to_node.end()) {
            return Fail(DocumentResultCode::InternalFailure);
        }
        if (!rebuilt
                 .AddDependency(hosted->second, wall->second,
                                dg::DependencyProvenance::ExplicitSemantic)
                 .ok()) {
            return Fail(DocumentResultCode::GraphRejected);
        }
        return DocumentResult{};
    };
    for (const auto& entry : state.doors) {
        if (const DocumentResult edge = add_hosted_edge(entry.first, entry.second.host_wall_id);
            !edge.ok()) {
            return edge;
        }
    }
    for (const auto& entry : state.windows) {
        if (const DocumentResult edge = add_hosted_edge(entry.first, entry.second.host_wall_id);
            !edge.ok()) {
            return edge;
        }
    }
    state.graph = std::move(rebuilt);
    return DocumentResult{};
}

// --- staged mutations: each operates on the private staged copy only --------

[[nodiscard]] DocumentResult AddLevelStaged(detail::State& state, const Level& level) {
    if (const auto validation = bim::model::ValidateLevel(level); !validation.ok()) {
        return FailInvalid(validation.code);
    }
    if (IsUsedElementId(state, level.id)) {
        return Fail(DocumentResultCode::DuplicateElementId);
    }

    dg::NodeId node{};
    if (!AllocateNodeId(state, node)) {
        return Fail(DocumentResultCode::NodeIdExhausted);
    }
    if (!state.graph.AddNode(node).ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    state.levels.emplace(level.id, level);
    if (!RegisterMapping(state, level.id, node)) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    // A new Level is Clean and has no derived geometry, so no recompute runs.
    return DocumentResult{};
}

[[nodiscard]] DocumentResult AddStraightWallStaged(detail::State& state, const StraightWall& wall) {
    if (const auto validation = bim::model::ValidateStraightWall(wall); !validation.ok()) {
        return FailInvalid(validation.code);
    }
    if (IsUsedElementId(state, wall.id)) {
        return Fail(DocumentResultCode::DuplicateElementId);
    }
    if (!state.levels.contains(wall.level_id)) {
        return Fail(DocumentResultCode::LevelNotFound);
    }
    const auto host = state.element_to_node.find(wall.level_id);
    if (host == state.element_to_node.end()) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    const dg::NodeId level_node = host->second;

    dg::NodeId wall_node{};
    if (!AllocateNodeId(state, wall_node)) {
        return Fail(DocumentResultCode::NodeIdExhausted);
    }
    if (!state.graph.AddNode(wall_node).ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    // Level -> StraightWall, ExplicitSemantic: the wall depends on its Level.
    if (!state.graph
             .AddDependency(level_node, wall_node, dg::DependencyProvenance::ExplicitSemantic)
             .ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    state.walls.emplace(wall.id, wall);
    if (!RegisterMapping(state, wall.id, wall_node)) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    if (!state.graph.MarkDirty(wall_node).ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    return RecomputeStaged(state);
}

[[nodiscard]] DocumentResult UpdateLevelElevationStaged(detail::State& state, const ElementId& id,
                                                        double elevation) {
    const auto existing = state.levels.find(id);
    if (existing == state.levels.end()) {
        // Wrong-kind detection spans every element kind: a wall, Door or Window id.
        return Fail(IsUsedElementId(state, id) ? DocumentResultCode::ElementKindMismatch
                                               : DocumentResultCode::ElementNotFound);
    }
    const Level candidate{.id = id, .elevation = elevation};
    if (const auto validation = bim::model::ValidateLevel(candidate); !validation.ok()) {
        return FailInvalid(validation.code);
    }
    const auto node = state.element_to_node.find(id);
    if (node == state.element_to_node.end()) {
        return Fail(DocumentResultCode::InternalFailure);
    }

    existing->second = candidate;

    // Strict downstream closure only: the Level itself is not marked Dirty.
    // NoChange (a Level that hosts no wall) is valid and yields an empty plan.
    const dg::GraphResult invalidated = state.graph.InvalidateDependents(node->second);
    if (!invalidated.ok() && invalidated.code != dg::GraphResultCode::NoChange) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    return RecomputeStaged(state);
}

[[nodiscard]] DocumentResult UpdateStraightWallStaged(detail::State& state,
                                                      const StraightWall& wall) {
    const auto existing = state.walls.find(wall.id);
    if (existing == state.walls.end()) {
        // Wrong-kind detection spans every element kind: a Level, Door or Window id.
        return Fail(IsUsedElementId(state, wall.id) ? DocumentResultCode::ElementKindMismatch
                                                    : DocumentResultCode::ElementNotFound);
    }
    if (const auto validation = bim::model::ValidateStraightWall(wall); !validation.ok()) {
        return FailInvalid(validation.code);
    }
    // The id is the lookup key, so it is unchanged by construction. The
    // hosting Level may not change: no delete-and-recreate re-host exists.
    if (wall.level_id != existing->second.level_id) {
        return Fail(DocumentResultCode::RehostNotAllowed);
    }
    const auto node = state.element_to_node.find(wall.id);
    if (node == state.element_to_node.end()) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    // Every Door / Window hosted by this wall must still fit the candidate wall
    // and stay strictly separated, or the whole edit is rejected before the
    // staged wall is replaced.
    if (const DocumentResult hosted = RevalidateHostedOn(state, wall.id, wall); !hosted.ok()) {
        return hosted;
    }

    existing->second = wall;

    if (!state.graph.MarkDirty(node->second).ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    return RecomputeStaged(state);
}

// --- hosted mutations, shared by Door and Window ----------------------------

// The staged container of one opening kind.
template <typename Opening>
[[nodiscard]] std::map<ElementId, Opening>& OpeningStore(detail::State& state) noexcept {
    if constexpr (std::is_same_v<Opening, Door>) {
        return state.doors;
    } else {
        return state.windows;
    }
}

// The order of checks is part of the contract: structural validation, global
// ElementId uniqueness, host existence, host kind, strict fit, strict
// separation, then runtime registration, graph edge and recompute. The hosted
// node is marked Dirty, which also dirties its host wall (the only downstream);
// the recompute plan then evaluates the opening (no geometry) before the wall.
template <typename Opening>
[[nodiscard]] DocumentResult AddHostedStaged(detail::State& state, const Opening& opening) {
    if (const auto validation = ValidateOpening(opening); !validation.ok()) {
        return FailInvalid(validation.code);
    }
    if (IsUsedElementId(state, opening.id)) {
        return Fail(DocumentResultCode::DuplicateElementId);
    }
    const StraightWall* host_wall = nullptr;
    if (const DocumentResultCode host = ResolveHostWall(state, opening.host_wall_id, host_wall);
        host != DocumentResultCode::Ok) {
        return Fail(host);
    }
    if (const DocumentResult placement = CheckPlacement(state, ViewOf(opening), *host_wall);
        !placement.ok()) {
        return placement;
    }
    const auto host_node = state.element_to_node.find(opening.host_wall_id);
    if (host_node == state.element_to_node.end()) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    const dg::NodeId wall_node = host_node->second;

    dg::NodeId opening_node{};
    if (!AllocateNodeId(state, opening_node)) {
        return Fail(DocumentResultCode::NodeIdExhausted);
    }
    if (!state.graph.AddNode(opening_node).ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    // hosted -> StraightWall, ExplicitSemantic: the wall depends on its openings.
    if (!state.graph
             .AddDependency(opening_node, wall_node, dg::DependencyProvenance::ExplicitSemantic)
             .ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    OpeningStore<Opening>(state).emplace(opening.id, opening);
    if (!RegisterMapping(state, opening.id, opening_node)) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    if (!state.graph.MarkDirty(opening_node).ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    return RecomputeStaged(state);
}

template <typename Opening>
[[nodiscard]] DocumentResult UpdateHostedStaged(detail::State& state, const Opening& opening) {
    auto& store = OpeningStore<Opening>(state);
    const auto existing = store.find(opening.id);
    if (existing == store.end()) {
        return Fail(IsUsedElementId(state, opening.id) ? DocumentResultCode::ElementKindMismatch
                                                       : DocumentResultCode::ElementNotFound);
    }
    if (const auto validation = ValidateOpening(opening); !validation.ok()) {
        return FailInvalid(validation.code);
    }
    // The id is the lookup key. The host wall may not change: no delete-and-
    // recreate re-host exists.
    if (opening.host_wall_id != existing->second.host_wall_id) {
        return Fail(DocumentResultCode::RehostNotAllowed);
    }
    const StraightWall* host_wall = nullptr;
    if (const DocumentResultCode host = ResolveHostWall(state, opening.host_wall_id, host_wall);
        host != DocumentResultCode::Ok) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    if (const DocumentResult placement = CheckPlacement(state, ViewOf(opening), *host_wall);
        !placement.ok()) {
        return placement;
    }
    const auto node = state.element_to_node.find(opening.id);
    if (node == state.element_to_node.end()) {
        return Fail(DocumentResultCode::InternalFailure);
    }

    existing->second = opening;

    if (!state.graph.MarkDirty(node->second).ok()) {
        return Fail(DocumentResultCode::GraphRejected);
    }
    return RecomputeStaged(state);
}

// Deletes a Door or Window, a StraightWall that hosts no opening, or a Level that
// hosts no StraightWall. Deletion never cascades and never re-hosts: a wall with
// any hosted opening, or a Level with any dependent wall, is refused before
// anything is touched.
[[nodiscard]] DocumentResult DeleteElementStaged(detail::State& state, const ElementId& id) {
    const auto door = state.doors.find(id);
    if (door != state.doors.end()) {
        state.doors.erase(door);
        if (!UnregisterMapping(state, id)) {
            return Fail(DocumentResultCode::InternalFailure);
        }
        return RebuildGraphStaged(state);
    }
    const auto window = state.windows.find(id);
    if (window != state.windows.end()) {
        state.windows.erase(window);
        if (!UnregisterMapping(state, id)) {
            return Fail(DocumentResultCode::InternalFailure);
        }
        return RebuildGraphStaged(state);
    }

    const auto wall = state.walls.find(id);
    if (wall != state.walls.end()) {
        bool has_hosted = false;
        ForEachHostedOpening(state, id, [&has_hosted](const OpeningView&) { has_hosted = true; });
        if (has_hosted) {
            return Fail(DocumentResultCode::ElementHasDependents);
        }
        state.wall_geometry.erase(id);
        state.walls.erase(wall);
        if (!UnregisterMapping(state, id)) {
            return Fail(DocumentResultCode::InternalFailure);
        }
        return RebuildGraphStaged(state);
    }

    const auto level = state.levels.find(id);
    if (level == state.levels.end()) {
        return Fail(DocumentResultCode::ElementNotFound);
    }
    for (const auto& entry : state.walls) {
        if (entry.second.level_id == id) {
            return Fail(DocumentResultCode::ElementHasDependents);
        }
    }
    state.levels.erase(level);
    if (!UnregisterMapping(state, id)) {
        return Fail(DocumentResultCode::InternalFailure);
    }
    return RebuildGraphStaged(state);
}

// Runs `mutation` against a private staged copy of the runtime and publishes
// it only on complete success. The publish is a noexcept pointer move; every
// throwing step (copy, container growth, graph work) happens before it, on
// the staged copy, so a contained exception can never leave live state
// changed. A document that has never been mutated has no state object, and
// its first mutation stages from an empty one. A successful mutation also
// prepares its one pending journal transaction (`journal_kind` for `target`) in
// the staged state, after the invariants hold and before the publish, so the
// journal entry and the domain change become visible together or not at all.
template <typename Mutation>
[[nodiscard]] DocumentResult RunStaged(std::unique_ptr<detail::State>& live,
                                       std::string_view journal_kind, const ElementId& target,
                                       Mutation&& mutation) noexcept {
    try {
        std::unique_ptr<detail::State> staged =
            live ? std::make_unique<detail::State>(*live) : std::make_unique<detail::State>();
        const DocumentResult result = mutation(*staged);
        if (!result.ok()) {
            return result;
        }
        if (!InvariantsHold(*staged)) {
            return Fail(DocumentResultCode::InternalFailure);
        }
        if (!AppendPendingJournal(*staged, journal_kind, target)) {
            return Fail(DocumentResultCode::InternalFailure);
        }
        live = std::move(staged);
        return result;
    } catch (...) {
        return Fail(DocumentResultCode::InternalFailure);
    }
}

} // namespace

const char* ToString(DocumentResultCode code) noexcept {
    switch (code) {
        case DocumentResultCode::Ok:
            return "Ok";
        case DocumentResultCode::InvalidElement:
            return "InvalidElement";
        case DocumentResultCode::DuplicateElementId:
            return "DuplicateElementId";
        case DocumentResultCode::LevelNotFound:
            return "LevelNotFound";
        case DocumentResultCode::ElementNotFound:
            return "ElementNotFound";
        case DocumentResultCode::ElementKindMismatch:
            return "ElementKindMismatch";
        case DocumentResultCode::RehostNotAllowed:
            return "RehostNotAllowed";
        case DocumentResultCode::NodeIdExhausted:
            return "NodeIdExhausted";
        case DocumentResultCode::GraphRejected:
            return "GraphRejected";
        case DocumentResultCode::DerivedGeometryInvalid:
            return "DerivedGeometryInvalid";
        case DocumentResultCode::RecomputeFailed:
            return "RecomputeFailed";
        case DocumentResultCode::InternalFailure:
            return "InternalFailure";
        case DocumentResultCode::ElementHasDependents:
            return "ElementHasDependents";
        case DocumentResultCode::HostedOpeningOutOfBounds:
            return "HostedOpeningOutOfBounds";
        case DocumentResultCode::HostedOpeningConflict:
            return "HostedOpeningConflict";
    }
    return "Unknown";
}

const char* ToString(DocumentLifecycleResultCode code) noexcept {
    switch (code) {
        case DocumentLifecycleResultCode::Ok:
            return "Ok";
        case DocumentLifecycleResultCode::PersistenceFailure:
            return "PersistenceFailure";
        case DocumentLifecycleResultCode::RuntimeCapacityExhausted:
            return "RuntimeCapacityExhausted";
        case DocumentLifecycleResultCode::DerivedGeometryInvalid:
            return "DerivedGeometryInvalid";
        case DocumentLifecycleResultCode::RecomputeFailed:
            return "RecomputeFailed";
        case DocumentLifecycleResultCode::InternalFailure:
            return "InternalFailure";
    }
    return "Unknown";
}

Document::Document() noexcept = default;
Document::~Document() = default;
Document::Document(Document&&) noexcept = default;
Document& Document::operator=(Document&&) noexcept = default;

DocumentResult Document::AddLevel(const Level& level) noexcept {
    return RunStaged(state_, kJournalKindAddLevel, level.id,
                     [&level](detail::State& staged) { return AddLevelStaged(staged, level); });
}

DocumentResult Document::AddStraightWall(const StraightWall& wall) noexcept {
    return RunStaged(state_, kJournalKindAddStraightWall, wall.id, [&wall](detail::State& staged) {
        return AddStraightWallStaged(staged, wall);
    });
}

DocumentResult Document::UpdateLevelElevation(const ElementId& id, double elevation) noexcept {
    return RunStaged(state_, kJournalKindUpdateLevelElevation, id,
                     [&id, elevation](detail::State& staged) {
                         return UpdateLevelElevationStaged(staged, id, elevation);
                     });
}

DocumentResult Document::UpdateStraightWall(const StraightWall& wall) noexcept {
    return RunStaged(
        state_, kJournalKindUpdateStraightWall, wall.id,
        [&wall](detail::State& staged) { return UpdateStraightWallStaged(staged, wall); });
}

DocumentResult Document::AddDoor(const Door& door) noexcept {
    return RunStaged(state_, kJournalKindAddDoor, door.id,
                     [&door](detail::State& staged) { return AddHostedStaged(staged, door); });
}

DocumentResult Document::AddWindow(const Window& window) noexcept {
    return RunStaged(state_, kJournalKindAddWindow, window.id,
                     [&window](detail::State& staged) { return AddHostedStaged(staged, window); });
}

DocumentResult Document::UpdateDoor(const Door& door) noexcept {
    return RunStaged(state_, kJournalKindUpdateDoor, door.id,
                     [&door](detail::State& staged) { return UpdateHostedStaged(staged, door); });
}

DocumentResult Document::UpdateWindow(const Window& window) noexcept {
    return RunStaged(state_, kJournalKindUpdateWindow, window.id, [&window](detail::State& staged) {
        return UpdateHostedStaged(staged, window);
    });
}

DocumentResult Document::DeleteElement(const ElementId& id) noexcept {
    return RunStaged(state_, kJournalKindDeleteElement, id,
                     [&id](detail::State& staged) { return DeleteElementStaged(staged, id); });
}

std::optional<Level> Document::FindLevel(const ElementId& id) const noexcept {
    if (!state_) {
        return std::nullopt;
    }
    const auto found = state_->levels.find(id);
    if (found == state_->levels.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<StraightWall> Document::FindStraightWall(const ElementId& id) const noexcept {
    if (!state_) {
        return std::nullopt;
    }
    const auto found = state_->walls.find(id);
    if (found == state_->walls.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<Door> Document::FindDoor(const ElementId& id) const noexcept {
    if (!state_) {
        return std::nullopt;
    }
    const auto found = state_->doors.find(id);
    if (found == state_->doors.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<Window> Document::FindWindow(const ElementId& id) const noexcept {
    if (!state_) {
        return std::nullopt;
    }
    const auto found = state_->windows.find(id);
    if (found == state_->windows.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<LinearExtrusionSpec>
Document::FindWallGeometry(const ElementId& wall_id) const noexcept {
    if (!state_) {
        return std::nullopt;
    }
    const auto found = state_->wall_geometry.find(wall_id);
    if (found == state_->wall_geometry.end()) {
        return std::nullopt;
    }
    return found->second;
}

namespace {

// The rectangular cutter of one hosted opening (P1-VS2-T005), derived from the
// committed base wall extrusion `wall` by exact arithmetic only.
//
// The wall frame is the one DeriveWallGeometry published: U = wall.profile.u_axis,
// V = wall.profile.v_axis, W = wall.direction, with the profile origin on the
// -V face at the wall base and size_v = thickness. The cutter starts on the +V
// face and runs back along -V = U x W for exactly the wall thickness, so it
// crosses the whole wall and no more:
//
//   origin    = wall.origin + V * thickness + U * (center_u - width / 2)
//                           + W * vertical_start
//   u_axis    = U, size_u = width
//   v_axis    = W, size_v = height
//   direction = -V, distance = thickness
//
// Returns an empty optional when any derived value is not finite; a hosted
// opening that strictly fits its wall can never produce that, so this is a
// contained internal guard and never a corrected value.
[[nodiscard]] std::optional<LinearExtrusionSpec>
DeriveOpeningCutter(const LinearExtrusionSpec& wall, double center_u, double width,
                    double vertical_start, double height) noexcept {
    const Vector3& u = wall.profile.u_axis;
    const Vector3& v = wall.profile.v_axis;
    const Vector3& w = wall.direction;
    const double thickness = wall.profile.size_v;
    const double u0 = center_u - width / 2.0;

    const Point3 origin{
        wall.profile.origin.x + v.x * thickness + u.x * u0 + w.x * vertical_start,
        wall.profile.origin.y + v.y * thickness + u.y * u0 + w.y * vertical_start,
        wall.profile.origin.z + v.z * thickness + u.z * u0 + w.z * vertical_start,
    };
    const LinearExtrusionSpec cutter{
        .profile =
            RectangleProfile3{
                .origin = origin, .u_axis = u, .v_axis = w, .size_u = width, .size_v = height},
        .direction = Vector3{0.0 - v.x, 0.0 - v.y, 0.0 - v.z},
        .distance = thickness,
    };
    if (!IsFiniteSpec(cutter)) {
        return std::nullopt;
    }
    return cutter;
}

} // namespace

std::optional<bim::geometry_api::HostedWallGeometrySpec>
Document::FindHostedWallGeometry(const ElementId& wall_id) const noexcept {
    if (!state_) {
        return std::nullopt;
    }
    const auto found = state_->wall_geometry.find(wall_id);
    if (found == state_->wall_geometry.end()) {
        return std::nullopt;
    }
    try {
        const LinearExtrusionSpec& wall = found->second;

        // Collect every hosted opening of this wall with its own ElementId, then
        // order by that id. The two kind maps are each ElementId ordered, but the
        // merged order across kinds comes from the explicit sort below, never from
        // container order or from the order the openings were authored.
        std::vector<std::pair<ElementId, LinearExtrusionSpec>> hosted;
        for (const auto& [id, door] : state_->doors) {
            if (!(door.host_wall_id == wall_id)) {
                continue;
            }
            const auto cutter =
                DeriveOpeningCutter(wall, door.center_u, door.width, 0.0, door.height);
            if (!cutter) {
                return std::nullopt;
            }
            hosted.emplace_back(id, *cutter);
        }
        for (const auto& [id, window] : state_->windows) {
            if (!(window.host_wall_id == wall_id)) {
                continue;
            }
            const auto cutter = DeriveOpeningCutter(wall, window.center_u, window.width,
                                                    window.sill_height, window.height);
            if (!cutter) {
                return std::nullopt;
            }
            hosted.emplace_back(id, *cutter);
        }
        std::sort(hosted.begin(), hosted.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });

        bim::geometry_api::HostedWallGeometrySpec spec;
        spec.wall = wall;
        spec.opening_cutters.reserve(hosted.size());
        for (const auto& entry : hosted) {
            spec.opening_cutters.push_back(entry.second);
        }
        return spec;
    } catch (...) {
        // An allocation failure: the read is noexcept and reports "no value".
        return std::nullopt;
    }
}

std::vector<Level> Document::ListLevels() const {
    std::vector<Level> levels;
    if (!state_) {
        return levels;
    }
    levels.reserve(state_->levels.size());
    // std::map<ElementId, ...> iterates in ElementId ascending order, which is
    // the order the public contract promises.
    for (const auto& entry : state_->levels) {
        levels.push_back(entry.second);
    }
    return levels;
}

std::vector<StraightWall> Document::ListStraightWalls() const {
    std::vector<StraightWall> walls;
    if (!state_) {
        return walls;
    }
    walls.reserve(state_->walls.size());
    for (const auto& entry : state_->walls) {
        walls.push_back(entry.second);
    }
    return walls;
}

std::vector<Door> Document::ListDoors() const {
    std::vector<Door> doors;
    if (!state_) {
        return doors;
    }
    doors.reserve(state_->doors.size());
    for (const auto& entry : state_->doors) {
        doors.push_back(entry.second);
    }
    return doors;
}

std::vector<Window> Document::ListWindows() const {
    std::vector<Window> windows;
    if (!state_) {
        return windows;
    }
    windows.reserve(state_->windows.size());
    for (const auto& entry : state_->windows) {
        windows.push_back(entry.second);
    }
    return windows;
}

namespace {

[[nodiscard]] constexpr DocumentLifecycleResult
LifecycleFail(DocumentLifecycleResultCode code) noexcept {
    return DocumentLifecycleResult{.code = code};
}

// Maps the outcome of one reconstruction step of Open to the lifecycle
// contract. A reconstruction step that rejects the loaded content on a document
// rule (invalid value, duplicate id, missing host Level or host wall, an opening
// that does not strictly fit its host or conflicts with another) means the stored
// file is not a valid document, which is a persistence failure; the runtime-capacity
// and derived-geometry/recompute outcomes keep their own lifecycle codes; any
// remaining private-runtime outcome is an internal failure.
[[nodiscard]] constexpr DocumentLifecycleResult
TranslateReconstruction(DocumentResultCode code) noexcept {
    switch (code) {
        case DocumentResultCode::Ok:
            return LifecycleFail(DocumentLifecycleResultCode::Ok);
        case DocumentResultCode::InvalidElement:
        case DocumentResultCode::DuplicateElementId:
        case DocumentResultCode::LevelNotFound:
        case DocumentResultCode::ElementNotFound:
        case DocumentResultCode::ElementKindMismatch:
        case DocumentResultCode::HostedOpeningOutOfBounds:
        case DocumentResultCode::HostedOpeningConflict:
            return LifecycleFail(DocumentLifecycleResultCode::PersistenceFailure);
        case DocumentResultCode::NodeIdExhausted:
            return LifecycleFail(DocumentLifecycleResultCode::RuntimeCapacityExhausted);
        case DocumentResultCode::DerivedGeometryInvalid:
            return LifecycleFail(DocumentLifecycleResultCode::DerivedGeometryInvalid);
        case DocumentResultCode::RecomputeFailed:
            return LifecycleFail(DocumentLifecycleResultCode::RecomputeFailed);
        case DocumentResultCode::RehostNotAllowed:
        case DocumentResultCode::GraphRejected:
        case DocumentResultCode::InternalFailure:
        case DocumentResultCode::ElementHasDependents:
            return LifecycleFail(DocumentLifecycleResultCode::InternalFailure);
    }
    return LifecycleFail(DocumentLifecycleResultCode::InternalFailure);
}

} // namespace

DocumentLifecycleResult Document::Save(const std::filesystem::path& path) noexcept {
    try {
        bim::persistence::DocumentSnapshot snapshot;
        const std::vector<bim::transactions::JournalTransaction> no_pending_journal;
        if (state_) {
            snapshot.levels.reserve(state_->levels.size());
            for (const auto& entry : state_->levels) {
                snapshot.levels.push_back(entry.second);
            }
            snapshot.straight_walls.reserve(state_->walls.size());
            for (const auto& entry : state_->walls) {
                snapshot.straight_walls.push_back(entry.second);
            }
            snapshot.doors.reserve(state_->doors.size());
            for (const auto& entry : state_->doors) {
                snapshot.doors.push_back(entry.second);
            }
            snapshot.windows.reserve(state_->windows.size());
            for (const auto& entry : state_->windows) {
                snapshot.windows.push_back(entry.second);
            }
        }
        const std::vector<bim::transactions::JournalTransaction>& pending_journal =
            state_ ? state_->pending_journal : no_pending_journal;

        if (!bim::persistence::SaveDocument(path, snapshot, pending_journal).ok()) {
            // Nothing in this Document was touched: the pending journal is
            // still pending and the next Save retries it.
            return LifecycleFail(DocumentLifecycleResultCode::PersistenceFailure);
        }
        // The durable commit happened. Clearing the queue cannot fail, so the
        // in-memory pending journal never disagrees with the durable one.
        if (state_) {
            state_->pending_journal.clear();
        }
        return LifecycleFail(DocumentLifecycleResultCode::Ok);
    } catch (...) {
        return LifecycleFail(DocumentLifecycleResultCode::InternalFailure);
    }
}

DocumentLifecycleResult Document::Open(const std::filesystem::path& path,
                                       Document& out_document) noexcept {
    try {
        bim::persistence::DocumentSnapshot snapshot;
        if (!bim::persistence::LoadDocument(path, snapshot).ok()) {
            return LifecycleFail(DocumentLifecycleResultCode::PersistenceFailure);
        }

        // Rebuild on the side with the staged domain primitives: Levels first
        // (a wall needs its hosting Level), then StraightWalls, then Doors, then
        // Windows (an opening needs its host wall), each in ElementId ascending
        // order as LoadDocument returns them. These
        // primitives allocate fresh runtime node identities from the normal
        // allocator start, register the Level -> StraightWall dependencies and
        // regenerate every wall's derived geometry. They are NOT the RunStaged
        // path, so no pending journal transaction is prepared: reconstruction is
        // not a mutation.
        std::unique_ptr<detail::State> rebuilt = std::make_unique<detail::State>();
        for (const Level& level : snapshot.levels) {
            const DocumentLifecycleResult step =
                TranslateReconstruction(AddLevelStaged(*rebuilt, level).code);
            if (!step.ok()) {
                return step;
            }
        }
        for (const StraightWall& wall : snapshot.straight_walls) {
            const DocumentLifecycleResult step =
                TranslateReconstruction(AddStraightWallStaged(*rebuilt, wall).code);
            if (!step.ok()) {
                return step;
            }
        }
        for (const Door& door : snapshot.doors) {
            const DocumentLifecycleResult step =
                TranslateReconstruction(AddHostedStaged(*rebuilt, door).code);
            if (!step.ok()) {
                return step;
            }
        }
        for (const Window& window : snapshot.windows) {
            const DocumentLifecycleResult step =
                TranslateReconstruction(AddHostedStaged(*rebuilt, window).code);
            if (!step.ok()) {
                return step;
            }
        }
        if (!InvariantsHold(*rebuilt)) {
            return LifecycleFail(DocumentLifecycleResultCode::InternalFailure);
        }

        // Publish: a noexcept pointer move. The previous state of out_document
        // (including any pending journal it held) is replaced as a whole.
        out_document.state_ = std::move(rebuilt);
        return LifecycleFail(DocumentLifecycleResultCode::Ok);
    } catch (...) {
        return LifecycleFail(DocumentLifecycleResultCode::InternalFailure);
    }
}

} // namespace bim::document
