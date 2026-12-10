# P1-VS2-T006 - Task Record

Task:
P1-VS2-T006

Title:
Desktop VS2 End-to-End Acceptance

Baseline commit:
ceecaf3ec73c4f962eac897bb38043f59682202f

Baseline tree:
0d23f37db7dfe770cc0047cd2bf2938ba758ebe2

Branch:
task/P1-VS2-T006-desktop-vs2-e2e-acceptance

Worktree:
D:\Projects\BIM-Platform-WT-P1-VS2-T006

Architecture Authority:
ChatGPT acting as Architecture Authority under Product Authority approval.

Implementation Engineer:
Claude

Independent Reviewer:
Kimi

## Objective

Close Vertical Slice 2 by proving the accepted hosted Door and Window capability
through the real production desktop composition:

Desktop executable
-> desktop workflow
-> commands / query
-> document
-> HostedWallGeometrySpec
-> presentation hosted-wall bridge
-> geometry_api
-> geometry_occt
-> RenderMeshData
-> viewport / renderer.

The task is acceptance and minimum desktop composition only.

It is not a new BIM feature-development task.

## Predecessors

- Phase 0: CLOSED
- VS1 P1-T001 through P1-T006: CLOSED
- P1-VS2-T001 Hosted Elements Domain Model: CLOSED
- P1-VS2-T002 Hosted Runtime & Dependency Recompute: CLOSED
- P1-VS2-T003 Hosted Commands & Query: CLOSED
- P1-VS2-T004 Persistence Schema v3: CLOSED
- P1-VS2-T005 Hosted Opening Geometry & Viewport Bridge: CLOSED

## Lifecycle state

A1 - Baseline & repository readiness: PASS / CLOSED
A2 - Desktop VS2 acceptance architecture freeze: APPROVED / FROZEN / CLOSED
A3 - Task branch & worktree bootstrap: PASS / CLOSED
A4 - Desktop production-path discovery: PASS / CLOSED
A5 - Exact implementation footprint: APPROVED / FROZEN / CLOSED
A6 - Governance materialization: OPEN

Implementation:
NOT AUTHORIZED

Independent review:
NOT AUTHORIZED

Staging:
NOT AUTHORIZED

Commit:
NOT AUTHORIZED

Push:
NOT AUTHORIZED

## Exact implementation footprint

Exactly 7 paths:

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

The complete implementation contract is frozen in:
02-IMPLEMENTATION-BRIEF.md

## ACR

ACR = NONE

No implementation work is authorized by this Task Record.