# P1-VS2-T006 - Implementation Brief

Brief ID:
BIM-IB-P1-VS2-T006

Title:
Desktop VS2 End-to-End Acceptance

Status:
FROZEN / IMPLEMENTATION NOT YET AUTHORIZED

Baseline commit:
ceecaf3ec73c4f962eac897bb38043f59682202f

Baseline tree:
0d23f37db7dfe770cc0047cd2bf2938ba758ebe2

Branch:
task/P1-VS2-T006-desktop-vs2-e2e-acceptance

Worktree:
D:\Projects\BIM-Platform-WT-P1-VS2-T006

ACR:
NONE

## 1. Exact implementation footprint

Exactly seven implementation paths are permitted.

MODIFY:

1. src/desktop/CMakeLists.txt
2. src/desktop/include/bim/desktop/vs1_workflow.hpp
3. src/desktop/src/vs1_workflow.cpp
4. src/desktop/src/main.cpp
5. tests/integration/CMakeLists.txt

NEW:

6. src/desktop/src/vs2_acceptance_mode.hpp
7. src/desktop/src/vs2_acceptance_mode.cpp

DELETE:

NONE

Any implementation mutation outside these seven paths requires STOP.

## 2. Explicitly unchanged

The following remain unchanged:

- src/desktop/src/main_window.cpp
- src/desktop/src/main_window.hpp
- src/desktop/src/viewport_window.cpp
- src/desktop/src/viewport_window.hpp
- src/desktop/src/evidence_mode.cpp
- src/desktop/src/evidence_mode.hpp

- src/model/**
- src/document/**
- src/commands/**
- src/query/**
- src/persistence/**
- src/geometry/**
- src/presentation/**
- src/viewport/**

- tools/architecture_checker.cmake
- tests/unit/**
- tests/architecture/**
- vcpkg.json

No third-party dependency change is authorized.

## 3. Existing workflow remains the production workflow

Do not create Vs2Workflow.

Extend the existing:

bim::desktop::Vs1Workflow

with hosted Door and Window operations.

The class name remains unchanged for minimum delta and VS1 compatibility.

## 4. Hosted workflow API

Add hosted mutation operations equivalent to:

CreatedElement CreateDoor(
    const ElementId& host_wall_id,
    double center_u,
    double width,
    double height) noexcept;

WorkflowResult ChangeDoor(
    const ElementId& door_id,
    double center_u,
    double width,
    double height) noexcept;

CreatedElement CreateWindow(
    const ElementId& host_wall_id,
    double center_u,
    double width,
    double height,
    double sill_height) noexcept;

WorkflowResult ChangeWindow(
    const ElementId& window_id,
    double center_u,
    double width,
    double height,
    double sill_height) noexcept;

The existing RemoveElement() remains the delete path.

No DeleteDoor or DeleteWindow API is permitted.

## 5. Identity generation

CreateDoor and CreateWindow use the existing workflow ElementIdGenerator seam.

Generate the durable ElementId before command mutation.

If identity generation fails:

- return IdentityGenerationFailed;
- perform zero document mutation.

Do not add a second identity generator.

## 6. Command forwarding

Hosted mutations delegate only to:

- bim::commands::CreateDoor
- bim::commands::ChangeDoor
- bim::commands::CreateWindow
- bim::commands::ChangeWindow
- bim::commands::DeleteElement

Do not call Document hosted mutation methods directly.

Preserve the existing WorkflowResult translation approach.

## 7. Hosted committed reads

Expose read-only forwards equivalent to:

- FindDoor
- FindWindow
- ListDoors
- ListWindows

using bim::query only.

The existing Level and StraightWall reads remain unchanged.

## 8. Hosted render rebuild

Update RebuildWallMeshes().

For each committed StraightWall:

1. obtain Document::FindHostedWallGeometry(wall.id);
2. reject if no committed hosted-wall spec exists;
3. call bim::presentation::BuildHostedWallMesh(spec, existing geometry tolerance);
4. reject if presentation fails;
5. append only the complete successful RenderMeshData.

Publish scene.meshes only after every wall succeeded.

On failure return an empty new SceneMeshes payload with
WorkflowCode::RenderRebuildFailed or InternalFailure as appropriate.

No partial scene may escape.

Do not duplicate Boolean or tessellation logic in desktop.

## 9. Zero-opening compatibility

BuildHostedWallMesh already owns the zero-cutter compatibility path.

Do not introduce a desktop-side branch that rebuilds legacy wall tessellation
independently.

A wall with no Door or Window must still produce VS1-compatible rendering.

## 10. Desktop executable composition

Modify src/desktop/CMakeLists.txt only as required to:

- compile vs2_acceptance_mode.cpp into bim_desktop_spike;
- preserve bim_desktop_vs1_workflow target dependencies exactly;
- add bim::geometry_occt as a PRIVATE dependency of bim_desktop_spike so the final
  executable supplies the real geometry_api Boolean/tessellation implementation.

Do not link geometry_occt to bim_desktop_vs1_workflow.

Do not change bim::presentation dependencies.

The production executable remains:

bim_desktop_spike

## 11. Acceptance-mode public seam

Add:

src/desktop/src/vs2_acceptance_mode.hpp

and:

src/desktop/src/vs2_acceptance_mode.cpp

The mode is internal to the executable, not a new public BIM library contract.

main.cpp recognizes:

--vs2-acceptance <json-path>

A missing path returns non-zero.

Existing modes remain:

- normal interactive mode;
- --evidence-mode;
- --evidence-mode-live.

Their behavior must not be removed or weakened.

## 12. Acceptance-mode behavior

The acceptance mode must drive the real production workflow.

It must prove at least:

A. process entered production VS2 acceptance mode.
B. a zero-hosted StraightWall produces a valid render mesh.
C. CreateDoor produces an actual opening-effect mesh.
D. CreateWindow produces an elevated actual opening-effect mesh.
E. Door and Window coexist on one StraightWall.
F. ChangeDoor alters the real wall mesh.
G. ChangeWindow alters the real wall mesh.
H. deleting a hosted element restores the affected wall geometry.
I. an invalid hosted mutation is rejected and leaves model/render result unchanged.
J. Save/Open reconstructs hosted state and hosted geometry.
K. repeated RebuildWallMeshes results are deterministic.
L. the no-hosted VS1 rendering path remains accepted.
M. every acceptance mesh passes bim::viewport::ValidateMesh and can complete the
   headless Renderer CreateMesh/DestroyMesh lifecycle.
N. Renderer shutdown succeeds and no live resource handle is intentionally leaked.

The acceptance mode may use deterministic fixed test values and temporary files.

It must not add test-only mutation APIs to production classes.

## 13. Evidence

The acceptance mode writes deterministic machine-readable evidence to the exact
caller-supplied JSON path.

At minimum record:

- task id P1-VS2-T006;
- baseline identity;
- acceptance case A through N pass/fail;
- final overall_passed.

Return code:

0 only when every required acceptance case passed.

Any required case failure returns non-zero.

No test may manufacture PASS without executing the production behavior it claims
to prove.

## 14. CTest registration

Modify tests/integration/CMakeLists.txt to register exactly one new VS2 desktop
acceptance CTest:

integration_p1_vs2_t006_desktop_e2e

This is NOT a separate Catch2 executable.

CTest must invoke the production executable target:

bim_desktop_spike

with:

--vs2-acceptance

and an explicit JSON output path under the build tree.

A headless Qt platform environment may be set for this test if necessary.

Do not create a second desktop binary.

## 15. Real kernel requirement

The final native Windows validation must use the real OpenCASCADE-backed
bim::geometry_occt target.

A stand-in implementation is insufficient for final acceptance.

## 16. Required validation

At minimum prove:

- bim_desktop_spike native build PASS;
- integration_p1_vs2_t006_desktop_e2e PASS;
- integration_p1_vs2_t005_hosted_geometry_viewport PASS;
- integration_p1_t006_vs1_e2e PASS;
- P1-VS2-T004 persistence v3 regressions PASS;
- P1-VS2-T002 hosted recompute regressions PASS;
- R23 PASS;
- R25 PASS;
- R26 PASS;
- direct architecture checker ALL PASS;
- full architecture CTest PASS;
- full native Windows CTest PASS.

Actual discovered test counts are evidence and must not be invented in advance.

## 17. Failure atomicity

A failed command must not alter committed model state.

A failed render rebuild must not return a partial scene.

A failed Open must preserve the previous live workflow document.

A failed hosted Boolean/tessellation operation must not be converted into an
uncut-wall success.

## 18. STOP conditions

STOP immediately if implementation appears to require:

- any path outside the seven-path footprint;
- model contract change;
- command/query contract change;
- document contract change;
- persistence schema v4;
- new third-party dependency;
- vcpkg mutation;
- architecture checker relaxation;
- R23 change;
- R25 weakening;
- R26 change to the workflow dependency set;
- bim::presentation -> bim::geometry_occt;
- bim_desktop_vs1_workflow -> bim::geometry_occt;
- OCCT headers or types in desktop workflow source;
- duplicate tessellation or Boolean logic in desktop;
- a second desktop BIM state authority;
- a second production executable;
- generic hosting framework;
- rehosting;
- hidden geometry correction.

STOP also if native linking proves that supplying geometry_occt at the final
bim_desktop_spike composition boundary cannot satisfy the public geometry_api
operations without an architecture change.

## 19. Review / commit / push

Kimi is not authorized during implementation.

No staging, commit, push, merge, rebase or cleanup is authorized by this brief.

These require later Architecture Authority checkpoints.

## 20. ACR

ACR = NONE.

No source mutation may begin until:

03-IMPLEMENTATION-AUTHORIZATION.md

is separately materialized and Architecture Authority explicitly closes that
authorization checkpoint.