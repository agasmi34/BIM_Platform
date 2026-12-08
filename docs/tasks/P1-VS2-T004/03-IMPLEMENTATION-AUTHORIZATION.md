# P1-VS2-T004 - Implementation Authorization

Authorization Status:
AUTHORIZED

Architecture Authority authorization:
Claude is AUTHORIZED to implement P1-VS2-T004 only within the exact frozen
16-path implementation footprint below.

## Authorized implementation paths

Modify only:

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

Create only:

14. src/persistence/src/detail/schema_v3.hpp
15. src/persistence/src/detail/schema_v3.cpp
16. tests/integration/integration_p1_vs2_t004_schema_v3.cpp

Delete:

NONE

## Governing contract

Implementation must conform exactly to:

docs/tasks/P1-VS2-T004/01-ARCHITECTURE-GATE.md

and:

docs/tasks/P1-VS2-T004/02-IMPLEMENTATION-BRIEF.md

The frozen architecture includes:

- PRAGMA user_version = 3 as sole schema authority
- element types 1 Level, 2 StraightWall, 3 Door, 4 Window
- durable Door and Window authoritative parameters
- atomic 0 -> 3, 1 -> 3 and 2 -> 3 migration laws
- schema-v1 and schema-v2 historical behavior preservation
- deterministic persistence ordering
- global four-kind ElementId namespace
- Level -> StraightWall
- Door -> StraightWall
- Window -> StraightWall reconstruction
- hosted Save/Open enablement
- hosted journal coordination
- atomic snapshot plus pending-journal durability
- R21/R22 architecture preservation
- no runtime NodeId or derived geometry persistence

## Prohibitions

Claude MUST NOT modify any path outside the exact 16-path footprint.

Claude MUST NOT modify:

tools/architecture_checker.cmake
tests/architecture/CMakeLists.txt
tests/fixtures/**
src/model/**
src/commands/**
src/query/**
src/dependency_graph/**
src/geometry/**
src/presentation/**
src/viewport/**
src/desktop/**

No implementation of:

opening Boolean geometry
viewport
desktop/UI
rehost
cascade deletion
generic hosting framework
event sourcing
journal replay
undo/redo
autosave
collaboration/cloud sync

No new third-party dependency.

## Lifecycle restrictions

This authorization permits implementation and implementation-side testing
inside the exact frozen footprint only.

It does NOT authorize:

Independent review
staging
commit
push
merge
rebase
reset
restore
branch deletion
worktree deletion
cleanup

Independent Reviewer:
NOT AUTHORIZED

Staging:
NOT AUTHORIZED

Commit:
NOT AUTHORIZED

Push:
NOT AUTHORIZED

Any required path outside the frozen 16-path footprint is a STOP and must
return to Architecture Authority before mutation.

Any architecture-contract conflict is a STOP and must return to
Architecture Authority.

ACR:
NONE