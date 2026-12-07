# P1-VS2-T003 Implementation Authorization

Status: AUTHORIZED

Architecture Authority has frozen:
- task contract
- public API delta
- result-code delta
- query semantics
- exact seven-path implementation footprint
- required validation scope

Implementation Engineer:
AUTHORIZED

Implementation agent:
Claude

Claude may modify exactly these seven existing paths:

1. src/commands/include/bim/commands/commands.hpp
2. src/commands/src/commands.cpp
3. src/query/include/bim/query/query.hpp
4. src/query/src/query.cpp
5. tests/unit/unit_p1_t003_commands_query.cpp
6. tests/integration/integration_p1_t003_commands_query_vertical_slice.cpp
7. tools/architecture_checker.cmake

No other implementation, test, build, architecture-registration, persistence,
document-runtime, model, geometry, viewport, desktop or project file may be
modified.

Required implementation:
- CreateDoor
- ChangeDoor
- CreateWindow
- ChangeWindow
- hosted CommandResultCode translation
- hosted query Find/List functions
- wrong-kind correction for ChangeStraightWallGeometry
- R20/direct mutation guard extension for hosted mutations
- mandatory focused unit/integration test expansion

Prohibited:
- rehost API
- DeleteDoor
- DeleteWindow
- generic hosting framework
- persistence schema v3
- hosted journal persistence
- opening Boolean geometry
- viewport hosted-cut work
- desktop/UI work
- architecture-rule weakening
- new implementation/test files
- CMake registration changes
- staging
- commit
- push
- merge
- rebase
- reset
- cleanup

Implementation must preserve:
- frozen CommandResultCode values 0 through 10
- HostedOpeningOutOfBounds = 11
- HostedOpeningConflict = 12
- ValidationCode propagation
- query read-only boundary
- deterministic ElementId ordering
- atomic Document semantics

Independent Reviewer:
NOT AUTHORIZED

Staging:
NOT AUTHORIZED

Commit:
NOT AUTHORIZED

Push:
NOT AUTHORIZED

ACR:
NONE

Claude must stop after implementation and validation evidence.
Claude must not stage, commit, push or expand the footprint.