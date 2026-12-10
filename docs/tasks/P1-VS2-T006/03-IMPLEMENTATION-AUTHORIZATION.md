# P1-VS2-T006 - Implementation Authorization

Authorization ID:
BIM-AUTH-P1-VS2-T006

Task:
Desktop VS2 End-to-End Acceptance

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
ceecaf3ec73c4f962eac897bb38043f59682202f

Tree:
0d23f37db7dfe770cc0047cd2bf2938ba758ebe2

Branch:
task/P1-VS2-T006-desktop-vs2-e2e-acceptance

Worktree:
D:\Projects\BIM-Platform-WT-P1-VS2-T006

Any baseline mismatch requires STOP.

## 2. Governing document pins

00-TASK-RECORD.md

SHA256:
DD7A74C4D5D578FDC148BA4357AAF76159A5F6F2A9CA03D0963EEB566EBDCF8F

01-ARCHITECTURE-GATE.md

SHA256:
43104C75EF81F80EEA259095AA006D46FFE2EB03A6D26E6B98134A34839E622D

02-IMPLEMENTATION-BRIEF.md

SHA256:
100084CC355AB2B65921707C33F2281B99D4A63D1DC231A358C45EBC8376151F

Any governing-document mismatch requires STOP.

## 3. Exact authorized implementation footprint

Exactly seven implementation paths are authorized.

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

No implementation mutation outside these seven paths is authorized.

## 4. Authorized implementation scope

Claude is authorized to implement only the frozen P1-VS2-T006 contract.

The existing bim::desktop::Vs1Workflow remains the production workflow.

Do not create a separate Vs2Workflow.

Extend the workflow with:

- CreateDoor
- ChangeDoor
- CreateWindow
- ChangeWindow
- FindDoor
- FindWindow
- ListDoors
- ListWindows

Hosted mutations must use bim::commands.

Hosted reads must use bim::query.

Delete remains the generic existing RemoveElement / DeleteElement path.

## 5. Hosted render path

RebuildWallMeshes() must use:

query::ListStraightWalls
-> Document::FindHostedWallGeometry
-> presentation::BuildHostedWallMesh
-> RenderMeshData.

Do not duplicate tessellation or Boolean logic in desktop.

Do not publish a partial scene.

A zero-opening wall must continue through the compatibility behavior already owned
by BuildHostedWallMesh.

## 6. Kernel composition authorization

The final executable:

bim_desktop_spike

may add:

bim::geometry_occt

as a PRIVATE final-composition dependency.

This permission does NOT extend to:

bim_desktop_vs1_workflow

or:

bim::presentation.

The workflow target dependency set remains EXACTLY:

- bim::commands
- bim::query
- bim::document
- bim::presentation

R23, R25 and R26 must remain valid without checker relaxation.

## 7. Production acceptance mode

Claude is authorized to add internal executable mode:

bim_desktop_spike.exe --vs2-acceptance <json-path>

using:

src/desktop/src/vs2_acceptance_mode.hpp
src/desktop/src/vs2_acceptance_mode.cpp

Existing interactive and evidence modes must remain intact.

The mode must exercise the production workflow and real native geometry
composition.

## 8. Required acceptance matrix

The implementation must prove:

A. acceptance mode enters successfully.
B. no-hosted StraightWall renders.
C. Door creates a real opening.
D. Window creates a real elevated opening.
E. Door and Window coexist.
F. ChangeDoor changes rendered geometry.
G. ChangeWindow changes rendered geometry.
H. hosted deletion restores geometry.
I. rejected hosted mutation preserves accepted state and geometry.
J. Save/Open reconstructs hosted state and geometry.
K. repeated rebuild is deterministic.
L. VS1 zero-hosted compatibility remains valid.
M. meshes pass validation and real headless renderer CreateMesh/DestroyMesh.
N. renderer shutdown/resource lifecycle succeeds.

Evidence must be machine-readable JSON at the caller-provided path.

Return code 0 only when every required acceptance case passes.

## 9. CTest authorization

Exactly one new VS2 desktop acceptance CTest registration is authorized:

integration_p1_vs2_t006_desktop_e2e

It must invoke:

bim_desktop_spike

with:

--vs2-acceptance

It must not create a separate acceptance executable.

## 10. Existing boundaries remain frozen

No mutation is authorized in:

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

No new third-party dependency is authorized.

No schema v4 is authorized.

No generic hosting framework is authorized.

No rehosting is authorized.

No Door/Window production toolbar, Ribbon, Browser or Properties UI is required.

## 11. Required implementation self-checks

Before returning implementation evidence, Claude must at minimum inspect:

- git status;
- git diff;
- exact changed-path footprint;
- no staged changes;
- unchanged baseline HEAD/TREE;
- R23/R25/R26 implications;
- CMake composition consistency.

Claude may run available local builds/tests.

If the environment cannot execute native Windows/OpenCASCADE validation, Claude
must state that clearly.

Claude must not claim native validation without evidence.

## 12. STOP conditions

Claude must STOP without expanding scope if implementation requires:

- path outside the seven authorized implementation paths;
- architecture checker modification;
- R23 relaxation;
- R25 weakening;
- R26 workflow dependency change;
- model/domain contract change;
- command/query public-contract change;
- document contract change;
- persistence schema v4;
- new dependency;
- vcpkg mutation;
- geometry_occt linked into bim_desktop_vs1_workflow;
- geometry_occt linked into bim::presentation;
- OCCT/OpenCASCADE type or header in workflow source;
- duplicate Boolean or tessellation implementation;
- second production desktop executable;
- second live BIM Document authority;
- generic hosting framework;
- hidden tolerance or auto-correction.

Native link inability at the authorized final composition boundary also requires
STOP and Architecture Authority classification.

## 13. Prohibited lifecycle actions

Claude is NOT authorized to:

- stage;
- commit;
- amend;
- push;
- merge;
- rebase;
- reset;
- restore;
- delete branches;
- delete worktrees;
- clean repository state;
- invoke Kimi as reviewer.

Implementation must remain an unstaged candidate for Architecture Authority
validation.

## 14. Independent review

Kimi remains NOT AUTHORIZED during implementation.

Independent review requires a separate Architecture Authority checkpoint after
native validation.

## 15. ACR

ACR = NONE.