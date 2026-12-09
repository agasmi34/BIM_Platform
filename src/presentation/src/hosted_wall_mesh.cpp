#include "bim/presentation/wall_mesh.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace bim::presentation {
namespace {

using bim::geometry_api::GeometryTolerance;
using bim::geometry_api::HostedWallGeometrySpec;
using bim::geometry_api::SolidHandle;
using bim::geometry_api::SolidResult;
using bim::geometry_api::TessellationResult;
using bim::viewport::Normal3f;
using bim::viewport::Position3f;
using bim::viewport::RenderMeshData;

[[nodiscard]] WallMeshResult Fail(WallMeshErrorCode code) noexcept {
    // A default-constructed mesh owns no storage: a failed result never carries
    // any part of a partially built mesh.
    WallMeshResult result;
    result.code = code;
    return result;
}

// Checked double -> float32, as the VS1 wall path does it: a value that is not
// finite, lies outside the finite float range, or converts to a non-finite float
// is refused (never clamped); every zero is returned as positive zero.
[[nodiscard]] bool ToFloat(double value, float& out) noexcept {
    constexpr double kFloatMax = static_cast<double>(std::numeric_limits<float>::max());
    if (!std::isfinite(value) || std::fabs(value) > kFloatMax) {
        return false;
    }
    float converted = static_cast<float>(value);
    if (!std::isfinite(converted)) {
        return false;
    }
    if (converted == 0.0f) {
        converted = 0.0f; // canonicalize -0.0f to +0.0f
    }
    out = converted;
    return true;
}

// Builds the final solid of the hosted wall: the base wall, then every cutter
// subtracted in the supplied order. Returns false on the first failing operation.
[[nodiscard]] bool BuildFinalSolid(const HostedWallGeometrySpec& spec,
                                   const GeometryTolerance& tolerance, SolidHandle& out_solid) {
    SolidResult wall = bim::geometry_api::MakeLinearExtrusion(spec.wall, tolerance);
    if (!wall.ok()) {
        return false;
    }
    SolidHandle current = std::move(wall.solid);

    for (const auto& cutter : spec.opening_cutters) {
        const SolidResult tool = bim::geometry_api::MakeLinearExtrusion(cutter, tolerance);
        if (!tool.ok()) {
            return false;
        }
        SolidResult cut = bim::geometry_api::Cut(current, tool.solid, tolerance);
        if (!cut.ok()) {
            return false;
        }
        // Only the successfully cut solid replaces the current wall; the previous
        // solid is dropped, never reported.
        current = std::move(cut.solid);
    }

    out_solid = std::move(current);
    return true;
}

} // namespace

WallMeshResult BuildHostedWallMesh(const HostedWallGeometrySpec& spec,
                                   const GeometryTolerance& tolerance) noexcept {
    try {
        // No openings: the accepted analytic VS1 wall, unchanged.
        if (spec.opening_cutters.empty()) {
            return BuildWallMesh(spec.wall, tolerance);
        }

        SolidHandle solid;
        if (!BuildFinalSolid(spec, tolerance, solid) || solid == nullptr) {
            return Fail(WallMeshErrorCode::GeometryFailed);
        }

        const TessellationResult tessellation = bim::geometry_api::Tessellate(solid, tolerance);
        if (!tessellation.ok()) {
            return Fail(WallMeshErrorCode::GeometryFailed);
        }
        const auto& neutral = tessellation.mesh;

        // The neutral mesh must already be self-consistent before it is converted.
        constexpr std::size_t kMaxAddressable =
            static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
        if (neutral.positions.empty() || neutral.positions.size() > kMaxAddressable ||
            neutral.normals.size() != neutral.positions.size() || neutral.indices.empty() ||
            neutral.indices.size() % 3 != 0) {
            return Fail(WallMeshErrorCode::InvalidRenderMesh);
        }

        RenderMeshData mesh;
        mesh.topology = bim::viewport::MeshTopology::TriangleList;
        mesh.positions.reserve(neutral.positions.size());
        mesh.normals.reserve(neutral.normals.size());
        mesh.indices.reserve(neutral.indices.size());

        for (const auto& point : neutral.positions) {
            Position3f position;
            if (!ToFloat(point.x, position.x) || !ToFloat(point.y, position.y) ||
                !ToFloat(point.z, position.z)) {
                return Fail(WallMeshErrorCode::CoordinateOutOfRange);
            }
            mesh.positions.push_back(position);
        }
        for (const auto& vector : neutral.normals) {
            Normal3f normal;
            if (!ToFloat(vector.x, normal.x) || !ToFloat(vector.y, normal.y) ||
                !ToFloat(vector.z, normal.z)) {
                return Fail(WallMeshErrorCode::CoordinateOutOfRange);
            }
            mesh.normals.push_back(normal);
        }
        for (const std::uint32_t index : neutral.indices) {
            mesh.indices.push_back(index);
        }

        if (!bim::viewport::ValidateMesh(mesh).IsOk()) {
            return Fail(WallMeshErrorCode::InvalidRenderMesh);
        }

        WallMeshResult result;
        result.mesh = std::move(mesh);
        return result;
    } catch (...) {
        // Allocation or standard-library failure: nothing partial escapes.
        return Fail(WallMeshErrorCode::InternalFailure);
    }
}

} // namespace bim::presentation
