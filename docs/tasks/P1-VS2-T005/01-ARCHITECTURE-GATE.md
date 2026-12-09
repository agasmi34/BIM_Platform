# Architecture Gate - P1-VS2-T005

## Hosted Opening Geometry & Viewport Bridge

Status:
APPROVED / FROZEN

Architecture Authority:
ChatGPT

Product Authority:
Abdallah Gami

Implementation Authority:
NOT YET ISSUED

Independent Review Authority:
NOT YET ISSUED

ACR:
NONE

## 1. Required production flow

StraightWall + hosted Door / Window
-> project-neutral hosted-wall specification
-> bim::geometry_api
-> OCCT implementation
-> project-neutral tessellation
-> bim::presentation
-> RenderMeshData
-> viewport / renderer.

## 2. Frozen ownership boundaries

Document owns:

- committed BIM runtime;
- hosted runtime coordination;
- dependency recompute;
- deterministic hosted-wall specification;
- staged whole-mutation atomicity.

bim::geometry_api is the vendor-neutral geometry boundary.

bim::geometry_occt remains the sole owner of OpenCASCADE implementation
types.

bim::presentation remains a neutral bridge between geometry_api and
viewport.

viewport remains BIM-neutral and kernel-neutral.

## 3. Forbidden dependency widening

Not authorized:

document -> geometry_occt

presentation -> geometry_occt

viewport -> presentation

viewport -> geometry_api

viewport -> document

persistence -> geometry

commands -> geometry_occt

query -> geometry_occt

desktop workflow -> geometry_occt

No architecture-checker weakening is authorized.

## 4. Existing geometry capability

The existing geometry API exposes an opaque SolidHandle.

The OCCT adapter already implements:

- MakeLinearExtrusion;
- Cut;
- Fuse;
- Inspect.

T005 uses the existing Cut capability.

No new third-party dependency is authorized.

## 5. Neutral hosted-wall contract

The geometry API may add a project-owned value equivalent to:

struct HostedWallGeometrySpec {
    LinearExtrusionSpec wall;
    std::vector<LinearExtrusionSpec> opening_cutters;
};

The exact public declaration must remain OCCT-free.

Each hosted Door / Window produces exactly one rectangular cutter.

## 6. Cutter semantics

Document produces cutters in hosted ElementId ascending order.

Door:
- horizontal start = center_u - width / 2;
- horizontal extent = width;
- vertical start = wall base;
- vertical extent = height.

Window:
- horizontal start = center_u - width / 2;
- horizontal extent = width;
- vertical start = wall base + sill_height;
- vertical extent = height.

The cutter spans the complete wall thickness.

Any Boolean robustness overrun is kernel-private only and must never become
a domain tolerance or persisted value.

## 7. Boolean execution

Required conceptual algorithm:

1. MakeLinearExtrusion(base wall).
2. For each cutter in supplied order:
   a. MakeLinearExtrusion(cutter).
   b. Cut(current wall, cutter).
3. Stop on the first failure.
4. Tessellate only the final solid.
5. Publish no intermediate solid.

## 8. Neutral tessellation

The public geometry API may expose project-owned triangle values equivalent
to:

struct TessellationMesh {
    std::vector<Point3> positions;
    std::vector<Vector3> normals;
    std::vector<std::uint32_t> indices;
};

and a project-owned TessellationResult.

An operation equivalent to:

Tessellate(const SolidHandle&, const GeometryTolerance&) noexcept

may be added.

No public tessellation value may expose:

- TopoDS_*;
- OCCT handles;
- face indices;
- edge indices;
- OCCT node identity;
- GPU handles;
- BIM runtime identity.

## 9. Presentation

The existing VS1 BuildWallMesh(LinearExtrusionSpec, tolerance) remains
compatible and unchanged in semantics.

A hosted-wall entry point may be added.

For zero cutters, accepted VS1 wall behavior is preserved.

For hosted walls, presentation consumes only neutral geometry_api values and
returns RenderMeshData.

Presentation must not include or link OpenCASCADE.

## 10. Viewport

No modification to src/viewport/** is authorized.

Viewport consumes only the finished RenderMeshData.

## 11. Persistence

SQLite user_version remains 3.

No derived solid or mesh is persisted.

## 12. Failure law

No third-party exception crosses a project public boundary.

No partial cut solid or partial mesh is published as success.

Existing Document atomicity remains authoritative.

## 13. Out of scope

- Door leaf;
- swing;
- frames;
- hardware;
- glass/panels;
- family/type system;
- materials/layers;
- curved or sloped walls;
- arbitrary profiles;
- wall joins;
- curtain walls;
- rehost;
- cascade delete;
- generic hosting framework;
- dimensions;
- rooms;
- schedules;
- IFC/DWG/RVT behavior changes;
- schema v4;
- production Ribbon/Properties/Browser UI;
- AI or natural-language control.

## 14. Architecture disposition

ACR = NONE

The task extends behavior inside already accepted module ownership and
dependency boundaries.