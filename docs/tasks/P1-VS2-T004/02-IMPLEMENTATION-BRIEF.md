# P1-VS2-T004 - Implementation Brief

Implementation Status:
NOT AUTHORIZED

ACR:
NONE

## Exact implementation footprint

Modify exactly:

1. src/persistence/CMakeLists.txt
2. src/persistence/include/bim/persistence/document_store.hpp
3. src/persistence/src/document_store.cpp
4. src/persistence/src/detail/schema_v2.hpp
5. src/persistence/src/detail/schema_v2.cpp
6. src/document/include/bim/document/document.hpp
7. src/document/src/document.cpp
8. tests/integration/CMakeLists.txt
9. tests/integration/integration_p1_t004_schema_v2.cpp
10. tests/integration/integration_p1_t004_save_reopen.cpp
11. tests/integration/integration_p1_t004_save_atomicity.cpp
12. tests/integration/integration_p1_t004_journal_coordination.cpp
13. tests/integration/integration_p1_vs2_t002_hosted_recompute.cpp

Create exactly:

14. src/persistence/src/detail/schema_v3.hpp
15. src/persistence/src/detail/schema_v3.cpp
16. tests/integration/integration_p1_vs2_t004_schema_v3.cpp

Delete:

NONE

No other implementation path may change without return to Architecture
Authority.

## Required schema implementation

Add schema-v3 detail support with:

kSchemaV3Version = 3

Element type encoding:

1 Level
2 StraightWall
3 Door
4 Window

Add exact durable Door and Window tables required by the Architecture Gate.

Implement validation of exact schema-v3 shape.

Implement:

empty 0 -> 3
valid 1 -> 3
valid 2 -> 3
valid 3 open/validate
newer/invalid reject

All migration/bootstrap operations are atomic.

## Required schema-v2 refactor

Only the minimum transaction-neutral table/materialization helper may be
extracted.

Do not change the frozen schema-v2 shape or version-2 behavior.

Historical schema-v2 tests must continue to prove schema v2 independently
of the current schema-v3 public document store.

## Required document store changes

DocumentSnapshot gains:

doors
windows

Save validation covers all four kinds and one global ElementId namespace.

Door/Window hosts must exist as StraightWalls.

Persist all four kinds in deterministic ElementId order.

Load validates and reconstructs all four authoritative kinds.

Do not persist runtime identities or derived state.

## Required Document changes

Remove the temporary hosted Save rejection.

Save snapshot includes Door and Window.

Open reconstructs Door and Window after Level and StraightWall.

Do not weaken hosted runtime validation.

Add journal kinds:

bim.document.add_door.v1
bim.document.update_door.v1
bim.document.add_window.v1
bim.document.update_window.v1

Hosted DeleteElement uses:

bim.document.delete_element.v1

No new public lifecycle result code is required.

No public mutation API addition is required.

## Required tests

New schema-v3 test must prove at minimum:

- direct atomic 0 -> 3
- unknown v0 rejection
- valid v1 -> 3 with journal preservation
- valid v2 -> 3 with Level/Wall preservation
- failed v1 -> 3 rollback
- failed v2 -> 3 rollback
- v3 exact schema validation
- element codes 1/2/3/4
- Door/Window foreign-key host rules
- unsupported >3 rejection
- canonical ElementId validation

Save/reopen tests must prove:

- Door round trip
- Window round trip
- exact hosted parameters
- deterministic order
- mixed Level/Wall/Door/Window state
- dependencies rebuilt after reopen
- wall-dependent protection after reopen
- hosted update remains live after reopen
- failed open leaves target unchanged

Atomicity tests must include hosted state and journal.

Journal tests must prove:

- add Door
- update Door
- add Window
- update Window
- hosted delete using generic delete kind
- rejected hosted mutation produces no transaction
- exact 16-byte ElementId payload contract remains unchanged

The P1-VS2-T002 integration persistence expectations must be reconciled
from temporary fail-closed Save behavior to successful schema-v3
Save/Open behavior.

Existing Level/StraightWall, schema-v1 and schema-v2 regressions remain
mandatory.

## Architecture

R21/R22 already enforce the required layering.

Do not modify:

tools/architecture_checker.cmake
tests/architecture/CMakeLists.txt
tests/fixtures/**

## Out of scope

No OCCT opening Boolean.
No viewport or desktop work.
No rehost.
No generic hosting framework.
No new dependency.