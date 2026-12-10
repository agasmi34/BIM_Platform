#include "vs2_acceptance_mode.hpp"

#include "bim/commands/commands.hpp"
#include "bim/desktop/vs1_workflow.hpp"
#include "bim/geometry_api/geometry.hpp"
#include "bim/model/door.hpp"
#include "bim/model/element_id.hpp"
#include "bim/model/level.hpp"
#include "bim/model/straight_wall.hpp"
#include "bim/model/window.hpp"
#include "bim/presentation/wall_mesh.hpp"
#include "bim/viewport/error.hpp"
#include "bim/viewport/mesh.hpp"
#include "bim/viewport_bgfx/renderer.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// P1-VS2-T006 Desktop VS2 End-to-End Acceptance (see vs2_acceptance_mode.hpp).
//
// Every case below runs the production behavior it claims to prove; no case
// records a PASS from anything but a measurement taken on a mesh the production
// workflow actually produced:
//
//   Vs1Workflow (commands / query / document)
//     -> Document::FindHostedWallGeometry
//     -> bim::presentation::BuildHostedWallMesh (real geometry operations)
//     -> bim::viewport::RenderMeshData -> ValidateMesh -> headless Renderer.
//
// An opening is proven from the finished mesh alone: the enclosed volume
// (divergence theorem) must equal the analytic volume of the wall minus its
// openings, and a probe line parallel to the wall thickness must pass through an
// opening without meeting any surface, while it meets exactly the front and the
// back face of the wall everywhere else. Command success is never taken as proof
// of a visible opening. Nothing in this file tessellates, intersects or cuts
// geometry itself, and every model mutation goes through Vs1Workflow.

namespace bim::desktop {

namespace {

using bim::commands::CommandResultCode;
using bim::model::Door;
using bim::model::ElementId;
using bim::model::Level;
using bim::model::Point2D;
using bim::model::StraightWall;
using bim::model::Window;
using bim::viewport::RenderMeshData;
using bim::viewport::ViewportErrorCode;
using bim::viewport_bgfx::Renderer;
using bim::viewport_bgfx::RendererCreateInfo;
using bim::viewport_bgfx::RenderMeshHandle;

constexpr const char* kTaskId = "P1-VS2-T006";
constexpr const char* kBaselineHead = "ceecaf3ec73c4f962eac897bb38043f59682202f";
constexpr const char* kBaselineTree = "0d23f37db7dfe770cc0047cd2bf2938ba758ebe2";

constexpr std::size_t kCaseCount = 14; // A .. N

// The acceptance wall runs along +X from 0 to 10 on the plan line y = 0, 0.5
// thick and 3 high on a Level at elevation 0. The derived frame is U = +X,
// V = +Y, W = +Z with the profile origin at (0, -0.25, 0): the wall is the box
// [0,10] x [-0.25,0.25] x [0,3] and its volume is 15.
constexpr double kWallLength = 10.0;
constexpr double kThickness = 0.5;
constexpr double kHeight = 3.0;
constexpr double kWallVolume = kWallLength * kThickness * kHeight;
constexpr double kVolumeMargin = 1.0e-3;
constexpr double kBoundsMargin = 1.0e-5;

// The standard separated pair: a Door over u [1.5, 2.5] at z [0, 2] and a Window
// over u [5.25, 6.75] at z [1, 2].
constexpr double kDoorCenter = 2.0;
constexpr double kDoorWidth = 1.0;
constexpr double kDoorHeight = 2.0;
constexpr double kWindowCenter = 6.0;
constexpr double kWindowWidth = 1.5;
constexpr double kWindowHeight = 1.0;
constexpr double kWindowSill = 1.0;

constexpr double Volume(double width, double height) noexcept {
    return width * kThickness * height;
}

constexpr int kSolid = 2; // the front and the back face of the wall
constexpr int kOpen = 0;  // a real through-opening: no surface at all

// --- measurements of a finished mesh ---------------------------------------------------

double EnclosedVolume(const RenderMeshData& mesh) {
    double volume = 0.0;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto& a = mesh.positions[mesh.indices[i]];
        const auto& b = mesh.positions[mesh.indices[i + 1]];
        const auto& c = mesh.positions[mesh.indices[i + 2]];
        const double ax = static_cast<double>(a.x);
        const double ay = static_cast<double>(a.y);
        const double az = static_cast<double>(a.z);
        const double bx = static_cast<double>(b.x);
        const double by = static_cast<double>(b.y);
        const double bz = static_cast<double>(b.z);
        const double cx = static_cast<double>(c.x);
        const double cy = static_cast<double>(c.y);
        const double cz = static_cast<double>(c.z);
        volume +=
            (ax * (by * cz - bz * cy) + ay * (bz * cx - bx * cz) + az * (bx * cy - by * cx)) / 6.0;
    }
    return volume;
}

// Number of triangles a line parallel to Y (the wall thickness direction)
// through the elevation point (x, z) passes through. Triangles edge-on to that
// line (the faces of an opening that run along the thickness) cover no area in
// the XZ projection and are skipped. The probe points used below never lie on
// an edge.
int HitsAlongThickness(const RenderMeshData& mesh, double x, double z) {
    int hits = 0;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto& a = mesh.positions[mesh.indices[i]];
        const auto& b = mesh.positions[mesh.indices[i + 1]];
        const auto& c = mesh.positions[mesh.indices[i + 2]];
        const double ax = static_cast<double>(a.x);
        const double az = static_cast<double>(a.z);
        const double bx = static_cast<double>(b.x);
        const double bz = static_cast<double>(b.z);
        const double cx = static_cast<double>(c.x);
        const double cz = static_cast<double>(c.z);
        const double area2 = (bx - ax) * (cz - az) - (cx - ax) * (bz - az);
        if (std::fabs(area2) < 1.0e-9) {
            continue;
        }
        const double d1 = (bx - ax) * (z - az) - (x - ax) * (bz - az);
        const double d2 = (cx - bx) * (z - bz) - (x - bx) * (cz - bz);
        const double d3 = (ax - cx) * (z - cz) - (x - cx) * (az - cz);
        const bool has_negative = d1 < 0.0 || d2 < 0.0 || d3 < 0.0;
        const bool has_positive = d1 > 0.0 || d2 > 0.0 || d3 > 0.0;
        if (!(has_negative && has_positive)) {
            ++hits;
        }
    }
    return hits;
}

struct Bounds {
    double min_x = 1.0e300;
    double max_x = -1.0e300;
    double min_y = 1.0e300;
    double max_y = -1.0e300;
    double min_z = 1.0e300;
    double max_z = -1.0e300;
};

Bounds BoundsOf(const RenderMeshData& mesh) {
    Bounds bounds;
    for (const auto& p : mesh.positions) {
        bounds.min_x = std::min(bounds.min_x, static_cast<double>(p.x));
        bounds.max_x = std::max(bounds.max_x, static_cast<double>(p.x));
        bounds.min_y = std::min(bounds.min_y, static_cast<double>(p.y));
        bounds.max_y = std::max(bounds.max_y, static_cast<double>(p.y));
        bounds.min_z = std::min(bounds.min_z, static_cast<double>(p.z));
        bounds.max_z = std::max(bounds.max_z, static_cast<double>(p.z));
    }
    return bounds;
}

bool IsWallBounds(const RenderMeshData& mesh) {
    if (mesh.positions.empty()) {
        return false;
    }
    const Bounds b = BoundsOf(mesh);
    return std::fabs(b.min_x - 0.0) <= kBoundsMargin &&
           std::fabs(b.max_x - kWallLength) <= kBoundsMargin &&
           std::fabs(b.min_y + kThickness / 2.0) <= kBoundsMargin &&
           std::fabs(b.max_y - kThickness / 2.0) <= kBoundsMargin &&
           std::fabs(b.min_z - 0.0) <= kBoundsMargin &&
           std::fabs(b.max_z - kHeight) <= kBoundsMargin;
}

bool VolumeIs(const RenderMeshData& mesh, double expected) {
    return std::fabs(EnclosedVolume(mesh) - expected) <= kVolumeMargin;
}

bool SameMeshBits(const RenderMeshData& a, const RenderMeshData& b) {
    if (a.topology != b.topology || a.indices != b.indices ||
        a.positions.size() != b.positions.size() || a.normals.size() != b.normals.size()) {
        return false;
    }
    const auto same = [](float x, float y) {
        return std::bit_cast<std::uint32_t>(x) == std::bit_cast<std::uint32_t>(y);
    };
    for (std::size_t i = 0; i < a.positions.size(); ++i) {
        if (!same(a.positions[i].x, b.positions[i].x) ||
            !same(a.positions[i].y, b.positions[i].y) ||
            !same(a.positions[i].z, b.positions[i].z)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.normals.size(); ++i) {
        if (!same(a.normals[i].x, b.normals[i].x) || !same(a.normals[i].y, b.normals[i].y) ||
            !same(a.normals[i].z, b.normals[i].z)) {
            return false;
        }
    }
    return true;
}

bool SameScene(const std::vector<RenderMeshData>& a, const std::vector<RenderMeshData>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!SameMeshBits(a[i], b[i])) {
            return false;
        }
    }
    return true;
}

// --- evidence bookkeeping ------------------------------------------------------------------

struct Metric {
    std::string name;
    double value;
};

// Everything the matrix records. `meshes` collects every mesh the workflow
// produced during cases B-L, so that case M can drive each one through the real
// renderer.
struct Evidence {
    std::array<bool, kCaseCount> passed{};
    std::vector<std::string> notes;
    std::vector<Metric> metrics;
    std::vector<RenderMeshData> meshes;
};

// One case's expectation recorder. A failed expectation marks the case failed
// and records which expectation, so a failing JSON says why.
class Case {
public:
    Case(Evidence& evidence, char letter) : evidence_(evidence), letter_(letter) {}

    void Expect(bool condition, const char* what) {
        if (!condition) {
            ok_ = false;
            evidence_.notes.push_back(std::string("case_") + letter_ + ": " + what);
        }
    }

    void Measure(const char* name, double value) {
        evidence_.metrics.push_back(Metric{std::string("case_") + letter_ + "_" + name, value});
    }

    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    Evidence& evidence_;
    char letter_;
    bool ok_ = true;
};

// --- fixtures ------------------------------------------------------------------------------

struct Fixture {
    Vs1Workflow workflow;
    ElementId level;
    ElementId wall;

    Fixture() = default;
    explicit Fixture(ElementIdGenerator generator) : workflow(generator) {}
};

// A Level at elevation 0 and the acceptance wall, both through the workflow.
bool BuildBaseModel(Fixture& fixture) {
    const CreatedElement level = fixture.workflow.CreateLevel(0.0);
    if (!level.result.ok()) {
        return false;
    }
    fixture.level = level.id;
    const CreatedElement wall = fixture.workflow.CreateStraightWall(
        fixture.level, Point2D{0.0, 0.0}, Point2D{kWallLength, 0.0}, kThickness, kHeight, 0.0);
    if (!wall.result.ok()) {
        return false;
    }
    fixture.wall = wall.id;
    return true;
}

struct Openings {
    ElementId door;
    ElementId window;
};

bool AddStandardOpenings(Fixture& fixture, Openings& openings) {
    const CreatedElement door =
        fixture.workflow.CreateDoor(fixture.wall, kDoorCenter, kDoorWidth, kDoorHeight);
    if (!door.result.ok()) {
        return false;
    }
    openings.door = door.id;
    const CreatedElement window = fixture.workflow.CreateWindow(
        fixture.wall, kWindowCenter, kWindowWidth, kWindowHeight, kWindowSill);
    if (!window.result.ok()) {
        return false;
    }
    openings.window = window.id;
    return true;
}

// The complete rebuilt scene; records the meshes into the evidence on success.
struct Scene {
    bool ok = false;
    std::vector<RenderMeshData> meshes;
};

Scene Rebuild(const Vs1Workflow& workflow, Evidence& evidence) {
    Scene scene;
    SceneMeshes built = workflow.RebuildWallMeshes();
    if (!built.result.ok()) {
        return scene;
    }
    for (const RenderMeshData& mesh : built.meshes) {
        evidence.meshes.push_back(mesh);
    }
    scene.meshes = std::move(built.meshes);
    scene.ok = true;
    return scene;
}

// The one-wall mesh of a Rebuild, or nullptr when the scene is not exactly one
// valid wall mesh.
const RenderMeshData* OneMesh(const Scene& scene) {
    if (!scene.ok || scene.meshes.size() != 1U) {
        return nullptr;
    }
    return &scene.meshes.front();
}

// The probe point is nudged by a small irrational-looking offset so that no
// probe line ever lies exactly on a triangle edge, whatever diagonal the
// tessellation chose. Every probe is at least 0.05 inside its region.
constexpr double kProbeDx = 0.0173;
constexpr double kProbeDz = 0.0091;

bool Probe(const RenderMeshData& mesh, double x, double z, int expected_hits) {
    return HitsAlongThickness(mesh, x + kProbeDx, z + kProbeDz) == expected_hits;
}

// Everything committed, plus the rebuilt scene: used to prove that a rejected
// operation leaves model state and render result unchanged.
struct Snapshot {
    std::vector<Level> levels;
    std::vector<StraightWall> walls;
    std::vector<Door> doors;
    std::vector<Window> windows;
    Scene scene;
};

Snapshot Take(const Vs1Workflow& workflow, Evidence& evidence) {
    Snapshot snapshot;
    snapshot.levels = workflow.ListLevels();
    snapshot.walls = workflow.ListWalls();
    snapshot.doors = workflow.ListDoors();
    snapshot.windows = workflow.ListWindows();
    snapshot.scene = Rebuild(workflow, evidence);
    return snapshot;
}

bool SameSnapshot(const Snapshot& a, const Snapshot& b) {
    return a.scene.ok && b.scene.ok && a.levels == b.levels && a.walls == b.walls &&
           a.doors == b.doors && a.windows == b.windows &&
           SameScene(a.scene.meshes, b.scene.meshes);
}

bool IsRejectedWith(const WorkflowResult& result, CommandResultCode code) {
    return result.code == WorkflowCode::CommandRejected && result.command.code == code;
}

bool IsRejected(const WorkflowResult& result) {
    return result.code == WorkflowCode::CommandRejected && !result.command.ok();
}

// A generator that hands out production identities for a fixed number of calls
// and then fails, so a post-setup identity failure can be exercised against the
// production workflow without a test-only production API.
std::atomic<int> g_identity_budget{0};

std::optional<ElementId> BudgetedGenerator() noexcept {
    if (g_identity_budget.fetch_sub(1) <= 0) {
        return std::nullopt;
    }
    return bim::model::GenerateElementId();
}

// --- the acceptance cases -------------------------------------------------------------------

// A. The process entered the production VS2 acceptance mode: the production
// workflow (production identity generator) is live and accepted a Level and a
// StraightWall through bim::commands, and bim::query reads them back.
bool CaseA(Evidence& evidence, Fixture& main_fixture) {
    Case c(evidence, 'A');
    const bool built = BuildBaseModel(main_fixture);
    c.Expect(built, "the production workflow did not accept the Level and the StraightWall");
    c.Expect(bim::model::IsValid(main_fixture.level) && bim::model::IsValid(main_fixture.wall),
             "a production-generated ElementId is not valid");
    c.Expect(main_fixture.workflow.ListLevels().size() == 1U, "bim::query does not list the Level");
    c.Expect(main_fixture.workflow.ListWalls().size() == 1U, "bim::query does not list the wall");
    c.Expect(main_fixture.workflow.ListDoors().empty() &&
                 main_fixture.workflow.ListWindows().empty(),
             "a fresh model hosts a Door or Window");
    return c.ok();
}

// B. A StraightWall with zero hosted elements produces a valid, complete wall.
bool CaseB(Evidence& evidence, Fixture& f, RenderMeshData& baseline) {
    Case c(evidence, 'B');
    const Scene scene = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh = OneMesh(scene);
    c.Expect(mesh != nullptr, "RebuildWallMeshes did not produce exactly one wall mesh");
    if (mesh == nullptr) {
        return false;
    }
    baseline = *mesh;
    c.Expect(bim::viewport::ValidateMesh(*mesh).IsOk(), "the zero-hosted mesh is not valid");
    c.Expect(VolumeIs(*mesh, kWallVolume), "the zero-hosted wall volume is not the full wall");
    c.Expect(IsWallBounds(*mesh), "the zero-hosted wall bounds are not the wall box");
    c.Expect(Probe(*mesh, kDoorCenter, 1.0, kSolid) && Probe(*mesh, kWindowCenter, 1.5, kSolid),
             "a zero-hosted wall has an opening");
    c.Measure("volume", EnclosedVolume(*mesh));
    return c.ok();
}

// C. CreateDoor produces an actual opening-effect mesh: the Door footprint is
// void in the finished mesh and the rest of the wall is untouched.
bool CaseC(Evidence& evidence, Fixture& f, const RenderMeshData& baseline, Door& door_out,
           RenderMeshData& with_door) {
    Case c(evidence, 'C');
    const CreatedElement door = f.workflow.CreateDoor(f.wall, kDoorCenter, kDoorWidth, kDoorHeight);
    c.Expect(door.result.ok() && bim::model::IsValid(door.id), "CreateDoor was rejected");
    if (!door.result.ok()) {
        return false;
    }
    const std::optional<Door> found = f.workflow.FindDoor(door.id);
    c.Expect(found.has_value() && f.workflow.ListDoors().size() == 1U, "the Door is not committed");
    if (found.has_value()) {
        door_out = *found;
    }
    const Scene scene = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh = OneMesh(scene);
    c.Expect(mesh != nullptr, "the scene with a Door did not rebuild");
    if (mesh == nullptr) {
        return false;
    }
    with_door = *mesh;
    c.Expect(bim::viewport::ValidateMesh(*mesh).IsOk(), "the Door mesh is not valid");
    c.Expect(!SameMeshBits(*mesh, baseline), "the Door did not change the rendered mesh");
    c.Expect(VolumeIs(*mesh, kWallVolume - Volume(kDoorWidth, kDoorHeight)),
             "the Door void volume is not the Door volume");
    c.Expect(IsWallBounds(*mesh), "the wall bounds changed");
    c.Expect(Probe(*mesh, kDoorCenter, 1.0, kOpen) && Probe(*mesh, kDoorCenter, 0.5, kOpen),
             "the Door footprint is not an opening");
    c.Expect(Probe(*mesh, kDoorCenter, 2.5, kSolid), "the wall above the Door is not solid");
    c.Expect(Probe(*mesh, 4.0, 1.5, kSolid) && Probe(*mesh, 8.0, 1.0, kSolid),
             "the wall away from the Door is not solid");
    c.Measure("volume", EnclosedVolume(*mesh));
    return c.ok();
}

// D. CreateWindow produces an actual, elevated opening-effect mesh. A Window
// alone on its own wall: open between sill and head, solid above and below.
bool CaseD(Evidence& evidence) {
    Case c(evidence, 'D');
    Fixture f;
    c.Expect(BuildBaseModel(f), "the base model was rejected");
    const CreatedElement window =
        f.workflow.CreateWindow(f.wall, kWindowCenter, kWindowWidth, kWindowHeight, kWindowSill);
    c.Expect(window.result.ok() && bim::model::IsValid(window.id), "CreateWindow was rejected");
    if (!window.result.ok()) {
        return false;
    }
    c.Expect(f.workflow.FindWindow(window.id).has_value() && f.workflow.ListWindows().size() == 1U,
             "the Window is not committed");
    const Scene scene = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh = OneMesh(scene);
    c.Expect(mesh != nullptr, "the scene with a Window did not rebuild");
    if (mesh == nullptr) {
        return false;
    }
    c.Expect(bim::viewport::ValidateMesh(*mesh).IsOk(), "the Window mesh is not valid");
    c.Expect(VolumeIs(*mesh, kWallVolume - Volume(kWindowWidth, kWindowHeight)),
             "the Window void volume is not the Window volume");
    c.Expect(IsWallBounds(*mesh), "the wall bounds changed");
    c.Expect(Probe(*mesh, kWindowCenter, 1.5, kOpen), "the Window footprint is not an opening");
    c.Expect(Probe(*mesh, kWindowCenter, 0.5, kSolid),
             "the wall below the sill is not solid (the opening is not elevated)");
    c.Expect(Probe(*mesh, kWindowCenter, 2.5, kSolid), "the wall above the Window is not solid");
    c.Expect(Probe(*mesh, kDoorCenter, 1.0, kSolid), "the wall away from the Window is not solid");
    c.Measure("volume", EnclosedVolume(*mesh));
    return c.ok();
}

// E. A Door and a Window coexist on one StraightWall, each its own opening.
bool CaseE(Evidence& evidence, Fixture& f, const RenderMeshData& with_door, Window& window_out,
           RenderMeshData& with_both) {
    Case c(evidence, 'E');
    const CreatedElement window =
        f.workflow.CreateWindow(f.wall, kWindowCenter, kWindowWidth, kWindowHeight, kWindowSill);
    c.Expect(window.result.ok() && bim::model::IsValid(window.id), "CreateWindow was rejected");
    if (!window.result.ok()) {
        return false;
    }
    const std::optional<Window> found = f.workflow.FindWindow(window.id);
    c.Expect(found.has_value(), "the Window is not committed");
    if (found.has_value()) {
        window_out = *found;
    }
    c.Expect(f.workflow.ListDoors().size() == 1U && f.workflow.ListWindows().size() == 1U,
             "the wall does not host exactly one Door and one Window");
    const Scene scene = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh = OneMesh(scene);
    c.Expect(mesh != nullptr, "the scene with a Door and a Window did not rebuild");
    if (mesh == nullptr) {
        return false;
    }
    with_both = *mesh;
    c.Expect(bim::viewport::ValidateMesh(*mesh).IsOk(), "the combined mesh is not valid");
    c.Expect(!SameMeshBits(*mesh, with_door), "the Window did not change the rendered mesh");
    c.Expect(VolumeIs(*mesh, kWallVolume - Volume(kDoorWidth, kDoorHeight) -
                                 Volume(kWindowWidth, kWindowHeight)),
             "the combined void volume is not the sum of the Door and the Window");
    c.Expect(IsWallBounds(*mesh), "the wall bounds changed");
    c.Expect(Probe(*mesh, kDoorCenter, 1.0, kOpen), "the Door opening is missing");
    c.Expect(Probe(*mesh, kWindowCenter, 1.5, kOpen), "the Window opening is missing");
    c.Expect(Probe(*mesh, kWindowCenter, 0.5, kSolid) && Probe(*mesh, kDoorCenter, 2.5, kSolid) &&
                 Probe(*mesh, 4.0, 1.5, kSolid),
             "the wall between and around the openings is not solid");
    c.Measure("volume", EnclosedVolume(*mesh));
    return c.ok();
}

// The Door of F: moved, widened and heightened (u [2.4, 3.6], z [0, 2.2]).
constexpr double kDoorCenter2 = 3.0;
constexpr double kDoorWidth2 = 1.2;
constexpr double kDoorHeight2 = 2.2;

// F. ChangeDoor changes the real rendered geometry.
bool CaseF(Evidence& evidence, Fixture& f, const Door& door, const RenderMeshData& before,
           RenderMeshData& after_out) {
    Case c(evidence, 'F');
    const WorkflowResult changed =
        f.workflow.ChangeDoor(door.id, kDoorCenter2, kDoorWidth2, kDoorHeight2);
    c.Expect(changed.ok(), "ChangeDoor was rejected");
    if (!changed.ok()) {
        return false;
    }
    const std::optional<Door> found = f.workflow.FindDoor(door.id);
    c.Expect(found.has_value() && found->host_wall_id == door.host_wall_id &&
                 found->center_u == kDoorCenter2 && found->width == kDoorWidth2 &&
                 found->height == kDoorHeight2,
             "the committed Door does not carry the changed values and the same host");
    const Scene scene = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh = OneMesh(scene);
    c.Expect(mesh != nullptr, "the scene after ChangeDoor did not rebuild");
    if (mesh == nullptr) {
        return false;
    }
    after_out = *mesh;
    c.Expect(bim::viewport::ValidateMesh(*mesh).IsOk(), "the changed-Door mesh is not valid");
    c.Expect(!SameMeshBits(*mesh, before), "ChangeDoor did not change the rendered mesh");
    c.Expect(VolumeIs(*mesh, kWallVolume - Volume(kDoorWidth2, kDoorHeight2) -
                                 Volume(kWindowWidth, kWindowHeight)),
             "the changed-Door volume does not match the changed Door");
    c.Expect(Probe(*mesh, kDoorCenter2, 1.0, kOpen) && Probe(*mesh, kDoorCenter2, 2.1, kOpen),
             "the new Door footprint is not an opening");
    c.Expect(Probe(*mesh, kDoorCenter, 1.0, kSolid), "the old Door footprint was not closed again");
    c.Expect(Probe(*mesh, kWindowCenter, 1.5, kOpen), "the unchanged Window opening was lost");
    c.Measure("volume", EnclosedVolume(*mesh));
    return c.ok();
}

// The Window of G: moved, narrowed and lowered (u [7.0, 8.0], z [0.8, 2.0]).
constexpr double kWindowCenter2 = 7.5;
constexpr double kWindowWidth2 = 1.0;
constexpr double kWindowHeight2 = 1.2;
constexpr double kWindowSill2 = 0.8;

// G. ChangeWindow changes the real rendered geometry.
bool CaseG(Evidence& evidence, Fixture& f, const Window& window, const RenderMeshData& before,
           RenderMeshData& after_out) {
    Case c(evidence, 'G');
    const WorkflowResult changed = f.workflow.ChangeWindow(window.id, kWindowCenter2, kWindowWidth2,
                                                           kWindowHeight2, kWindowSill2);
    c.Expect(changed.ok(), "ChangeWindow was rejected");
    if (!changed.ok()) {
        return false;
    }
    const std::optional<Window> found = f.workflow.FindWindow(window.id);
    c.Expect(found.has_value() && found->host_wall_id == window.host_wall_id &&
                 found->center_u == kWindowCenter2 && found->width == kWindowWidth2 &&
                 found->height == kWindowHeight2 && found->sill_height == kWindowSill2,
             "the committed Window does not carry the changed values and the same host");
    const Scene scene = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh = OneMesh(scene);
    c.Expect(mesh != nullptr, "the scene after ChangeWindow did not rebuild");
    if (mesh == nullptr) {
        return false;
    }
    after_out = *mesh;
    c.Expect(bim::viewport::ValidateMesh(*mesh).IsOk(), "the changed-Window mesh is not valid");
    c.Expect(!SameMeshBits(*mesh, before), "ChangeWindow did not change the rendered mesh");
    c.Expect(VolumeIs(*mesh, kWallVolume - Volume(kDoorWidth2, kDoorHeight2) -
                                 Volume(kWindowWidth2, kWindowHeight2)),
             "the changed-Window volume does not match the changed Window");
    c.Expect(Probe(*mesh, kWindowCenter2, 1.4, kOpen) && Probe(*mesh, kWindowCenter2, 0.9, kOpen),
             "the new Window footprint is not an opening");
    c.Expect(Probe(*mesh, kWindowCenter2, 0.5, kSolid), "the wall below the new sill is not solid");
    c.Expect(Probe(*mesh, kWindowCenter, 1.5, kSolid),
             "the old Window footprint was not closed again");
    c.Expect(Probe(*mesh, kDoorCenter2, 1.0, kOpen), "the unchanged Door opening was lost");
    c.Measure("volume", EnclosedVolume(*mesh));
    return c.ok();
}

// H. Deleting a hosted Door or Window restores the affected wall geometry, and
// deleting both restores exactly the zero-hosted wall.
bool CaseH(Evidence& evidence, Fixture& f, const Door& door, const Window& window,
           const RenderMeshData& baseline) {
    Case c(evidence, 'H');
    const WorkflowResult removed_door = f.workflow.RemoveElement(door.id);
    c.Expect(removed_door.ok(), "deleting the Door was rejected");
    c.Expect(!f.workflow.FindDoor(door.id).has_value() && f.workflow.ListDoors().empty(),
             "the deleted Door is still committed");
    c.Expect(f.workflow.ListWalls().size() == 1U, "deleting the Door removed the wall");
    const Scene after_door = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh_door = OneMesh(after_door);
    c.Expect(mesh_door != nullptr, "the scene after the Door deletion did not rebuild");
    if (mesh_door != nullptr) {
        c.Expect(VolumeIs(*mesh_door, kWallVolume - Volume(kWindowWidth2, kWindowHeight2)),
                 "the Door void was not restored to solid wall");
        c.Expect(Probe(*mesh_door, kDoorCenter2, 1.0, kSolid),
                 "the deleted Door footprint is still open");
        c.Expect(Probe(*mesh_door, kWindowCenter2, 1.4, kOpen),
                 "deleting the Door closed the Window");
    }
    const WorkflowResult removed_window = f.workflow.RemoveElement(window.id);
    c.Expect(removed_window.ok(), "deleting the Window was rejected");
    c.Expect(!f.workflow.FindWindow(window.id).has_value() && f.workflow.ListWindows().empty(),
             "the deleted Window is still committed");
    const Scene after_window = Rebuild(f.workflow, evidence);
    const RenderMeshData* mesh_window = OneMesh(after_window);
    c.Expect(mesh_window != nullptr, "the scene after the Window deletion did not rebuild");
    if (mesh_window != nullptr) {
        c.Expect(VolumeIs(*mesh_window, kWallVolume), "the wall volume was not fully restored");
        c.Expect(SameMeshBits(*mesh_window, baseline),
                 "the restored wall is not the zero-hosted wall");
        c.Measure("volume", EnclosedVolume(*mesh_window));
    }
    return c.ok();
}

// I. An invalid hosted mutation is rejected through the production commands,
// and neither the committed model nor the accepted render result changes.
bool CaseI(Evidence& evidence, Fixture& f, const Openings& openings) {
    Case c(evidence, 'I');
    const Snapshot before = Take(f.workflow, evidence);
    c.Expect(before.scene.ok && !before.doors.empty() && !before.windows.empty(),
             "the invalid-mutation baseline is not a hosted scene");

    const auto expect_unchanged = [&](const char* what) {
        const Snapshot after = Take(f.workflow, evidence);
        c.Expect(SameSnapshot(before, after), what);
    };

    const CreatedElement out_of_bounds = f.workflow.CreateDoor(f.wall, 0.2, 1.0, 2.0);
    c.Expect(IsRejectedWith(out_of_bounds.result, CommandResultCode::HostedOpeningOutOfBounds),
             "a Door outside the wall was not rejected as out of bounds");
    expect_unchanged("an out-of-bounds CreateDoor changed state or render");

    const CreatedElement conflicting =
        f.workflow.CreateWindow(f.wall, kDoorCenter, kDoorWidth, kWindowHeight, kWindowSill);
    c.Expect(IsRejectedWith(conflicting.result, CommandResultCode::HostedOpeningConflict),
             "a Window overlapping the Door was not rejected as a conflict");
    expect_unchanged("a conflicting CreateWindow changed state or render");

    const WorkflowResult moved_onto_window =
        f.workflow.ChangeDoor(openings.door, kWindowCenter, kDoorWidth, kDoorHeight);
    c.Expect(IsRejectedWith(moved_onto_window, CommandResultCode::HostedOpeningConflict),
             "a Door moved onto the Window was not rejected as a conflict");
    expect_unchanged("a conflicting ChangeDoor changed state or render");

    const WorkflowResult too_tall = f.workflow.ChangeWindow(openings.window, kWindowCenter,
                                                            kWindowWidth, kWindowHeight, kHeight);
    c.Expect(IsRejected(too_tall), "a Window rising above the wall was not rejected");
    expect_unchanged("an out-of-bounds ChangeWindow changed state or render");

    ElementId unknown;
    unknown.bytes[0] = 0xEE;
    unknown.bytes[15] = 0xEE;
    const CreatedElement unhosted = f.workflow.CreateDoor(unknown, 5.0, 1.0, 2.0);
    c.Expect(IsRejected(unhosted.result), "a Door on a missing host wall was not rejected");
    expect_unchanged("a Door on a missing host changed state or render");

    const WorkflowResult missing_door = f.workflow.ChangeDoor(unknown, 5.0, 1.0, 2.0);
    c.Expect(IsRejected(missing_door), "changing a missing Door was not rejected");
    expect_unchanged("changing a missing Door changed state or render");

    // A failed identity generation is fail-closed: no mutation, no render change.
    Fixture budgeted(&BudgetedGenerator);
    g_identity_budget.store(2); // the Level and the wall
    c.Expect(BuildBaseModel(budgeted), "the budgeted base model was rejected");
    const Snapshot budget_before = Take(budgeted.workflow, evidence);
    const CreatedElement no_identity =
        budgeted.workflow.CreateDoor(budgeted.wall, kDoorCenter, kDoorWidth, kDoorHeight);
    c.Expect(no_identity.result.code == WorkflowCode::IdentityGenerationFailed,
             "an identity generation failure was not reported");
    const CreatedElement no_window_identity = budgeted.workflow.CreateWindow(
        budgeted.wall, kWindowCenter, kWindowWidth, kWindowHeight, kWindowSill);
    c.Expect(no_window_identity.result.code == WorkflowCode::IdentityGenerationFailed,
             "a Window identity generation failure was not reported");
    const Snapshot budget_after = Take(budgeted.workflow, evidence);
    c.Expect(SameSnapshot(budget_before, budget_after) && budget_after.doors.empty() &&
                 budget_after.windows.empty(),
             "an identity generation failure changed state or render");
    g_identity_budget.store(0);
    return c.ok();
}

// J. Save then Open reconstructs the hosted state and the hosted geometry, and a
// failed Open leaves the live document as it was.
bool CaseJ(Evidence& evidence, Fixture& source, const std::filesystem::path& file) {
    Case c(evidence, 'J');
    std::error_code ec;
    std::filesystem::remove(file, ec);
    const Snapshot before = Take(source.workflow, evidence);
    c.Expect(before.scene.ok && before.doors.size() == 1U && before.windows.size() == 1U,
             "the Save source is not a hosted scene");
    const WorkflowResult saved = source.workflow.Save(file);
    c.Expect(saved.ok(), "Save was rejected");
    if (!saved.ok()) {
        return false;
    }
    Fixture reopened;
    const WorkflowResult opened = reopened.workflow.Open(file);
    c.Expect(opened.ok(), "Open was rejected");
    if (opened.ok()) {
        const Snapshot after = Take(reopened.workflow, evidence);
        c.Expect(after.levels == before.levels && after.walls == before.walls,
                 "Open did not reconstruct the Level and the wall");
        c.Expect(after.doors == before.doors && after.windows == before.windows,
                 "Open did not reconstruct the hosted Door and Window");
        c.Expect(SameSnapshot(before, after),
                 "the reopened scene is not the saved scene (state or geometry)");
        const RenderMeshData* mesh = OneMesh(after.scene);
        c.Expect(mesh != nullptr, "the reopened scene is not one wall mesh");
        if (mesh != nullptr) {
            c.Expect(bim::viewport::ValidateMesh(*mesh).IsOk(), "the reopened mesh is not valid");
            c.Expect(VolumeIs(*mesh, kWallVolume - Volume(kDoorWidth, kDoorHeight) -
                                         Volume(kWindowWidth, kWindowHeight)),
                     "the reopened void volume is not the hosted void volume");
            c.Expect(Probe(*mesh, kDoorCenter, 1.0, kOpen) &&
                         Probe(*mesh, kWindowCenter, 1.5, kOpen) && Probe(*mesh, 4.0, 1.5, kSolid),
                     "the reopened wall does not have its openings");
        }

        // A failed Open preserves the previous live document.
        std::filesystem::path missing = file;
        missing += ".missing";
        std::filesystem::remove(missing, ec);
        const WorkflowResult failed = reopened.workflow.Open(missing);
        c.Expect(failed.code == WorkflowCode::OpenFailed, "Open of a missing file did not fail");
        const Snapshot preserved = Take(reopened.workflow, evidence);
        c.Expect(SameSnapshot(before, preserved), "a failed Open changed the live document");
    }
    std::filesystem::remove(file, ec);
    return c.ok();
}

// K. Repeated RebuildWallMeshes is deterministic and equivalent.
bool CaseK(Evidence& evidence, const Fixture& f) {
    Case c(evidence, 'K');
    const Scene first = Rebuild(f.workflow, evidence);
    c.Expect(first.ok && first.meshes.size() == 1U, "the first rebuild failed");
    for (int i = 0; i < 3; ++i) {
        const Scene again = Rebuild(f.workflow, evidence);
        c.Expect(again.ok && first.ok && SameScene(first.meshes, again.meshes),
                 "a repeated rebuild is not bit-identical");
    }
    if (first.ok && first.meshes.size() == 1U) {
        c.Expect(VolumeIs(first.meshes.front(), kWallVolume - Volume(kDoorWidth, kDoorHeight) -
                                                    Volume(kWindowWidth, kWindowHeight)),
                 "the repeated rebuild is not the hosted wall");
    }
    return c.ok();
}

// L. The no-hosted VS1 path remains accepted: a zero-hosted wall is exactly the
// analytic VS1 wall mesh, and a multi-wall zero-hosted scene rebuilds whole.
bool CaseL(Evidence& evidence) {
    Case c(evidence, 'L');
    // The VS1 oracle: the presentation bridge's own VS1 builder on the frame the
    // document derives for the acceptance wall (origin (0, -0.25, 0), U = +X,
    // V = +Y, direction +Z). It is production code, called, not re-implemented.
    bim::geometry_api::LinearExtrusionSpec spec;
    spec.profile.origin.x = 0.0;
    spec.profile.origin.y = -kThickness / 2.0;
    spec.profile.origin.z = 0.0;
    spec.profile.u_axis.x = 1.0;
    spec.profile.u_axis.y = 0.0;
    spec.profile.u_axis.z = 0.0;
    spec.profile.v_axis.x = 0.0;
    spec.profile.v_axis.y = 1.0;
    spec.profile.v_axis.z = 0.0;
    spec.profile.size_u = kWallLength;
    spec.profile.size_v = kThickness;
    spec.direction.x = 0.0;
    spec.direction.y = 0.0;
    spec.direction.z = 1.0;
    spec.distance = kHeight;
    const bim::presentation::WallMeshResult oracle =
        bim::presentation::BuildWallMesh(spec, kVs1GeometryTolerance);
    c.Expect(oracle.ok(), "the VS1 analytic wall mesh could not be built");

    Fixture one;
    c.Expect(BuildBaseModel(one), "the base model was rejected");
    const Scene single = Rebuild(one.workflow, evidence);
    const RenderMeshData* mesh = OneMesh(single);
    c.Expect(mesh != nullptr, "the zero-hosted scene did not rebuild");
    if (mesh != nullptr && oracle.ok()) {
        c.Expect(SameMeshBits(*mesh, oracle.mesh),
                 "a zero-hosted wall is not the VS1 analytic mesh");
        c.Expect(mesh->positions.size() == 24U && mesh->normals.size() == 24U &&
                     mesh->indices.size() == 36U,
                 "a zero-hosted wall is not the 24 / 24 / 36 VS1 mesh");
    }

    // Two zero-hosted walls: the complete scene is returned, one VS1 mesh each.
    Fixture two;
    c.Expect(BuildBaseModel(two), "the two-wall base model was rejected");
    const CreatedElement second = two.workflow.CreateStraightWall(two.level, Point2D{0.0, 5.0},
                                                                  Point2D{0.0, 9.0}, 0.3, 2.5, 0.0);
    c.Expect(second.result.ok(), "the second wall was rejected");
    const Scene scene = Rebuild(two.workflow, evidence);
    c.Expect(scene.ok && scene.meshes.size() == 2U, "the two-wall scene is not two meshes");
    int equal_to_oracle = 0;
    for (const RenderMeshData& m : scene.meshes) {
        c.Expect(bim::viewport::ValidateMesh(m).IsOk() && m.positions.size() == 24U &&
                     m.indices.size() == 36U,
                 "a zero-hosted wall mesh is not a valid VS1 mesh");
        if (oracle.ok() && SameMeshBits(m, oracle.mesh)) {
            ++equal_to_oracle;
        }
    }
    c.Expect(equal_to_oracle == 1, "the acceptance wall is not exactly one of the two meshes");
    return c.ok();
}

// --- M, N: the real headless renderer -------------------------------------------------------

struct RendererOutcome {
    bool m_passed = false;
    bool n_passed = false;
};

RendererOutcome CaseMAndN(Evidence& evidence) {
    Case m(evidence, 'M');
    Case n(evidence, 'N');
    RendererOutcome outcome;

    m.Expect(evidence.meshes.size() >= 10U, "too few acceptance meshes were produced");
    bool all_valid = true;
    for (const RenderMeshData& mesh : evidence.meshes) {
        if (!bim::viewport::ValidateMesh(mesh).IsOk()) {
            all_valid = false;
        }
    }
    m.Expect(all_valid, "an acceptance mesh failed ValidateMesh");
    m.Measure("meshes", static_cast<double>(evidence.meshes.size()));

    Renderer renderer;
    RendererCreateInfo info;
    info.headless = true;
    info.widthPx = 64;
    info.heightPx = 64;
    const bool initialized = renderer.Initialize(info).IsOk();
    m.Expect(initialized, "the headless Renderer did not initialize");
    n.Expect(initialized, "the headless Renderer did not initialize");

    std::vector<RenderMeshHandle> handles;
    if (initialized) {
        for (const RenderMeshData& mesh : evidence.meshes) {
            const auto created = renderer.CreateMesh(mesh);
            if (!created.IsOk() || !created.Value().IsValid()) {
                m.Expect(false, "the Renderer rejected an acceptance mesh");
                break;
            }
            handles.push_back(created.Value());
        }
        m.Expect(handles.size() == evidence.meshes.size(),
                 "not every acceptance mesh reached the Renderer");
        bool all_destroyed = true;
        for (const RenderMeshHandle& handle : handles) {
            if (!renderer.DestroyMesh(handle).IsOk()) {
                all_destroyed = false;
            }
        }
        m.Expect(all_destroyed, "a Renderer mesh handle could not be destroyed");

        // N: every handle really is released, and the renderer shuts down.
        bool all_released = !handles.empty();
        for (const RenderMeshHandle& handle : handles) {
            const auto again = renderer.DestroyMesh(handle);
            if (again.IsOk() || again.Code() != ViewportErrorCode::ResourceNotFound) {
                all_released = false;
            }
        }
        n.Expect(all_released, "a destroyed Renderer mesh handle is still live");
        n.Expect(renderer.Shutdown().IsOk(), "the Renderer shutdown failed");
        n.Expect(!renderer.IsInitialized(), "the Renderer is still initialized after shutdown");
        n.Expect(!renderer.Shutdown().IsOk(), "a second Renderer shutdown unexpectedly succeeded");
        if (!handles.empty()) {
            n.Expect(!renderer.DestroyMesh(handles.front()).IsOk(),
                     "a handle outlived the Renderer shutdown");
        }
    }
    outcome.m_passed = m.ok();
    outcome.n_passed = n.ok();
    return outcome;
}

// --- evidence file ---------------------------------------------------------------------------

std::string EscapeJson(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 2U);
    for (const char ch : text) {
        switch (ch) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20U) {
                    out += ' ';
                } else {
                    out += ch;
                }
                break;
        }
    }
    return out;
}

std::string FormatNumber(double value) {
    std::array<char, 64> buffer{};
    const int written = std::snprintf(buffer.data(), buffer.size(), "%.6f", value);
    if (written <= 0) {
        return "0.000000";
    }
    return std::string(buffer.data());
}

std::string RenderJson(const Evidence& evidence, bool overall_passed) {
    std::string json = "{\n";
    json += std::string("  \"task\": \"") + kTaskId + "\",\n";
    json += std::string("  \"baseline_head\": \"") + kBaselineHead + "\",\n";
    json += std::string("  \"baseline_tree\": \"") + kBaselineTree + "\",\n";
    json += "  \"mode\": \"vs2-acceptance\",\n";
    for (std::size_t i = 0; i < kCaseCount; ++i) {
        json += std::string("  \"case_") + static_cast<char>('A' + i) +
                "\": " + (evidence.passed[i] ? "true" : "false") + ",\n";
    }
    json += std::string("  \"overall_passed\": ") + (overall_passed ? "true" : "false") + ",\n";
    json += "  \"metrics\": {";
    for (std::size_t i = 0; i < evidence.metrics.size(); ++i) {
        json += (i == 0U ? "\n    \"" : ",\n    \"") + EscapeJson(evidence.metrics[i].name) +
                "\": " + FormatNumber(evidence.metrics[i].value);
    }
    json += evidence.metrics.empty() ? "},\n" : "\n  },\n";
    json += "  \"failure_notes\": [";
    for (std::size_t i = 0; i < evidence.notes.size(); ++i) {
        json += (i == 0U ? "\n    \"" : ",\n    \"") + EscapeJson(evidence.notes[i]) + "\"";
    }
    json += evidence.notes.empty() ? "]\n" : "\n  ]\n";
    json += "}\n";
    return json;
}

bool WriteEvidence(const std::filesystem::path& path, const std::string& json) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << json;
    out.flush();
    return out.good();
}

} // namespace

int RunVs2AcceptanceMode(const Vs2AcceptanceOptions& options) {
    if (options.jsonOutputPath.empty()) {
        std::fputs("bim_desktop_spike: --vs2-acceptance requires a <json-path>\n", stderr);
        return 2;
    }
    const std::filesystem::path json_path(options.jsonOutputPath);

    Evidence evidence;
    std::array<bool, kCaseCount>& passed = evidence.passed;
    bool contained_failure = false;
    try {
        // The main hosted scenario, driven case by case on one workflow.
        Fixture main_fixture;
        RenderMeshData baseline;
        RenderMeshData with_door;
        RenderMeshData with_both;
        RenderMeshData with_door_changed;
        RenderMeshData with_window_changed;
        Door door;
        Window window;

        passed[0] = CaseA(evidence, main_fixture);
        passed[1] = CaseB(evidence, main_fixture, baseline);
        passed[2] = CaseC(evidence, main_fixture, baseline, door, with_door);
        passed[3] = CaseD(evidence);
        passed[4] = CaseE(evidence, main_fixture, with_door, window, with_both);
        passed[5] = CaseF(evidence, main_fixture, door, with_both, with_door_changed);
        passed[6] = CaseG(evidence, main_fixture, window, with_door_changed, with_window_changed);
        passed[7] = CaseH(evidence, main_fixture, door, window, baseline);

        // The standard separated pair, used for the rejection, persistence and
        // determinism cases.
        Fixture hosted;
        Openings openings;
        const bool hosted_ready = BuildBaseModel(hosted) && AddStandardOpenings(hosted, openings);
        if (!hosted_ready) {
            evidence.notes.emplace_back("setup: the standard hosted scenario was rejected");
        }
        passed[8] = hosted_ready && CaseI(evidence, hosted, openings);
        std::filesystem::path document_path = json_path;
        document_path += ".vs2_t006_document.bim";
        passed[9] = hosted_ready && CaseJ(evidence, hosted, document_path);
        passed[10] = hosted_ready && CaseK(evidence, hosted);
        passed[11] = CaseL(evidence);

        const RendererOutcome renderer = CaseMAndN(evidence);
        passed[12] = renderer.m_passed;
        passed[13] = renderer.n_passed;
    } catch (const std::exception& ex) {
        contained_failure = true;
        evidence.notes.push_back(std::string("contained exception: ") + ex.what());
    } catch (...) {
        contained_failure = true;
        evidence.notes.emplace_back("contained unknown exception");
    }

    const bool all_cases = std::all_of(passed.begin(), passed.end(), [](bool ok) { return ok; });
    const bool overall_passed = all_cases && !contained_failure;
    const bool written = WriteEvidence(json_path, RenderJson(evidence, overall_passed));
    if (!written) {
        std::fputs("bim_desktop_spike: --vs2-acceptance could not write the evidence file\n",
                   stderr);
        return 1;
    }
    return overall_passed ? 0 : 1;
}

} // namespace bim::desktop
