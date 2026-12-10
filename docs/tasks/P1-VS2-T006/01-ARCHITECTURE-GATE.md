# P1-VS2-T006 - Architecture Gate

Architecture ID:
BIM-AG-P1-VS2-T006

Task:
Desktop VS2 End-to-End Acceptance

Status:
APPROVED / FROZEN

ACR:
NONE

## 1. Objective

The accepted VS2 production path is:

bim_desktop_spike
-> MainWindow / production desktop composition
-> bim::desktop::Vs1Workflow
-> bim::commands / bim::query
-> bim::document
-> HostedWallGeometrySpec
-> bim::presentation::BuildHostedWallMesh
-> bim::geometry_api
-> bim::geometry_occt implementation
-> RenderMeshData
-> existing viewport / renderer.

This task proves the existing hosted vertical slice through the desktop boundary.

It does not introduce a parallel model, geometry authority, renderer, persistence
format or hosting framework.

## 2. Production executable

The production executable remains:

bim_desktop_spike

No second production desktop executable is permitted.

The existing normal Qt interactive mode and existing P0-T003 evidence modes remain
valid and must not be removed or semantically weakened.

## 3. Desktop workflow ownership

The existing Qt-free target:

bim_desktop_vs1_workflow

continues to own the live bim::document::Document used by normal desktop BIM
authoring.

Its direct production target dependencies remain EXACTLY:

- bim::commands
- bim::query
- bim::document
- bim::presentation

No new direct workflow dependency is permitted.

In particular the workflow target must NOT link:

- bim::geometry_occt
- bim::viewport_bgfx
- Qt
- bgfx
- persistence
- transactions
- dependency_graph
- SQLite
- OpenCASCADE vendor targets.

R26 remains unchanged.

## 4. Mutation authority

All BIM mutation from desktop continues through bim::commands.

Hosted additions:

- CreateDoor
- ChangeDoor
- CreateWindow
- ChangeWindow

Hosted deletion continues through the existing generic:

- DeleteElement

Direct desktop calls to:

- Document::AddDoor
- Document::AddWindow
- Document::UpdateDoor
- Document::UpdateWindow
- Document::DeleteElement

are prohibited.

No architecture checker relaxation is authorized.

## 5. Read authority

Committed hosted reads are through bim::query:

- FindDoor
- FindWindow
- ListDoors
- ListWindows

Committed derived hosted wall geometry may be read from Document through:

- Document::FindHostedWallGeometry

exactly as the existing VS1 workflow already reads committed derived wall geometry
through Document::FindWallGeometry for presentation.

No NodeId, graph state or persistence implementation becomes visible to desktop.

## 6. Render rebuild path

The production workflow RebuildWallMeshes() becomes hosted-aware.

For every committed StraightWall:

query::ListStraightWalls
-> Document::FindHostedWallGeometry
-> presentation::BuildHostedWallMesh
-> RenderMeshData.

No parallel VS1 and VS2 scene-builder architecture is permitted.

BuildHostedWallMesh with zero opening cutters must continue to preserve the legacy
wall path.

Scene publication remains all-or-nothing.

On any rebuild failure:

- no partial scene is returned;
- the caller retains the previously accepted visible scene.

## 7. Presentation boundary

bim::presentation remains a pure bridge between:

- bim::geometry_api
- bim::viewport

The presentation target must not link geometry_occt.

No OpenCASCADE include, type, topology identity or implementation vocabulary may
enter presentation source.

R23 remains unchanged.

## 8. Kernel composition

Hosted Boolean and tessellation implementations are supplied at final executable
composition.

bim_desktop_spike may add a PRIVATE link dependency on:

bim::geometry_occt

for the purpose of satisfying the public bim::geometry_api implementation used by
BuildHostedWallMesh.

This is a composition dependency only.

Desktop workflow source must not include or name geometry_occt or OpenCASCADE.

No OCCT type may cross a public desktop, presentation, document or persistence
boundary.

## 9. Persistence

Schema authority remains:

PRAGMA user_version = 3

No schema v4 is authorized.

Persist only authoritative BIM state already accepted by P1-VS2-T004.

Do not persist:

- SolidHandle
- OCCT topology
- NodeId
- dependency graph state
- derived hosted geometry
- RenderMeshData
- viewport handles.

Save / Open must reconstruct hosted runtime and geometry from durable Door and
Window state.

## 10. Hosted semantics

The frozen hosted semantics from VS2 predecessors remain unchanged:

- Door and Window each have exactly one StraightWall host;
- center_u is physical distance from ordered wall start;
- Door starts at wall base;
- Window starts at wall base plus sill_height;
- cutter thickness spans full wall thickness;
- opening cutters are ordered by hosted ElementId ascending;
- no epsilon-based domain correction;
- no clipping;
- no shifting;
- no resize-to-fit;
- no merge;
- overlapping or touching openings remain rejected.

## 11. Failure behavior

All failures remain fail-closed.

A rejected hosted mutation must produce zero committed model mutation and zero
visible accepted-scene mutation.

A geometry failure must never publish a partial mesh or fake opening representation.

Desktop must not silently fall back from hosted Boolean geometry to an uncut wall
when hosted openings exist.

## 12. Acceptance executable mode

The same production executable gains an acceptance mode:

bim_desktop_spike.exe --vs2-acceptance <json-path>

The mode is a deterministic scripted acceptance driver using production
bim::desktop::Vs1Workflow and the real production composition.

It is not a second BIM implementation.

It writes evidence only to the explicit caller-supplied path.

Exit status:

- 0 only when all required acceptance checks pass;
- non-zero when any required acceptance check fails.

## 13. Minimum acceptance matrix

A. production executable starts the VS2 acceptance mode.
B. StraightWall with no hosted element renders normally.
C. CreateDoor produces a real wall opening.
D. CreateWindow produces a real elevated opening.
E. Door and Window coexist on one wall.
F. ChangeDoor changes the rendered opening.
G. ChangeWindow changes the rendered opening.
H. DeleteElement restores affected wall geometry.
I. invalid hosted mutation is rejected with no visible state change.
J. Save then Open reconstructs hosted state and hosted geometry.
K. repeated rebuild is deterministic.
L. zero-hosted VS1 rendering remains compatible.
M. generated meshes pass validation and Renderer CreateMesh/DestroyMesh.
N. renderer resource shutdown completes successfully.

## 14. UI scope

No Door/Window production toolbar, Ribbon, Properties panel, Browser or family UI
is required in this task.

The scripted production-executable acceptance mode is sufficient.

Normal interactive desktop behavior must not regress.

## 15. Out of scope

- families and types
- door leaf or swing
- frames
- panels
- glazing
- hardware
- materials
- generic hosting framework
- rehosting
- cascade delete
- arbitrary opening profiles
- curved or sloped wall hosting
- new persistence schema
- new renderer
- architecture checker relaxation
- new third-party dependency.

## 16. Architecture enforcement

Existing architecture rules remain authoritative, especially:

- R23 PRESENTATION_BRIDGE_BOUNDARY
- R25 DESKTOP_VS1_COMMAND_BOUNDARY
- R26 DESKTOP_VS1_DEPENDENCY_BOUNDARY

tools/architecture_checker.cmake is not in the implementation footprint.

If implementation requires weakening any of these rules:

STOP.

## 17. ACR

ACR = NONE.

A genuine Architecture or Dependency Contract change requires STOP and separate
Architecture Authority classification.