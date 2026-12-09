# Implementation Authorization - P1-VS2-T005

## Hosted Opening Geometry & Viewport Bridge

Authorization ID:
BIM-AUTH-P1-VS2-T005

Status:
ISSUED BY ARCHITECTURE AUTHORITY

Effective condition:
This authorization becomes executable only after the A7 materialization gate
returns PASS and Architecture Authority explicitly closes A7.

Product Authority:
Abdallah Gami

Architecture Authority:
ChatGPT

Authorized Implementation Engineer:
Claude

Independent Reviewer:
Kimi - NOT AUTHORIZED during implementation

ACR:
NONE

## 1. Frozen baseline

Commit:
e15cb03fe74f7ee5298acd0302612f6ea49aa655

Tree:
923d9dc52da9fa8848f30c14be9f989a40fd74e7

Branch:
task/P1-VS2-T005-hosted-opening-geometry-viewport-bridge

Worktree:
D:\Projects\BIM-Platform-WT-P1-VS2-T005

## 2. Governing document pins

00-TASK-RECORD.md

SHA256:
58DBD79D5096B13AC5DB7249C1D48A052F0B4812BE2EBC12AAD54172047B15B4

01-ARCHITECTURE-GATE.md

SHA256:
FB26C354D2DD6BC0FACC1D52124E572E556586A286013BFC82AAA782542CBDF8

02-IMPLEMENTATION-BRIEF.md

SHA256:
3FB27924EB12EF050255D34B1F40D271B7621A3748E5A9EF20CBC25C2EDD9368

Any mismatch requires STOP.

## 3. Authorized implementation footprint

MODIFY ONLY:

1. src/geometry/api/include/bim/geometry_api/geometry.hpp
2. src/geometry/occt/src/geometry_occt_adapter.cpp
3. src/document/include/bim/document/document.hpp
4. src/document/src/document.cpp
5. src/presentation/CMakeLists.txt
6. src/presentation/include/bim/presentation/wall_mesh.hpp
7. tests/integration/CMakeLists.txt

CREATE ONLY:

8. src/presentation/src/hosted_wall_mesh.cpp
9. tests/integration/integration_p1_vs2_t005_hosted_geometry_viewport.cpp

DELETE:
NONE

The four governance files under docs/tasks/P1-VS2-T005 are governance
materialization and are outside the nine-path implementation footprint.

## 4. Authorized objective

Implement the frozen P1-VS2-T005 hosted-opening geometry slice:

StraightWall + hosted Door / Window
-> deterministic neutral opening cutters
-> real Boolean subtraction
-> final neutral tessellation
-> RenderMeshData
-> existing viewport contract.

Door and Window geometric effect in this task is opening-only.

## 5. Mandatory architecture boundaries

Claude must preserve:

- Document as hosted runtime / derived-spec owner;
- geometry_api as neutral public geometry contract;
- geometry_occt as sole OpenCASCADE owner;
- presentation as geometry_api + viewport bridge;
- viewport as BIM-neutral/kernel-neutral;
- persistence schema v3;
- existing commands/query/model contracts.

Forbidden:

- document -> geometry_occt;
- presentation -> geometry_occt;
- desktop -> geometry_occt;
- viewport -> geometry_api;
- viewport -> presentation;
- persistence -> geometry;
- OCCT types in project public APIs;
- architecture checker relaxation.

## 6. Determinism

Hosted Door and Window cutters must be derived in hosted ElementId ascending
order.

No creation order, NodeId, persistence row order or OCCT topology order may
control cutter ordering.

## 7. Boolean law

Required conceptual sequence:

base = MakeLinearExtrusion(wall)

for cutter in frozen order:
    tool = MakeLinearExtrusion(cutter)
    base = Cut(base, tool)

finalMesh = Tessellate(base)

Every project-owned result must be checked.

No intermediate or partial successful result may escape.

## 8. Validation law

Do not modify the accepted domain rules.

No domain epsilon, clipping, automatic shifting, resizing or merging.

Any kernel-only Boolean robustness detail must remain kernel-private and must
not alter BIM semantics or persisted state.

## 9. Persistence law

SQLite user_version remains 3.

Do not persist:

- solids;
- meshes;
- triangulation;
- topology ids;
- runtime NodeId;
- viewport resources.

Save/Open must reconstruct hosted geometry from durable BIM state.

## 10. Required evidence

Implementation delivery must contain:

- exact changed-path inventory;
- exact diff/stat;
- SHA256 of every implementation path;
- Windows configure/build result;
- complete native CTest result;
- architecture suite result;
- new hosted geometry test result;
- P1-VS2-T002 hosted recompute regression;
- P1-VS2-T004 persistence v3 regression;
- P1-T005 geometry viewport regression;
- P1-T006 VS1 E2E regression;
- proof of no forbidden dependency/path expansion.

## 11. STOP conditions

Claude must STOP without workaround if implementation requires:

- any tenth implementation path;
- new dependency;
- vcpkg mutation;
- model contract change;
- command/query contract change;
- persistence schema v4;
- viewport API redesign;
- architecture checker weakening;
- direct OCCT dependency outside geometry_occt;
- generic hosting framework;
- topology identity persistence.

Return evidence to Architecture Authority.

## 12. Git authority

Implementation source mutation is authorized only after A7 is closed PASS.

Commit:
NOT AUTHORIZED.

Push:
NOT AUTHORIZED.

Merge:
NOT AUTHORIZED.

Rebase:
NOT AUTHORIZED.

Reset/restore:
NOT AUTHORIZED.

Branch/worktree deletion:
NOT AUTHORIZED.

Kimi independent review:
NOT AUTHORIZED until Architecture Authority opens the review checkpoint.

## 13. Completion boundary

Claude shall stop after implementation and validation evidence are produced.

Architecture Authority alone classifies the result and determines the next
checkpoint.

## 14. ACR

ACR = NONE