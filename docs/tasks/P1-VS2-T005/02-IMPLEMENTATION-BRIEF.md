# Implementation Brief - P1-VS2-T005

## Hosted Opening Geometry & Viewport Bridge

Status:
FROZEN - IMPLEMENTATION NOT YET AUTHORIZED

Baseline commit:
e15cb03fe74f7ee5298acd0302612f6ea49aa655

Baseline tree:
923d9dc52da9fa8848f30c14be9f989a40fd74e7

ACR:
NONE

## 1. Objective

Implement real wall opening geometry for the already-supported hosted Door
and Window elements.

Required result:

- real wall voids;
- deterministic Boolean construction;
- neutral tessellation;
- valid RenderMeshData;
- no fake opening overlay;
- no derived-geometry persistence;
- no OCCT leakage.

## 2. Exact frozen implementation footprint

MODIFY:

1. src/geometry/api/include/bim/geometry_api/geometry.hpp
2. src/geometry/occt/src/geometry_occt_adapter.cpp
3. src/document/include/bim/document/document.hpp
4. src/document/src/document.cpp
5. src/presentation/CMakeLists.txt
6. src/presentation/include/bim/presentation/wall_mesh.hpp
7. tests/integration/CMakeLists.txt

NEW:

8. src/presentation/src/hosted_wall_mesh.cpp
9. tests/integration/integration_p1_vs2_t005_hosted_geometry_viewport.cpp

DELETE:

NONE

Governance files under docs/tasks/P1-VS2-T005 are separate from this
nine-path implementation footprint.

## 3. Forbidden implementation paths

Do not modify:

- src/model/**;
- src/commands/**;
- src/query/**;
- src/persistence/**;
- src/viewport/**;
- src/desktop/**;
- tools/architecture_checker.cmake;
- architecture negative fixtures;
- .clang-tidy;
- .clang-format;
- vcpkg.json;
- dependency baseline/manifests.

If one becomes necessary, STOP and return evidence.

## 4. Geometry API

May add:

- HostedWallGeometrySpec;
- project-neutral triangle mesh values;
- project-owned tessellation result;
- Tessellate(SolidHandle, GeometryTolerance).

All public declarations must remain value-only and OCCT-free.

## 5. OCCT implementation

Use existing opaque SolidHandle.

Algorithm:

wall = MakeLinearExtrusion(base wall)

for each cutter in deterministic supplied order:
    tool = MakeLinearExtrusion(cutter)
    wall = Cut(wall, tool)

mesh = Tessellate(final wall)

Every result must be checked.

Stop on first error.

No partial solid is successful.

## 6. Tessellation

The final OCCT solid is converted to project-neutral triangle arrays.

Requirements:

- triangle-list compatible;
- finite positions;
- finite normals when present;
- valid indices;
- deterministic output for the same final geometry/tolerance;
- no topology identity leakage;
- no GPU handle;
- no BIM ElementId in vertex data.

OCCT triangulation objects remain adapter-private.

## 7. Document

Document derives the complete hosted-wall neutral specification.

For each wall:

1. derive the existing base extrusion;
2. collect hosted Doors and Windows;
3. convert them to rectangular cutters;
4. sort by hosted ElementId ascending;
5. publish/store only the neutral value.

FindWallGeometry remains compatible with existing VS1 behavior.

A hosted-aware read may be added.

Door and Window still do not own independent geometry caches.

## 8. Presentation

Keep the existing BuildWallMesh for the VS1 analytic rectangular wall path.

Add the hosted-wall implementation in:

src/presentation/src/hosted_wall_mesh.cpp

It must:

- accept neutral geometry_api input only;
- invoke project-owned geometry operations;
- convert neutral tessellation to RenderMeshData;
- call bim::viewport::ValidateMesh;
- return no partial mesh on failure.

The source must not contain OCCT implementation vocabulary.

bim_presentation continues to declare only:

- bim::geometry_api;
- bim::viewport.

No direct bim::geometry_occt link is authorized for bim_presentation.

## 9. Dedicated integration test

Create:

tests/integration/integration_p1_vs2_t005_hosted_geometry_viewport.cpp

The integration executable may compose:

- bim::document;
- bim::geometry_api;
- bim::geometry_occt;
- bim::presentation;
- bim::viewport;
- bim::viewport_bgfx;
- Catch2::Catch2WithMain.

This is test composition only.

## 10. Required behavioral proofs

At minimum prove:

A. wall without openings preserves accepted VS1 behavior;

B. one Door creates a real through-opening;

C. one Window creates a real opening at its sill;

D. Door + Window coexist when valid;

E. final geometry is deterministic by hosted ElementId order;

F. Door update changes the wall opening;

G. Window update changes the wall opening;

H. delete restores/rebuilds wall geometry;

I. rejected hosted mutation leaves subsequent geometry unchanged;

J. Save/Open schema v3 reconstructs equivalent hosted geometry;

K. repeated identical build is equivalent;

L. final mesh passes bim::viewport::ValidateMesh;

M. final mesh succeeds through headless Renderer::CreateMesh and
Renderer::DestroyMesh.

## 11. Regression obligations

Run at least:

- full Windows native CTest;
- full architecture suite;
- existing P1-T005 geometry viewport bridge;
- existing P1-T006 VS1 E2E;
- P1-VS2-T002 hosted recompute;
- P1-VS2-T004 persistence v3 tests;
- new P1-VS2-T005 hosted geometry test.

Actual discovered test counts are evidence; they are not hard-coded here.

## 12. STOP conditions

STOP if implementation requires:

- new third-party dependency;
- vcpkg mutation;
- architecture checker relaxation;
- model schema change;
- persistence schema v4;
- viewport API redesign;
- document -> geometry_occt;
- presentation -> geometry_occt;
- desktop workflow -> geometry_occt;
- generic hosting framework;
- topology identity persistence;
- any path outside the frozen footprint.

## 13. Commit / push

No implementation commit or push is authorized by this brief.

No source mutation may begin until:

03-IMPLEMENTATION-AUTHORIZATION.md

is separately issued.

## 14. ACR

ACR = NONE