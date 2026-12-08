// P1-VS2-T002 Hosted Runtime & Dependency Recompute - integration proof of the
// hosted Door / Window runtime of bim::document (Architecture Gate
// BIM-AG-P1-VS2-T002; Implementation Brief BIM-IB-P1-VS2-T002). Links
// bim::document and Catch2 only and uses public Document APIs exclusively: the
// private runtime graph, identities and state are not reachable, so "the graph
// is exact and the recompute ran" is proved through what a caller can observe -
// derived wall geometry that follows every edit, mutations that keep working
// after other mutations and deletions, and results that are deterministic and
// independent of build order.
//
// Fixture: Level 0x01 (elevation 0); wall 0x10 (0,0)->(10,0), thickness 0.5,
// height 3; wall 0x11 (0,5)->(6,5). All values are binary-exact.

#include "bim/document/document.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <sstream>
#include <system_error>
#include <vector>

using bim::document::Document;
using bim::document::DocumentLifecycleResult;
using bim::document::DocumentLifecycleResultCode;
using bim::document::DocumentResultCode;
using bim::geometry_api::LinearExtrusionSpec;
using bim::model::Door;
using bim::model::ElementId;
using bim::model::Level;
using bim::model::Point2D;
using bim::model::StraightWall;
using bim::model::Window;

namespace {

ElementId Id(std::uint8_t last) {
    ElementId id;
    id.bytes[15] = last;
    return id;
}

const ElementId kLevel = Id(0x01);
const ElementId kWall = Id(0x10);
const ElementId kOtherWall = Id(0x11);

StraightWall MakeWall(const ElementId& id, Point2D start, Point2D end, double height = 3.0,
                      double base_offset = 0.0) {
    return StraightWall{.id = id,
                        .level_id = kLevel,
                        .start = start,
                        .end = end,
                        .thickness = 0.5,
                        .height = height,
                        .base_offset = base_offset};
}

Door MakeDoor(std::uint8_t id_last, double center_u, double width = 1.0, double height = 2.0,
              const ElementId& host = kWall) {
    return Door{.id = Id(id_last),
                .host_wall_id = host,
                .center_u = center_u,
                .width = width,
                .height = height};
}

Window MakeWindow(std::uint8_t id_last, double center_u, double width = 1.0, double sill = 1.0,
                  double height = 1.0, const ElementId& host = kWall) {
    return Window{.id = Id(id_last),
                  .host_wall_id = host,
                  .center_u = center_u,
                  .width = width,
                  .height = height,
                  .sill_height = sill};
}

Document MakeDocument() {
    Document document;
    REQUIRE(document.AddLevel(Level{.id = kLevel, .elevation = 0.0}).ok());
    REQUIRE(document.AddStraightWall(MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0})).ok());
    REQUIRE(document.AddStraightWall(MakeWall(kOtherWall, {0.0, 5.0}, {6.0, 5.0})).ok());
    return document;
}

bool SpecEqual(const LinearExtrusionSpec& a, const LinearExtrusionSpec& b) {
    return a.profile.origin.x == b.profile.origin.x && a.profile.origin.y == b.profile.origin.y &&
           a.profile.origin.z == b.profile.origin.z && a.profile.u_axis.x == b.profile.u_axis.x &&
           a.profile.u_axis.y == b.profile.u_axis.y && a.profile.u_axis.z == b.profile.u_axis.z &&
           a.profile.v_axis.x == b.profile.v_axis.x && a.profile.v_axis.y == b.profile.v_axis.y &&
           a.profile.v_axis.z == b.profile.v_axis.z && a.profile.size_u == b.profile.size_u &&
           a.profile.size_v == b.profile.size_v && a.direction.x == b.direction.x &&
           a.direction.y == b.direction.y && a.direction.z == b.direction.z &&
           a.distance == b.distance;
}

struct Observed {
    std::vector<Level> levels;
    std::vector<StraightWall> walls;
    std::vector<Door> doors;
    std::vector<Window> windows;
    std::vector<LinearExtrusionSpec> wall_geometry;
};

Observed Observe(const Document& document) {
    Observed observed;
    observed.levels = document.ListLevels();
    observed.walls = document.ListStraightWalls();
    observed.doors = document.ListDoors();
    observed.windows = document.ListWindows();
    for (const StraightWall& wall : observed.walls) {
        const auto geometry = document.FindWallGeometry(wall.id);
        REQUIRE(geometry.has_value());
        observed.wall_geometry.push_back(*geometry);
    }
    return observed;
}

bool SameObserved(const Observed& a, const Observed& b) {
    if (a.levels != b.levels || a.walls != b.walls || a.doors != b.doors ||
        a.windows != b.windows || a.wall_geometry.size() != b.wall_geometry.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.wall_geometry.size(); ++i) {
        if (!SpecEqual(a.wall_geometry[i], b.wall_geometry[i])) {
            return false;
        }
    }
    return true;
}

template <typename Mutation>
void RequireNoMutation(Document& document, DocumentResultCode expected, Mutation&& mutation) {
    const Observed before = Observe(document);
    REQUIRE(mutation(document).code == expected);
    REQUIRE(SameObserved(Observe(document), before));
}

// A unique temporary database path; the file and its sidecars are removed on exit.
class TempDatabasePath {
public:
    TempDatabasePath() : path_(MakeUniquePath()) { Remove(); }
    ~TempDatabasePath() { Remove(); }
    TempDatabasePath(const TempDatabasePath&) = delete;
    TempDatabasePath& operator=(const TempDatabasePath&) = delete;
    TempDatabasePath(TempDatabasePath&&) = delete;
    TempDatabasePath& operator=(TempDatabasePath&&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    static std::filesystem::path MakeUniquePath() {
        static std::atomic<std::uint64_t> counter{0};
        const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        std::ostringstream name;
        name << "bim_p1_vs2_t002_hosted_" << ticks << "_"
             << counter.fetch_add(1, std::memory_order_relaxed) << ".db";
        return std::filesystem::temp_directory_path() / name.str();
    }

    void Remove() const {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
        ec.clear();
        std::filesystem::remove(std::filesystem::path(path_).concat("-wal"), ec);
        ec.clear();
        std::filesystem::remove(std::filesystem::path(path_).concat("-shm"), ec);
    }

    std::filesystem::path path_;
};

} // namespace

// ---- hosted add participates in the runtime ---------------------------------------

TEST_CASE("a hosted add runs the runtime recompute without failure and keeps wall geometry",
          "[integration][document][p1-vs2-t002][recompute]") {
    Document document = MakeDocument();
    const Observed before = Observe(document);

    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());
    const Observed after = Observe(document);

    // The host wall was a planned recompute node: its geometry is the exact
    // neutral base wall extrusion, bit for bit, and no opening geometry exists.
    REQUIRE(after.wall_geometry.size() == before.wall_geometry.size());
    for (std::size_t i = 0; i < after.wall_geometry.size(); ++i) {
        CHECK(SpecEqual(before.wall_geometry[i], after.wall_geometry[i]));
    }
    CHECK(after.walls == before.walls);
    CHECK_FALSE(document.FindWallGeometry(Id(0x20)).has_value());
    CHECK_FALSE(document.FindWallGeometry(Id(0x30)).has_value());
}

TEST_CASE("the runtime stays exact and mutable after many hosted adds, edits and deletes",
          "[integration][document][p1-vs2-t002][recompute]") {
    Document document = MakeDocument();
    // Twelve alternating openings along the wall, in a scrambled insertion order.
    // Opening k is 0.5 wide and centred at 0.8 * k + 0.5, so neighbours are 0.3 apart.
    const std::uint8_t order[12] = {7, 1, 11, 4, 9, 2, 6, 10, 3, 8, 5, 0};
    for (const std::uint8_t k : order) {
        const double center = static_cast<double>(k) * 0.8 + 0.5; // spacing 0.8, width 0.5
        if (k % 2 == 0) {
            REQUIRE(
                document.AddDoor(MakeDoor(static_cast<std::uint8_t>(0x40 + k), center, 0.5)).ok());
        } else {
            REQUIRE(document.AddWindow(MakeWindow(static_cast<std::uint8_t>(0x60 + k), center, 0.5))
                        .ok());
        }
    }
    CHECK(document.ListDoors().size() == 6);
    CHECK(document.ListWindows().size() == 6);

    // Sorted by id regardless of insertion order.
    const std::vector<Door> doors = document.ListDoors();
    for (std::size_t i = 1; i < doors.size(); ++i) {
        CHECK(doors[i - 1].id < doors[i].id);
    }
    const std::vector<Window> windows = document.ListWindows();
    for (std::size_t i = 1; i < windows.size(); ++i) {
        CHECK(windows[i - 1].id < windows[i].id);
    }

    // Delete a middle opening and put it back: the freed span is exactly reusable.
    REQUIRE(document.DeleteElement(Id(0x42)).ok());
    REQUIRE(document.AddDoor(MakeDoor(0x42, 2.1, 0.5)).ok());
    // The wall still recomputes after all of that.
    REQUIRE(document.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {12.0, 0.0})).ok());
    CHECK(document.FindWallGeometry(kWall)->profile.size_u == 12.0);
    REQUIRE(document.UpdateLevelElevation(kLevel, 2.0).ok());
    CHECK(document.FindWallGeometry(kWall)->profile.origin.z == 2.0);
}

// ---- hosted update --------------------------------------------------------------

TEST_CASE("a hosted update recomputes deterministically",
          "[integration][document][p1-vs2-t002][recompute]") {
    Document a = MakeDocument();
    Document b = MakeDocument();
    // Different histories, same final values.
    REQUIRE(a.AddDoor(MakeDoor(0x20, 2.0)).ok());
    REQUIRE(a.AddWindow(MakeWindow(0x30, 6.0)).ok());
    REQUIRE(a.UpdateDoor(MakeDoor(0x20, 3.0, 1.5, 2.25)).ok());
    REQUIRE(a.UpdateWindow(MakeWindow(0x30, 7.0, 2.0, 0.5, 1.5)).ok());

    REQUIRE(b.AddWindow(MakeWindow(0x30, 7.0, 2.0, 0.5, 1.5)).ok());
    REQUIRE(b.AddDoor(MakeDoor(0x20, 3.0, 1.5, 2.25)).ok());

    CHECK(SameObserved(Observe(a), Observe(b)));

    // And a hosted update leaves the host wall's derived geometry untouched.
    CHECK(SpecEqual(*a.FindWallGeometry(kWall), *MakeDocument().FindWallGeometry(kWall)));

    // Repeating the same update is idempotent.
    const Observed once = Observe(a);
    REQUIRE(a.UpdateDoor(MakeDoor(0x20, 3.0, 1.5, 2.25)).ok());
    CHECK(SameObserved(Observe(a), once));
}

TEST_CASE("an invalid hosted update leaves zero observable mutation",
          "[integration][document][p1-vs2-t002][atomic]") {
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());

    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds,
                      [](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 9.9, 1.0)); });
    RequireNoMutation(document, DocumentResultCode::HostedOpeningConflict,
                      [](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 6.0, 1.0)); });
    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
        return d.UpdateWindow(MakeWindow(0x30, 6.0, 1.0, 2.5, 1.0));
    });
    RequireNoMutation(document, DocumentResultCode::RehostNotAllowed, [](Document& d) {
        return d.UpdateWindow(MakeWindow(0x30, 4.0, 1.0, 1.0, 1.0, kOtherWall));
    });
    RequireNoMutation(document, DocumentResultCode::InvalidElement,
                      [](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 2.0, 1.0, -2.0)); });

    // The runtime is still fully usable afterwards.
    REQUIRE(document.UpdateDoor(MakeDoor(0x20, 2.5)).ok());
    REQUIRE(document.AddDoor(MakeDoor(0x21, 8.0)).ok());
}

// ---- wall edits revalidate hosted children ---------------------------------------

TEST_CASE("a valid wall update revalidates hosted children and recomputes the wall",
          "[integration][document][p1-vs2-t002][wall_update]") {
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());
    const Door door = *document.FindDoor(Id(0x20));
    const Window window = *document.FindWindow(Id(0x30));

    // Rotate and lengthen the wall, raise it, and offset it: hosting is U-relative.
    REQUIRE(document.UpdateStraightWall(MakeWall(kWall, {1.0, 1.0}, {1.0, 13.0}, 4.0, 0.5)).ok());

    CHECK(*document.FindDoor(Id(0x20)) == door);
    CHECK(*document.FindWindow(Id(0x30)) == window);
    const auto geometry = document.FindWallGeometry(kWall);
    REQUIRE(geometry.has_value());
    CHECK(geometry->profile.size_u == 12.0);
    CHECK(geometry->distance == 4.0);
    CHECK(geometry->profile.origin.z == 0.5);
    CHECK(geometry->profile.u_axis.x == 0.0);
    CHECK(geometry->profile.u_axis.y == 1.0);

    // The same document keeps mutating afterwards.
    REQUIRE(document.AddDoor(MakeDoor(0x21, 10.0)).ok());
}

TEST_CASE("an invalid wall update leaves zero observable mutation",
          "[integration][document][p1-vs2-t002][wall_update][atomic]") {
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0, 1.0, 2.0)).ok());          // [1.5, 2.5]
    REQUIRE(document.AddWindow(MakeWindow(0x30, 8.0, 1.0, 1.0, 1.0)).ok()); // [7.5, 8.5]

    // Too short for the window (touch and cross), too low for the door (equal and
    // below), and a combined shorter+lower edit.
    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
        return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {8.5, 0.0}));
    });
    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
        return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {7.0, 0.0}));
    });
    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
        return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0}, 2.0));
    });
    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
        return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {5.0, 0.0}, 1.0));
    });

    // The wall, both hosted values, the derived geometry and the Level are exactly the
    // committed ones, so later mutations behave as if nothing was attempted.
    CHECK(document.FindStraightWall(kWall) == MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0}));
    REQUIRE(document.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {9.0, 0.0})).ok());
    CHECK(document.FindWallGeometry(kWall)->profile.size_u == 9.0);
}

TEST_CASE("a wall update still reports its own failures for walls without hosted children",
          "[integration][document][p1-vs2-t002][wall_update][regression]") {
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    StraightWall degenerate = MakeWall(kOtherWall, {1.0, 5.0}, {1.0, 5.0});
    RequireNoMutation(document, DocumentResultCode::InvalidElement,
                      [&](Document& d) { return d.UpdateStraightWall(degenerate); });
    RequireNoMutation(document, DocumentResultCode::ElementNotFound, [](Document& d) {
        return d.UpdateStraightWall(MakeWall(Id(0x77), {0.0, 0.0}, {1.0, 0.0}));
    });
    RequireNoMutation(document, DocumentResultCode::ElementKindMismatch, [](Document& d) {
        return d.UpdateStraightWall(MakeWall(Id(0x20), {0.0, 0.0}, {5.0, 0.0}));
    });
}

// ---- deletion --------------------------------------------------------------------

TEST_CASE("deleting hosted elements leaves the surviving graph and document valid",
          "[integration][document][p1-vs2-t002][delete]") {
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    REQUIRE(document.AddDoor(MakeDoor(0x21, 4.0)).ok());
    REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());
    REQUIRE(document.AddWindow(MakeWindow(0x31, 8.0)).ok());
    REQUIRE(document.AddDoor(MakeDoor(0x22, 3.0, 1.0, 2.0, kOtherWall)).ok());

    REQUIRE(document.DeleteElement(Id(0x21)).ok());
    REQUIRE(document.DeleteElement(Id(0x30)).ok());

    // Survivors are exactly the remaining values.
    CHECK(document.ListDoors().size() == 2);
    CHECK(document.ListWindows().size() == 1);
    CHECK(document.FindDoor(Id(0x20)).has_value());
    CHECK(document.FindWindow(Id(0x31)).has_value());

    // Every kind of follow-up mutation still works: add, update, wall edit, Level
    // edit, and deleting more.
    REQUIRE(document.AddWindow(MakeWindow(0x32, 4.0)).ok());
    REQUIRE(document.UpdateDoor(MakeDoor(0x22, 4.0, 1.0, 2.0, kOtherWall)).ok());
    REQUIRE(document.UpdateWindow(MakeWindow(0x31, 8.5, 1.0, 1.0, 1.0)).ok());
    REQUIRE(document.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {11.0, 0.0})).ok());
    REQUIRE(document.UpdateLevelElevation(kLevel, 1.5).ok());
    CHECK(document.FindWallGeometry(kWall)->profile.origin.z == 1.5);
    CHECK(document.FindWallGeometry(kOtherWall)->profile.origin.z == 1.5);

    // And an invalid mutation after the deletions is still refused cleanly.
    RequireNoMutation(document, DocumentResultCode::HostedOpeningConflict,
                      [](Document& d) { return d.AddDoor(MakeDoor(0x23, 4.0)); });
}

TEST_CASE("wall deletion fails with hosted children and succeeds once they are gone",
          "[integration][document][p1-vs2-t002][delete][dependents]") {
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());

    RequireNoMutation(document, DocumentResultCode::ElementHasDependents,
                      [](Document& d) { return d.DeleteElement(kWall); });
    // The Level is still blocked by its walls, as before.
    RequireNoMutation(document, DocumentResultCode::ElementHasDependents,
                      [](Document& d) { return d.DeleteElement(kLevel); });

    REQUIRE(document.DeleteElement(Id(0x20)).ok());
    RequireNoMutation(document, DocumentResultCode::ElementHasDependents,
                      [](Document& d) { return d.DeleteElement(kWall); });
    REQUIRE(document.DeleteElement(Id(0x30)).ok());
    REQUIRE(document.DeleteElement(kWall).ok());
    REQUIRE(document.DeleteElement(kOtherWall).ok());
    REQUIRE(document.DeleteElement(kLevel).ok());
    CHECK(document.ListLevels().empty());
    CHECK(document.ListStraightWalls().empty());
    CHECK(document.ListDoors().empty());
    CHECK(document.ListWindows().empty());

    // The emptied document is a working document.
    REQUIRE(document.AddLevel(Level{.id = kLevel, .elevation = 0.0}).ok());
    REQUIRE(document.AddStraightWall(MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0})).ok());
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
}

// ---- existing runtime behaviour ----------------------------------------------------

TEST_CASE("Level and StraightWall runtime behaviour is unchanged",
          "[integration][document][p1-vs2-t002][regression]") {
    Document document;
    REQUIRE(document.AddLevel(Level{.id = kLevel, .elevation = 3.0}).ok());
    REQUIRE(document.AddStraightWall(MakeWall(kWall, {0.0, 0.0}, {4.0, 0.0}, 3.0, 0.25)).ok());

    const auto geometry = document.FindWallGeometry(kWall);
    REQUIRE(geometry.has_value());
    CHECK(geometry->profile.origin.z == 3.25);
    CHECK(geometry->profile.size_u == 4.0);
    CHECK(geometry->profile.size_v == 0.5);
    CHECK(geometry->distance == 3.0);

    REQUIRE(document.UpdateLevelElevation(kLevel, 4.0).ok());
    CHECK(document.FindWallGeometry(kWall)->profile.origin.z == 4.25);
    REQUIRE(document.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {6.0, 0.0}, 3.0, 0.25)).ok());
    CHECK(document.FindWallGeometry(kWall)->profile.size_u == 6.0);

    RequireNoMutation(document, DocumentResultCode::DuplicateElementId,
                      [](Document& d) { return d.AddLevel(Level{.id = kWall, .elevation = 0.0}); });
    RequireNoMutation(document, DocumentResultCode::LevelNotFound, [](Document& d) {
        StraightWall wall = MakeWall(Id(0x12), {0.0, 0.0}, {2.0, 0.0});
        wall.level_id = Id(0x77);
        return d.AddStraightWall(wall);
    });
    RequireNoMutation(document, DocumentResultCode::ElementHasDependents,
                      [](Document& d) { return d.DeleteElement(kLevel); });
    REQUIRE(document.DeleteElement(kWall).ok());
    REQUIRE(document.DeleteElement(kLevel).ok());
}

// ---- persistence (P1-VS2-T004: schema v3 persists the hosted state) ------------------
//
// P1-VS2-T002 made Save of a document holding a Door or Window fail closed with
// PersistenceFailure, because the persistence schema could not store hosted
// elements yet and a silent omission would have lost them. P1-VS2-T004 (schema v3)
// stores them, so that refusal is retired: the hosted runtime behavior proved in
// the rest of this file is unchanged (none of those tests was weakened), and the
// cases below now prove the replacement behavior - a hosted document saves, a
// reopened document is equal to it, and the hosted rules still hold after a reopen.

TEST_CASE("Save of a document holding a Door persists it and Open restores it",
          "[integration][document][p1-vs2-t002][persistence]") {
    const TempDatabasePath db;
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    const Observed before = Observe(document);

    const DocumentLifecycleResult result = document.Save(db.path());
    CHECK(result.code == DocumentLifecycleResultCode::Ok);
    CHECK(std::filesystem::exists(db.path()));
    // Saving changes nothing about the document.
    CHECK(SameObserved(Observe(document), before));

    Document reopened;
    REQUIRE(Document::Open(db.path(), reopened).ok());
    CHECK(SameObserved(Observe(reopened), before));
    REQUIRE(reopened.ListDoors().size() == 1);
    CHECK(reopened.FindDoor(Id(0x20)) == document.FindDoor(Id(0x20)));
    CHECK(reopened.ListWindows().empty());
    // Saving again is stable.
    CHECK(document.Save(db.path()).code == DocumentLifecycleResultCode::Ok);
}

TEST_CASE("Save of a document holding a Window persists it and Open restores it",
          "[integration][document][p1-vs2-t002][persistence]") {
    const TempDatabasePath db;
    Document document = MakeDocument();
    REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());
    const Observed before = Observe(document);

    CHECK(document.Save(db.path()).code == DocumentLifecycleResultCode::Ok);
    CHECK(std::filesystem::exists(db.path()));

    Document reopened;
    REQUIRE(Document::Open(db.path(), reopened).ok());
    CHECK(SameObserved(Observe(reopened), before));
    REQUIRE(reopened.ListWindows().size() == 1);
    CHECK(reopened.FindWindow(Id(0x30)) == document.FindWindow(Id(0x30)));
    CHECK(reopened.ListDoors().empty());
}

TEST_CASE("a hosted Save replaces the durable state and a failed one never damages it",
          "[integration][document][p1-vs2-t002][persistence]") {
    const TempDatabasePath db;
    Document document = MakeDocument();
    REQUIRE(document.Save(db.path()).ok());
    const Observed saved = Observe(document);

    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    const Observed with_door = Observe(document);

    // A Save that cannot happen (its parent directory does not exist) fails closed
    // and the previous durable content is intact: it still reopens to the first state.
    const std::filesystem::path unwritable =
        std::filesystem::temp_directory_path() / "bim_p1_vs2_t004_t002_no_such_directory" / "d.db";
    CHECK(document.Save(unwritable).code == DocumentLifecycleResultCode::PersistenceFailure);
    CHECK_FALSE(std::filesystem::exists(unwritable));
    {
        Document reopened;
        REQUIRE(Document::Open(db.path(), reopened).ok());
        CHECK(SameObserved(Observe(reopened), saved));
        CHECK(reopened.ListDoors().empty());
    }

    // The same document then saves over the file and the durable state is replaced
    // by the complete new one.
    CHECK(document.Save(db.path()).code == DocumentLifecycleResultCode::Ok);
    Document reopened;
    REQUIRE(Document::Open(db.path(), reopened).ok());
    CHECK(SameObserved(Observe(reopened), with_door));
    CHECK(reopened.ListDoors().size() == 1);
}

TEST_CASE("Level and StraightWall only Save and Open remain functional",
          "[integration][document][p1-vs2-t002][persistence][regression]") {
    const TempDatabasePath db;
    Document document = MakeDocument();
    const Observed before = Observe(document);
    REQUIRE(document.Save(db.path()).ok());

    Document reopened;
    REQUIRE(Document::Open(db.path(), reopened).ok());
    CHECK(SameObserved(Observe(reopened), before));
    CHECK(reopened.ListDoors().empty());
    CHECK(reopened.ListWindows().empty());

    // A reopened document accepts hosted mutations with the usual rules, and the
    // hosted result now saves and reopens too.
    REQUIRE(reopened.AddDoor(MakeDoor(0x20, 2.0)).ok());
    RequireNoMutation(reopened, DocumentResultCode::HostedOpeningOutOfBounds,
                      [](Document& d) { return d.AddWindow(MakeWindow(0x30, 0.5)); });
    const Observed hosted = Observe(reopened);
    CHECK(reopened.Save(db.path()).code == DocumentLifecycleResultCode::Ok);

    Document again;
    REQUIRE(Document::Open(db.path(), again).ok());
    CHECK(SameObserved(Observe(again), hosted));
    // The relationships were rebuilt: the host wall is still protected.
    RequireNoMutation(again, DocumentResultCode::ElementHasDependents,
                      [](Document& d) { return d.DeleteElement(kWall); });
}

TEST_CASE("a reopened hosted document keeps the runtime hosting rules",
          "[integration][document][p1-vs2-t002][persistence][regression]") {
    const TempDatabasePath db;
    {
        Document document = MakeDocument();
        REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
        REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());
        REQUIRE(document.AddWindow(MakeWindow(0x31, 3.5, 1.0, 1.0, 1.0, kOtherWall)).ok());
        REQUIRE(document.Save(db.path()).ok());
    }
    Document document;
    REQUIRE(Document::Open(db.path(), document).ok());
    REQUIRE(document.ListDoors().size() == 1);
    REQUIRE(document.ListWindows().size() == 2);

    // Strict separation and strict fit hold against the reopened openings.
    RequireNoMutation(document, DocumentResultCode::HostedOpeningConflict,
                      [](Document& d) { return d.AddDoor(MakeDoor(0x21, 2.5)); });
    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds,
                      [](Document& d) { return d.AddDoor(MakeDoor(0x21, 9.8)); });
    // A wall edit revalidates the reopened children.
    RequireNoMutation(document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
        return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {5.0, 0.0}));
    });
    // Updates and deletes work, and the order of deletion respects the dependencies.
    REQUIRE(document.UpdateDoor(MakeDoor(0x20, 2.25)).ok());
    CHECK(document.FindDoor(Id(0x20))->center_u == 2.25);
    RequireNoMutation(document, DocumentResultCode::ElementHasDependents,
                      [](Document& d) { return d.DeleteElement(kOtherWall); });
    REQUIRE(document.DeleteElement(Id(0x31)).ok());
    REQUIRE(document.DeleteElement(kOtherWall).ok());
}

TEST_CASE("a document whose hosted elements were all deleted saves like any other",
          "[integration][document][p1-vs2-t002][persistence]") {
    const TempDatabasePath db;
    Document document = MakeDocument();
    REQUIRE(document.AddDoor(MakeDoor(0x20, 2.0)).ok());
    REQUIRE(document.AddWindow(MakeWindow(0x30, 6.0)).ok());
    REQUIRE(document.DeleteElement(Id(0x20)).ok());
    REQUIRE(document.DeleteElement(Id(0x30)).ok());
    const Observed before = Observe(document);

    // Nothing hosted remains, so nothing is dropped: the save is complete.
    REQUIRE(document.Save(db.path()).ok());
    Document reopened;
    REQUIRE(Document::Open(db.path(), reopened).ok());
    CHECK(SameObserved(Observe(reopened), before));
    CHECK(reopened.ListDoors().empty());
    CHECK(reopened.ListWindows().empty());
}
