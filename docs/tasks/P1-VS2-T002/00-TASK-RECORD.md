# BIM Platform - P1-VS2-T002 Task Record

Task: P1-VS2-T002 - Hosted Runtime & Dependency Recompute
Vertical Slice: VS2 - Hosted Door + Window
Architecture Status: APPROVED / FROZEN
Implementation Status: AUTHORIZED
ACR: NONE

## Baseline

HEAD = 5c1ee1d272deee285f64612c95d7132aca7fd4fc
TREE = a972ef34018c44038e39534f8b18fa1d9dd9cf4d

Branch:
task/P1-VS2-T002-hosted-runtime-dependency-recompute

Worktree:
D:\Projects\BIM-Platform-WT-P1-VS2-T002

## Objective

Extend the existing bim::document runtime to own Door and Window live state,
validate hosting against StraightWall, maintain hosted dependency edges,
perform deterministic recompute and preserve strong atomicity.

## Dependency graph

Level -> StraightWall
Door -> StraightWall
Window -> StraightWall

No reverse StraightWall -> hosted edge.
No opening pseudo-node.

## Runtime rules

Horizontal:
center_u - width/2 > 0
center_u + width/2 < wall_length

Door:
height < wall.height

Window:
sill_height + height < wall.height

Hosted openings on the same wall may neither overlap nor touch.

No epsilon.
No clipping.
No automatic shifting.
No rehost.
No cascade delete.

## Exact implementation footprint

MODIFY:
- src/document/include/bim/document/document.hpp
- src/document/src/document.cpp
- tests/unit/CMakeLists.txt
- tests/integration/CMakeLists.txt

NEW:
- tests/unit/unit_p1_vs2_t002_hosted_runtime.cpp
- tests/integration/integration_p1_vs2_t002_hosted_recompute.cpp

No other implementation path is authorized.

## Lifecycle

A1 = PASS / CLOSED
A2 = APPROVED / FROZEN / CLOSED
A3 = PASS / CLOSED
A4 = PASS / CLOSED
A5 = APPROVED / FROZEN / CLOSED
A6 = PASS / CLOSED
A7 = IMPLEMENTATION AUTHORIZATION

Implementation = AUTHORIZED
Claude = AUTHORIZED FOR IMPLEMENTATION ONLY
Kimi = NOT AUTHORIZED
Commit = NOT AUTHORIZED
Push = NOT AUTHORIZED
ACR = NONE