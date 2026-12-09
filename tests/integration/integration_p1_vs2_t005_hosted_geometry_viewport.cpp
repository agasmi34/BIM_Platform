// P1-VS2-T005 Hosted Opening Geometry & Viewport Bridge - end-to-end proof
// (Architecture Gate BIM-AG-P1-VS2-T005; Implementation Brief BIM-IB-P1-VS2-T005).
//
// The production flow under test:
//
//   StraightWall + hosted Door / Window            (bim::document, committed state)
//     -> bim::geometry_api::HostedWallGeometrySpec (Document::FindHostedWallGeometry)
//     -> MakeLinearExtrusion / Cut / Tessellate     (public geometry operations, real kernel)
//     -> bim::presentation::BuildHostedWallMesh     (neutral bridge)
//     -> bim::viewport::RenderMeshData / ValidateMesh
//     -> headless bim::viewport_bgfx::Renderer CreateMesh / DestroyMesh.
//
// The opening geometry is proven from the finished mesh alone, so no kernel type is
// needed here: the mesh volume (divergence theorem) must equal the analytic volume of
// the wall minus its openings, and rays parallel to the wall thickness must pass
// through an opening and hit the wall (two surfaces) everywhere else. Every committed
// state is rebuilt from durable BIM values only (Save / Open); nothing derived is ever
// persisted.
//
// This target links document + presentation + geometry_api + geometry_occt + viewport +
// viewport_bgfx for TEST COMPOSITION ONLY; the production dependency directions
// (document and presentation never depend on the geometry kernel; the viewport never
// depends on either) are unchanged and are enforced by the architecture checker.
#include "bim/document/document.hpp"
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

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

using bim::document::Document;
using bim::document::DocumentResult;
using bim::document::DocumentResultCode;
using bim::geometry_api::GeometryTolerance;
using bim::geometry_api::HostedWallGeometrySpec;
using bim::geometry_api::LinearExtrusionSpec;
using bim::model::Door;
using bim::model::ElementId;
using bim::model::Level;
using bim::model::Point2D;
using bim::model::StraightWall;
using bim::model::Window;
using bim::presentation::BuildHostedWallMesh;
using bim::presentation::BuildWallMesh;
using bim::presentation::WallMeshErrorCode;
using bim::presentation::WallMeshResult;
using bim::viewport::RenderMeshData;
using bim::viewport::ViewportErrorCode;
using bim::viewport_bgfx::Renderer;
using bim::viewport_bgfx::RendererCreateInfo;

// The reference probe tolerance the geometry corpus uses.
constexpr GeometryTolerance kTolerance{1.0e-6, 1.0e-8};

// The wall under test runs along +X from 0 to 10 on the plan line y = 0, 0.5 thick and
// 3 high on a Level at elevation 0. The document therefore derives U = +X, V = +Y and
// W = +Z with the profile origin at (0, -0.25, 0): the wall is the box
// [0,10] x [-0.25,0.25] x [0,3] and its volume is 15.
constexpr double kWallLength = 10.0;
constexpr double kThickness = 0.5;
constexpr double kHeight = 3.0;
constexpr double kWallVolume = kWallLength * kThickness * kHeight;

ElementId Id(std::uint8_t last) {
    ElementId id;
    id.bytes[15] = last;
    return id;
}

const ElementId kLevel = Id(0x01);
const ElementId kWall = Id(0x10);

StraightWall MakeWall() {
    return StraightWall{.id = kWall,
                        .level_id = kLevel,
                        .start = Point2D{0.0, 0.0},
                        .end = Point2D{kWallLength, 0.0},
                        .thickness = kThickness,
                        .height = kHeight,
                        .base_offset = 0.0};
}

Door MakeDoor(std::uint8_t id_last, double center_u, double width, double height) {
    return Door{.id = Id(id_last),
                .host_wall_id = kWall,
                .center_u = center_u,
                .width = width,
                .height = height};
}

Window MakeWindow(std::uint8_t id_last, double center_u, double width, double sill, double height) {
    return Window{.id = Id(id_last),
                  .host_wall_id = kWall,
                  .center_u = center_u,
                  .width = width,
                  .height = height,
                  .sill_height = sill};
}

void RequireOk(const DocumentResult result) {
    INFO(bim::document::ToString(result.code));
    REQUIRE(result.ok());
}

void RequireCode(const DocumentResult result, DocumentResultCode expected) {
    INFO(bim::document::ToString(result.code));
    REQUIRE(result.code == expected);
}

// A document holding the Level and the wall only.
Document MakeBareDocument() {
    Document document;
    RequireOk(document.AddLevel(Level{.id = kLevel, .elevation = 0.0}));
    RequireOk(document.AddStraightWall(MakeWall()));
    return document;
}

// The standard separated pair: a Door over u [1.5, 2.5] and a Window over u [5.25, 6.75]
// at z [1, 2].
constexpr std::uint8_t kDoorId = 0x20;
constexpr std::uint8_t kWindowId = 0x21;
constexpr double kDoorVolume = 1.0 * kThickness * 2.0;
constexpr double kWindowVolume = 1.5 * kThickness * 1.0;

Door StandardDoor() {
    return MakeDoor(kDoorId, 2.0, 1.0, 2.0);
}
Window StandardWindow() {
    return MakeWindow(kWindowId, 6.0, 1.5, 1.0, 1.0);
}

Document MakeDocumentWithPair() {
    Document document = MakeBareDocument();
    RequireOk(document.AddDoor(StandardDoor()));
    RequireOk(document.AddWindow(StandardWindow()));
    return document;
}

// --- exact value comparison -------------------------------------------------------------

bool SameBits(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

bool SpecEqual(const LinearExtrusionSpec& a, const LinearExtrusionSpec& b) {
    const auto& p = a.profile;
    const auto& q = b.profile;
    return SameBits(p.origin.x, q.origin.x) && SameBits(p.origin.y, q.origin.y) &&
           SameBits(p.origin.z, q.origin.z) && SameBits(p.u_axis.x, q.u_axis.x) &&
           SameBits(p.u_axis.y, q.u_axis.y) && SameBits(p.u_axis.z, q.u_axis.z) &&
           SameBits(p.v_axis.x, q.v_axis.x) && SameBits(p.v_axis.y, q.v_axis.y) &&
           SameBits(p.v_axis.z, q.v_axis.z) && SameBits(p.size_u, q.size_u) &&
           SameBits(p.size_v, q.size_v) && SameBits(a.direction.x, b.direction.x) &&
           SameBits(a.direction.y, b.direction.y) && SameBits(a.direction.z, b.direction.z) &&
           SameBits(a.distance, b.distance);
}

bool HostedSpecEqual(const HostedWallGeometrySpec& a, const HostedWallGeometrySpec& b) {
    if (!SpecEqual(a.wall, b.wall) || a.opening_cutters.size() != b.opening_cutters.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.opening_cutters.size(); ++i) {
        if (!SpecEqual(a.opening_cutters[i], b.opening_cutters[i])) {
            return false;
        }
    }
    return true;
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
            !same(a.positions[i].z, b.positions[i].z) || !same(a.normals[i].x, b.normals[i].x) ||
            !same(a.normals[i].y, b.normals[i].y) || !same(a.normals[i].z, b.normals[i].z)) {
            return false;
        }
    }
    return true;
}

// --- committed state -> hosted specification -> mesh -------------------------------------

HostedWallGeometrySpec SpecOf(const Document& document) {
    const std::optional<HostedWallGeometrySpec> spec = document.FindHostedWallGeometry(kWall);
    REQUIRE(spec.has_value());
    return *spec;
}

RenderMeshData MeshOf(const HostedWallGeometrySpec& spec) {
    const WallMeshResult result = BuildHostedWallMesh(spec, kTolerance);
    INFO(static_cast<int>(result.code));
    REQUIRE(result.ok());
    return result.mesh;
}

RenderMeshData MeshOf(const Document& document) {
    return MeshOf(SpecOf(document));
}

// --- mesh measurements ------------------------------------------------------------------

// Volume enclosed by a closed, outward-wound triangle list (divergence theorem).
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

// Number of triangles a line parallel to Y (the wall thickness direction) through the
// plan-elevation point (x, z) passes through. Triangles that are edge-on to that line
// (the faces of an opening that run along the thickness) cover no area in the XZ
// projection and are skipped. The probe points used below never lie on an edge.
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

constexpr int kSolid = 2; // the front and the back face of the wall
constexpr int kOpen = 0;  // a real through-opening: nothing at all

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

void RequireWallBounds(const RenderMeshData& mesh) {
    const Bounds bounds = BoundsOf(mesh);
    REQUIRE(bounds.min_x == Catch::Approx(0.0).margin(1.0e-5));
    REQUIRE(bounds.max_x == Catch::Approx(kWallLength).margin(1.0e-5));
    REQUIRE(bounds.min_y == Catch::Approx(-kThickness / 2.0).margin(1.0e-5));
    REQUIRE(bounds.max_y == Catch::Approx(kThickness / 2.0).margin(1.0e-5));
    REQUIRE(bounds.min_z == Catch::Approx(0.0).margin(1.0e-5));
    REQUIRE(bounds.max_z == Catch::Approx(kHeight).margin(1.0e-5));
}

void RequireVolume(const RenderMeshData& mesh, double expected) {
    INFO("expected enclosed volume " << expected);
    REQUIRE(EnclosedVolume(mesh) == Catch::Approx(expected).margin(1.0e-3));
}

// Every stored normal is a unit vector that agrees with the triangle's own winding, and
// every position and normal is finite. (That the winding is outward is proven by the
// positive enclosed volume that equals the analytic volume.)
void RequireConsistentNormals(const RenderMeshData& mesh) {
    REQUIRE(mesh.normals.size() == mesh.positions.size());
    for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
        REQUIRE(std::isfinite(mesh.positions[i].x));
        REQUIRE(std::isfinite(mesh.positions[i].y));
        REQUIRE(std::isfinite(mesh.positions[i].z));
        const double nx = static_cast<double>(mesh.normals[i].x);
        const double ny = static_cast<double>(mesh.normals[i].y);
        const double nz = static_cast<double>(mesh.normals[i].z);
        REQUIRE(std::sqrt(nx * nx + ny * ny + nz * nz) == Catch::Approx(1.0).margin(1.0e-4));
    }
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto& a = mesh.positions[mesh.indices[i]];
        const auto& b = mesh.positions[mesh.indices[i + 1]];
        const auto& c = mesh.positions[mesh.indices[i + 2]];
        const double abx = static_cast<double>(b.x) - static_cast<double>(a.x);
        const double aby = static_cast<double>(b.y) - static_cast<double>(a.y);
        const double abz = static_cast<double>(b.z) - static_cast<double>(a.z);
        const double acx = static_cast<double>(c.x) - static_cast<double>(a.x);
        const double acy = static_cast<double>(c.y) - static_cast<double>(a.y);
        const double acz = static_cast<double>(c.z) - static_cast<double>(a.z);
        const double cx = aby * acz - abz * acy;
        const double cy = abz * acx - abx * acz;
        const double cz = abx * acy - aby * acx;
        const auto& n = mesh.normals[mesh.indices[i]];
        const double dot = cx * static_cast<double>(n.x) + cy * static_cast<double>(n.y) +
                           cz * static_cast<double>(n.z);
        REQUIRE(dot > 0.0);
    }
}

RendererCreateInfo HeadlessInfo() {
    RendererCreateInfo info;
    info.headless = true;
    info.widthPx = 640;
    info.heightPx = 480;
    return info;
}

// A unique durable path whose file (and SQLite sidecars) it removes on destruction.
class TempDatabasePath {
public:
    TempDatabasePath() : path_(MakeUniquePath()) { RemoveFiles(); }
    ~TempDatabasePath() { RemoveFiles(); }
    TempDatabasePath(const TempDatabasePath&) = delete;
    TempDatabasePath& operator=(const TempDatabasePath&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    static std::filesystem::path MakeUniquePath() {
        static std::atomic<std::uint64_t> counter{0};
        std::ostringstream name;
        name << "bim_p1_vs2_t005_" << std::chrono::steady_clock::now().time_since_epoch().count()
             << "_" << counter.fetch_add(1) << ".bimdb";
        return std::filesystem::temp_directory_path() / name.str();
    }
    void RemoveFiles() const {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
        std::filesystem::remove(std::filesystem::path(path_).concat("-wal"), ec);
        std::filesystem::remove(std::filesystem::path(path_).concat("-shm"), ec);
        std::filesystem::remove(std::filesystem::path(path_).concat("-journal"), ec);
    }

    std::filesystem::path path_;
};

// SQLite stores PRAGMA user_version as a big-endian 32-bit integer at byte 60 of the
// database header.
std::uint32_t DurableUserVersion(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.is_open());
    file.seekg(60);
    unsigned char bytes[4] = {0, 0, 0, 0};
    file.read(reinterpret_cast<char*>(bytes), 4);
    REQUIRE(file.gcount() == 4);
    return (static_cast<std::uint32_t>(bytes[0]) << 24) |
           (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

// Probe points. None lies on a mesh edge of the wall with the standard pair.
constexpr double kDoorX = 2.0137;
constexpr double kDoorZ = 1.0123;
constexpr double kWindowX = 6.0137;
constexpr double kWindowZ = 1.4123;
constexpr double kSolidX = 4.1234;
constexpr double kSolidZ = 1.2345;

} // namespace

// ---------------------------------------------------------------------------------------
// A. A wall without openings preserves the accepted VS1 behavior.
// ---------------------------------------------------------------------------------------
TEST_CASE("A: a wall without openings is the accepted VS1 wall", "[p1_vs2_t005][hosted]") {
    const Document document = MakeBareDocument();

    const HostedWallGeometrySpec spec = SpecOf(document);
    REQUIRE(spec.opening_cutters.empty());

    // FindWallGeometry keeps its VS1 meaning and is the base of the hosted read.
    const std::optional<LinearExtrusionSpec> base = document.FindWallGeometry(kWall);
    REQUIRE(base.has_value());
    REQUIRE(SpecEqual(spec.wall, *base));

    // The hosted path with zero cutters is the analytic VS1 mesh, bit for bit.
    const WallMeshResult vs1 = BuildWallMesh(*base, kTolerance);
    REQUIRE(vs1.ok());
    const RenderMeshData hosted = MeshOf(spec);
    REQUIRE(SameMeshBits(hosted, vs1.mesh));
    REQUIRE(hosted.positions.size() == 24);
    REQUIRE(hosted.indices.size() == 36);
    RequireVolume(hosted, kWallVolume);
    RequireWallBounds(hosted);

    // A hosted read of an id that names no wall is empty.
    REQUIRE_FALSE(document.FindHostedWallGeometry(Id(0x7F)).has_value());
    REQUIRE_FALSE(document.FindHostedWallGeometry(kLevel).has_value());
}

// ---------------------------------------------------------------------------------------
// B. One Door creates a real through-opening.
// ---------------------------------------------------------------------------------------
TEST_CASE("B: one Door creates a real through-opening", "[p1_vs2_t005][hosted]") {
    Document document = MakeBareDocument();
    RequireOk(document.AddDoor(StandardDoor()));

    const HostedWallGeometrySpec spec = SpecOf(document);
    REQUIRE(spec.opening_cutters.size() == 1);

    // The cutter: u0 = 2.0 - 1.0 / 2 = 1.5, from the wall base, 1.0 wide, 2.0 high, spanning
    // the complete thickness from the +V face back along -V.
    const LinearExtrusionSpec& cutter = spec.opening_cutters.front();
    REQUIRE(cutter.profile.origin.x == 1.5);
    REQUIRE(cutter.profile.origin.y == kThickness / 2.0);
    REQUIRE(cutter.profile.origin.z == 0.0);
    REQUIRE(cutter.profile.u_axis.x == 1.0);
    REQUIRE(cutter.profile.u_axis.y == 0.0);
    REQUIRE(cutter.profile.u_axis.z == 0.0);
    REQUIRE(cutter.profile.v_axis.x == 0.0);
    REQUIRE(cutter.profile.v_axis.y == 0.0);
    REQUIRE(cutter.profile.v_axis.z == 1.0);
    REQUIRE(cutter.profile.size_u == 1.0);
    REQUIRE(cutter.profile.size_v == 2.0);
    REQUIRE(cutter.direction.x == 0.0);
    REQUIRE(cutter.direction.y == -1.0);
    REQUIRE(cutter.direction.z == 0.0);
    REQUIRE(cutter.distance == kThickness);

    const RenderMeshData mesh = MeshOf(spec);
    REQUIRE(bim::viewport::ValidateMesh(mesh).IsOk());
    REQUIRE(mesh.indices.size() > 36); // more than the plain box: the opening has faces
    RequireWallBounds(mesh);
    RequireVolume(mesh, kWallVolume - kDoorVolume);
    RequireConsistentNormals(mesh);

    // The void is real: nothing is hit through the door, the wall is hit above it and beside it.
    REQUIRE(HitsAlongThickness(mesh, kDoorX, kDoorZ) == kOpen);
    REQUIRE(HitsAlongThickness(mesh, kDoorX, 2.5123) == kSolid);   // above the door
    REQUIRE(HitsAlongThickness(mesh, 1.4123, kDoorZ) == kSolid);   // beside the door
    REQUIRE(HitsAlongThickness(mesh, kSolidX, kSolidZ) == kSolid); // far wall
}

// ---------------------------------------------------------------------------------------
// C. One Window creates a real opening at its configured sill.
// ---------------------------------------------------------------------------------------
TEST_CASE("C: one Window creates a real opening at its sill", "[p1_vs2_t005][hosted]") {
    Document document = MakeBareDocument();
    RequireOk(document.AddWindow(StandardWindow()));

    const HostedWallGeometrySpec spec = SpecOf(document);
    REQUIRE(spec.opening_cutters.size() == 1);
    const LinearExtrusionSpec& cutter = spec.opening_cutters.front();
    REQUIRE(cutter.profile.origin.x == 5.25); // 6.0 - 1.5 / 2
    REQUIRE(cutter.profile.origin.z == 1.0);  // wall base + sill_height
    REQUIRE(cutter.profile.size_u == 1.5);
    REQUIRE(cutter.profile.size_v == 1.0);
    REQUIRE(cutter.distance == kThickness);

    const RenderMeshData mesh = MeshOf(spec);
    REQUIRE(bim::viewport::ValidateMesh(mesh).IsOk());
    RequireWallBounds(mesh);
    RequireVolume(mesh, kWallVolume - kWindowVolume);
    RequireConsistentNormals(mesh);

    REQUIRE(HitsAlongThickness(mesh, kWindowX, kWindowZ) == kOpen);
    REQUIRE(HitsAlongThickness(mesh, kWindowX, 0.5123) == kSolid); // below the sill
    REQUIRE(HitsAlongThickness(mesh, kWindowX, 2.5123) == kSolid); // above the window
    REQUIRE(HitsAlongThickness(mesh, 5.0123, kWindowZ) == kSolid); // beside the window
    REQUIRE(HitsAlongThickness(mesh, kSolidX, kSolidZ) == kSolid);
}

// ---------------------------------------------------------------------------------------
// D. A Door and a Window coexist when valid and separated.
// ---------------------------------------------------------------------------------------
TEST_CASE("D: a Door and a Window coexist", "[p1_vs2_t005][hosted]") {
    const Document document = MakeDocumentWithPair();

    const HostedWallGeometrySpec spec = SpecOf(document);
    REQUIRE(spec.opening_cutters.size() == 2);

    const RenderMeshData mesh = MeshOf(spec);
    REQUIRE(bim::viewport::ValidateMesh(mesh).IsOk());
    RequireWallBounds(mesh);
    RequireVolume(mesh, kWallVolume - kDoorVolume - kWindowVolume);
    RequireConsistentNormals(mesh);

    REQUIRE(HitsAlongThickness(mesh, kDoorX, kDoorZ) == kOpen);
    REQUIRE(HitsAlongThickness(mesh, kWindowX, kWindowZ) == kOpen);
    REQUIRE(HitsAlongThickness(mesh, kDoorX, 2.5123) == kSolid);
    REQUIRE(HitsAlongThickness(mesh, kWindowX, 0.5123) == kSolid);
    REQUIRE(HitsAlongThickness(mesh, kSolidX, kSolidZ) == kSolid);
}

// ---------------------------------------------------------------------------------------
// E. The result is deterministic by hosted ElementId, not by authoring order.
// ---------------------------------------------------------------------------------------
TEST_CASE("E: the cutter order and the geometry follow the hosted ElementId",
          "[p1_vs2_t005][hosted][determinism]") {
    // Window id 0x20 sorts before Door id 0x30, whichever is authored first.
    const Window window = MakeWindow(0x20, 6.0, 1.5, 1.0, 1.0);
    const Door door = MakeDoor(0x30, 2.0, 1.0, 2.0);

    Document door_first = MakeBareDocument();
    RequireOk(door_first.AddDoor(door));
    RequireOk(door_first.AddWindow(window));

    Document window_first = MakeBareDocument();
    RequireOk(window_first.AddWindow(window));
    RequireOk(window_first.AddDoor(door));

    const HostedWallGeometrySpec a = SpecOf(door_first);
    const HostedWallGeometrySpec b = SpecOf(window_first);
    REQUIRE(a.opening_cutters.size() == 2);
    REQUIRE(HostedSpecEqual(a, b));

    // ElementId ascending: the Window (0x20) cutter first, then the Door (0x30) cutter.
    REQUIRE(a.opening_cutters[0].profile.origin.z == 1.0); // the window sill
    REQUIRE(a.opening_cutters[0].profile.origin.x == 5.25);
    REQUIRE(a.opening_cutters[1].profile.origin.z == 0.0); // the door, from the wall base
    REQUIRE(a.opening_cutters[1].profile.origin.x == 1.5);

    // The same final BIM state gives the same final geometry, bit for bit.
    const RenderMeshData mesh_a = MeshOf(a);
    const RenderMeshData mesh_b = MeshOf(b);
    REQUIRE(SameMeshBits(mesh_a, mesh_b));
    RequireVolume(mesh_a, kWallVolume - kDoorVolume - kWindowVolume);

    // The opposite id relation gives the opposite cutter order: here the Door sorts first.
    Document door_low = MakeBareDocument();
    RequireOk(door_low.AddWindow(MakeWindow(0x41, 6.0, 1.5, 1.0, 1.0)));
    RequireOk(door_low.AddDoor(MakeDoor(0x40, 2.0, 1.0, 2.0)));
    const HostedWallGeometrySpec c = SpecOf(door_low);
    REQUIRE(c.opening_cutters.size() == 2);
    REQUIRE(c.opening_cutters[0].profile.origin.x == 1.5); // the Door (0x40) first
    REQUIRE(c.opening_cutters[1].profile.origin.x == 5.25);
    RequireVolume(MeshOf(c), kWallVolume - kDoorVolume - kWindowVolume);
}

// ---------------------------------------------------------------------------------------
// F. A Door update changes the final wall geometry.
// ---------------------------------------------------------------------------------------
TEST_CASE("F: ChangeDoor updates the final wall geometry", "[p1_vs2_t005][hosted]") {
    Document document = MakeBareDocument();
    RequireOk(document.AddDoor(StandardDoor()));
    const HostedWallGeometrySpec before_spec = SpecOf(document);
    const RenderMeshData before = MeshOf(document);
    REQUIRE(HitsAlongThickness(before, 1.7123, kDoorZ) == kOpen);

    // Move, widen and raise the door: u [2.4, 3.6], height 2.2.
    RequireOk(document.UpdateDoor(MakeDoor(kDoorId, 3.0, 1.2, 2.2)));
    const HostedWallGeometrySpec after_spec = SpecOf(document);
    REQUIRE_FALSE(HostedSpecEqual(before_spec, after_spec));
    REQUIRE(after_spec.opening_cutters.size() == 1);
    REQUIRE(after_spec.opening_cutters.front().profile.origin.x ==
            Catch::Approx(2.4).margin(1.0e-12)); // 3.0 - 1.2 / 2
    REQUIRE(after_spec.opening_cutters.front().profile.size_u == 1.2);
    REQUIRE(after_spec.opening_cutters.front().profile.size_v == 2.2);

    const RenderMeshData after = MeshOf(document);
    REQUIRE(bim::viewport::ValidateMesh(after).IsOk());
    RequireVolume(after, kWallVolume - 1.2 * kThickness * 2.2);
    REQUIRE_FALSE(SameMeshBits(before, after));
    REQUIRE(HitsAlongThickness(after, 1.7123, kDoorZ) == kSolid); // the old opening is wall again
    REQUIRE(HitsAlongThickness(after, 3.0123, 2.1123) == kOpen);  // the new, taller opening
    REQUIRE(HitsAlongThickness(after, 3.0123, 2.3123) == kSolid); // above the new door

    // The mesh built earlier is a value: the edit did not alter it.
    RequireVolume(before, kWallVolume - kDoorVolume);
}

// ---------------------------------------------------------------------------------------
// G. A Window update changes the final wall geometry.
// ---------------------------------------------------------------------------------------
TEST_CASE("G: ChangeWindow updates the final wall geometry", "[p1_vs2_t005][hosted]") {
    Document document = MakeBareDocument();
    RequireOk(document.AddWindow(StandardWindow()));
    const HostedWallGeometrySpec before_spec = SpecOf(document);
    const RenderMeshData before = MeshOf(document);
    REQUIRE(HitsAlongThickness(before, kWindowX, 0.5123) == kSolid);

    // Lower the sill to 0.4 and make the window 1.2 high and 2.0 wide: u [5.0, 7.0].
    RequireOk(document.UpdateWindow(MakeWindow(kWindowId, 6.0, 2.0, 0.4, 1.2)));
    const HostedWallGeometrySpec after_spec = SpecOf(document);
    REQUIRE_FALSE(HostedSpecEqual(before_spec, after_spec));
    REQUIRE(after_spec.opening_cutters.size() == 1);
    REQUIRE(after_spec.opening_cutters.front().profile.origin.x == 5.0);
    REQUIRE(after_spec.opening_cutters.front().profile.origin.z == 0.4);
    REQUIRE(after_spec.opening_cutters.front().profile.size_u == 2.0);
    REQUIRE(after_spec.opening_cutters.front().profile.size_v == 1.2);

    const RenderMeshData after = MeshOf(document);
    REQUIRE(bim::viewport::ValidateMesh(after).IsOk());
    RequireVolume(after, kWallVolume - 2.0 * kThickness * 1.2);
    REQUIRE_FALSE(SameMeshBits(before, after));
    REQUIRE(HitsAlongThickness(after, kWindowX, 0.5123) == kOpen);  // the lowered sill
    REQUIRE(HitsAlongThickness(after, 5.1123, 1.0123) == kOpen);    // the widened window
    REQUIRE(HitsAlongThickness(after, kWindowX, 0.2123) == kSolid); // below the new sill
    REQUIRE(HitsAlongThickness(after, kWindowX, 1.8123) == kSolid); // above the new window
}

// ---------------------------------------------------------------------------------------
// H. Deleting a hosted element removes its void and rebuilds the wall.
// ---------------------------------------------------------------------------------------
TEST_CASE("H: deleting a hosted element removes its void", "[p1_vs2_t005][hosted]") {
    Document document = MakeDocumentWithPair();
    REQUIRE(SpecOf(document).opening_cutters.size() == 2);

    RequireOk(document.DeleteElement(Id(kDoorId)));
    const HostedWallGeometrySpec window_only = SpecOf(document);
    REQUIRE(window_only.opening_cutters.size() == 1);
    const RenderMeshData after_door = MeshOf(window_only);
    RequireVolume(after_door, kWallVolume - kWindowVolume);
    REQUIRE(HitsAlongThickness(after_door, kDoorX, kDoorZ) == kSolid);    // the door void is gone
    REQUIRE(HitsAlongThickness(after_door, kWindowX, kWindowZ) == kOpen); // the window remains

    RequireOk(document.DeleteElement(Id(kWindowId)));
    const HostedWallGeometrySpec bare = SpecOf(document);
    REQUIRE(bare.opening_cutters.empty());

    // The wall is the accepted VS1 wall again.
    const std::optional<LinearExtrusionSpec> base = document.FindWallGeometry(kWall);
    REQUIRE(base.has_value());
    const WallMeshResult vs1 = BuildWallMesh(*base, kTolerance);
    REQUIRE(vs1.ok());
    REQUIRE(SameMeshBits(MeshOf(bare), vs1.mesh));
    RequireVolume(MeshOf(bare), kWallVolume);
}

// ---------------------------------------------------------------------------------------
// I. A rejected hosted mutation changes neither BIM state nor the wall geometry.
// ---------------------------------------------------------------------------------------
TEST_CASE("I: a rejected hosted mutation leaves the geometry unchanged", "[p1_vs2_t005][hosted]") {
    Document document = MakeDocumentWithPair();
    const HostedWallGeometrySpec before_spec = SpecOf(document);
    const RenderMeshData before = MeshOf(before_spec);
    const std::vector<Door> doors_before = document.ListDoors();
    const std::vector<Window> windows_before = document.ListWindows();

    // Crosses the wall start: out of bounds.
    RequireCode(document.AddDoor(MakeDoor(0x50, 0.2, 1.0, 2.0)),
                DocumentResultCode::HostedOpeningOutOfBounds);
    // Taller than the wall: out of bounds.
    RequireCode(document.AddWindow(MakeWindow(0x51, 8.5, 1.0, 2.5, 1.0)),
                DocumentResultCode::HostedOpeningOutOfBounds);
    // Overlaps the standard Door in U: conflict.
    RequireCode(document.AddDoor(MakeDoor(0x52, 2.3, 1.0, 2.0)),
                DocumentResultCode::HostedOpeningConflict);
    // An update that would overlap the Door: conflict, and the Window keeps its values.
    RequireCode(document.UpdateWindow(MakeWindow(kWindowId, 2.6, 1.5, 1.0, 1.0)),
                DocumentResultCode::HostedOpeningConflict);
    // An update that would leave the wall: out of bounds, and the Door keeps its values.
    RequireCode(document.UpdateDoor(MakeDoor(kDoorId, 9.9, 1.0, 2.0)),
                DocumentResultCode::HostedOpeningOutOfBounds);

    REQUIRE_FALSE(document.FindDoor(Id(0x50)).has_value());
    REQUIRE_FALSE(document.FindWindow(Id(0x51)).has_value());
    REQUIRE_FALSE(document.FindDoor(Id(0x52)).has_value());
    REQUIRE(document.ListDoors() == doors_before);
    REQUIRE(document.ListWindows() == windows_before);

    const HostedWallGeometrySpec after_spec = SpecOf(document);
    REQUIRE(HostedSpecEqual(before_spec, after_spec));
    REQUIRE(SameMeshBits(before, MeshOf(after_spec)));
    RequireVolume(MeshOf(document), kWallVolume - kDoorVolume - kWindowVolume);
}

// ---------------------------------------------------------------------------------------
// J. Save / Open schema v3 reconstructs equivalent hosted geometry from durable BIM state.
// ---------------------------------------------------------------------------------------
TEST_CASE("J: Save and Open reconstruct the hosted geometry from durable BIM state",
          "[p1_vs2_t005][hosted][persistence]") {
    Document original = MakeDocumentWithPair();
    const HostedWallGeometrySpec original_spec = SpecOf(original);
    const RenderMeshData original_mesh = MeshOf(original_spec);

    const TempDatabasePath file;
    const bim::document::DocumentLifecycleResult saved = original.Save(file.path());
    REQUIRE(saved.ok());

    // The schema is unchanged: user_version stays 3, and the durable file holds BIM state only.
    REQUIRE(DurableUserVersion(file.path()) == 3U);

    Document reopened;
    const bim::document::DocumentLifecycleResult opened = Document::Open(file.path(), reopened);
    REQUIRE(opened.ok());

    // The durable BIM values are identical, and so is every derived neutral value.
    REQUIRE(reopened.ListDoors() == original.ListDoors());
    REQUIRE(reopened.ListWindows() == original.ListWindows());
    const HostedWallGeometrySpec reopened_spec = SpecOf(reopened);
    REQUIRE(HostedSpecEqual(original_spec, reopened_spec));

    const RenderMeshData reopened_mesh = MeshOf(reopened_spec);
    REQUIRE(SameMeshBits(original_mesh, reopened_mesh));
    REQUIRE(bim::viewport::ValidateMesh(reopened_mesh).IsOk());
    RequireVolume(reopened_mesh, kWallVolume - kDoorVolume - kWindowVolume);

    // The reopened document is live: a later hosted edit changes its geometry again.
    RequireOk(reopened.DeleteElement(Id(kWindowId)));
    RequireVolume(MeshOf(reopened), kWallVolume - kDoorVolume);

    // Saving the reopened state again keeps the schema.
    const TempDatabasePath second;
    REQUIRE(reopened.Save(second.path()).ok());
    REQUIRE(DurableUserVersion(second.path()) == 3U);
}

// ---------------------------------------------------------------------------------------
// K. Repeated builds of identical committed state are equivalent.
// ---------------------------------------------------------------------------------------
TEST_CASE("K: repeated builds of identical committed state are equivalent",
          "[p1_vs2_t005][hosted][determinism]") {
    const Document document = MakeDocumentWithPair();
    const HostedWallGeometrySpec first_spec = SpecOf(document);
    const RenderMeshData first = MeshOf(first_spec);

    for (int round = 0; round < 3; ++round) {
        const HostedWallGeometrySpec spec = SpecOf(document);
        REQUIRE(HostedSpecEqual(first_spec, spec));
        REQUIRE(SameMeshBits(first, MeshOf(spec)));
    }

    // An independently authored document with the same final state is equivalent too.
    const Document twin = MakeDocumentWithPair();
    REQUIRE(HostedSpecEqual(first_spec, SpecOf(twin)));
    REQUIRE(SameMeshBits(first, MeshOf(twin)));

    // The read is a pure read of committed state: the specification is not altered by it.
    const std::optional<LinearExtrusionSpec> base = document.FindWallGeometry(kWall);
    REQUIRE(base.has_value());
    REQUIRE(SpecEqual(first_spec.wall, *base));
}

// ---------------------------------------------------------------------------------------
// L. The final hosted mesh passes the viewport mesh validation.
// ---------------------------------------------------------------------------------------
TEST_CASE("L: the final hosted mesh is a valid viewport mesh", "[p1_vs2_t005][hosted][viewport]") {
    const Document document = MakeDocumentWithPair();
    const RenderMeshData mesh = MeshOf(document);

    REQUIRE(bim::viewport::ValidateMesh(mesh).IsOk());
    REQUIRE(mesh.topology == bim::viewport::MeshTopology::TriangleList);
    REQUIRE_FALSE(mesh.positions.empty());
    REQUIRE(mesh.indices.size() % 3 == 0);
    REQUIRE(mesh.normals.size() == mesh.positions.size());
    for (const std::uint32_t index : mesh.indices) {
        REQUIRE(static_cast<std::size_t>(index) < mesh.positions.size());
    }
    RequireConsistentNormals(mesh);

    // Every produced zero is a positive zero.
    for (const auto& p : mesh.positions) {
        for (const float value : {p.x, p.y, p.z}) {
            if (value == 0.0f) {
                REQUIRE_FALSE(std::signbit(value));
            }
        }
    }
}

// ---------------------------------------------------------------------------------------
// M. The final mesh succeeds through the headless Renderer.
// ---------------------------------------------------------------------------------------
TEST_CASE("M: the final hosted mesh goes through the headless renderer",
          "[p1_vs2_t005][hosted][viewport]") {
    const Document document = MakeDocumentWithPair();
    const RenderMeshData mesh = MeshOf(document);

    Renderer renderer;
    REQUIRE(renderer.Initialize(HeadlessInfo()).IsOk());
    const auto created = renderer.CreateMesh(mesh);
    REQUIRE(created.IsOk());
    REQUIRE(created.Value().IsValid());
    REQUIRE(renderer.DestroyMesh(created.Value()).IsOk());
    // A released handle is not a live resource any more (existing renderer contract).
    const auto again = renderer.DestroyMesh(created.Value());
    REQUIRE_FALSE(again.IsOk());
    REQUIRE(again.Code() == ViewportErrorCode::ResourceNotFound);
    REQUIRE(renderer.Shutdown().IsOk());
}

// ---------------------------------------------------------------------------------------
// N. A failing geometry operation reports no partial solid and no partial mesh.
// ---------------------------------------------------------------------------------------
TEST_CASE("N: a failing cut reports no partial mesh", "[p1_vs2_t005][hosted][failure]") {
    const Document document = MakeDocumentWithPair();
    const HostedWallGeometrySpec good = SpecOf(document);
    REQUIRE(good.opening_cutters.size() == 2);

    // The first cutter is valid; the second lies far outside the wall, so its Cut has no
    // volumetric overlap. The whole build fails, and nothing of the first cut is reported.
    HostedWallGeometrySpec bad = good;
    bad.opening_cutters[1].profile.origin.x += 100.0;
    const WallMeshResult failed = BuildHostedWallMesh(bad, kTolerance);
    REQUIRE_FALSE(failed.ok());
    REQUIRE(failed.code == WallMeshErrorCode::GeometryFailed);
    REQUIRE(failed.mesh.positions.empty());
    REQUIRE(failed.mesh.normals.empty());
    REQUIRE(failed.mesh.indices.empty());

    // A degenerate cutter fails the same way.
    HostedWallGeometrySpec degenerate = good;
    degenerate.opening_cutters[0].profile.size_u = 0.0;
    const WallMeshResult degenerate_result = BuildHostedWallMesh(degenerate, kTolerance);
    REQUIRE_FALSE(degenerate_result.ok());
    REQUIRE(degenerate_result.code == WallMeshErrorCode::GeometryFailed);
    REQUIRE(degenerate_result.mesh.positions.empty());

    // An unusable tolerance fails, and the good specification still builds afterwards.
    const WallMeshResult bad_tolerance = BuildHostedWallMesh(good, GeometryTolerance{0.0, 1.0e-8});
    REQUIRE_FALSE(bad_tolerance.ok());
    REQUIRE(bad_tolerance.mesh.positions.empty());
    RequireVolume(MeshOf(good), kWallVolume - kDoorVolume - kWindowVolume);
}
