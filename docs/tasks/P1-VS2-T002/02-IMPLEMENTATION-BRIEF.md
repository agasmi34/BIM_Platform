# BIM Platform - P1-VS2-T002 Implementation Brief

Implementation Status: AUTHORIZED
ACR: NONE

## Required production changes

Modify only:

1. src/document/include/bim/document/document.hpp
2. src/document/src/document.cpp

## Required test changes

Modify only:

3. tests/unit/CMakeLists.txt
4. tests/integration/CMakeLists.txt

Create only:

5. tests/unit/unit_p1_vs2_t002_hosted_runtime.cpp
6. tests/integration/integration_p1_vs2_t002_hosted_recompute.cpp

No other path may change.

## Required Document behavior

Add public Door/Window mutation and read APIs.

Extend private State with Door and Window ownership.

Extend global ElementId uniqueness.

Extend runtime invariants and graph reconstruction.

Hosted nodes have no geometry result of their own.

Dirty Door/Window evaluation propagates downstream to StraightWall.

Wall update explicitly revalidates all hosted children before publication.

## Required result behavior

Structural model failure:
InvalidElement with the exact ValidationCode.

Missing host or missing update target:
ElementNotFound.

Existing wrong-kind host or update target:
ElementKindMismatch.

Changed host_wall_id during Door/Window update:
RehostNotAllowed.

Horizontal or vertical strict-fit failure:
HostedOpeningOutOfBounds.

Overlap or touch:
HostedOpeningConflict.

Wall deletion with hosted children:
ElementHasDependents.

## Required tests

Proof must cover:

- AddDoor
- AddWindow
- global id uniqueness
- missing host
- host wrong kind
- strict wall-start boundary
- strict wall-end boundary
- Door vertical fit
- Window vertical fit
- no epsilon
- Door/Door conflict
- Window/Window conflict
- Door/Window conflict
- touching rejected
- UpdateDoor
- UpdateWindow
- rehost rejected
- hosted edit recompute
- wall edit hosted revalidation
- whole-mutation atomic rejection
- Delete Door
- Delete Window
- wall delete blocked by hosted children
- Level deletion regression
- FindDoor / FindWindow
- ListDoors / ListWindows sorted by ElementId
- existing DocumentResultCode numeric values unchanged
- new result code ordering
- Level/StraightWall regression
- hosted-state Save fails closed
- Level/StraightWall-only Save/Open regression

## Test targets

unit_p1_vs2_t002_hosted_runtime

integration_p1_vs2_t002_hosted_recompute

Each target links only:

bim::document
Catch2::Catch2WithMain

No test may link dependency_graph directly.

## Explicit non-goals

No commands.
No query extension.
No persistence schema v3.
No OCCT Boolean.
No tessellation.
No viewport.
No desktop/UI.
No rehost.
No cascade deletion.
No family/type system.