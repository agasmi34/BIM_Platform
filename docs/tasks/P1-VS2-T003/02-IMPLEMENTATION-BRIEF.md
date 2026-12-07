# P1-VS2-T003 Implementation Brief

Status: FROZEN / IMPLEMENTATION NOT YET AUTHORIZED

## Exact implementation footprint

Exactly seven existing implementation/test paths may be modified:

1. src/commands/include/bim/commands/commands.hpp
2. src/commands/src/commands.cpp
3. src/query/include/bim/query/query.hpp
4. src/query/src/query.cpp
5. tests/unit/unit_p1_t003_commands_query.cpp
6. tests/integration/integration_p1_t003_commands_query_vertical_slice.cpp
7. tools/architecture_checker.cmake

No new implementation or test file is authorized.

No deletion is authorized.

## Explicitly unchanged

- src/commands/CMakeLists.txt
- src/query/CMakeLists.txt
- tests/unit/CMakeLists.txt
- tests/integration/CMakeLists.txt
- tests/architecture/CMakeLists.txt
- src/document/**
- src/model/**
- src/dependency_graph/**
- src/transactions/**
- src/persistence/**
- src/geometry/**
- src/presentation/**
- src/viewport/**
- src/desktop/**

## Required command behavior

CreateDoor delegates to Document::AddDoor.
CreateWindow delegates to Document::AddWindow.

ChangeDoor:
- locate Door
- distinguish wrong kind from missing id
- preserve id and host_wall_id
- change only center_u, width, height
- delegate to Document::UpdateDoor

ChangeWindow:
- locate Window
- distinguish wrong kind from missing id
- preserve id and host_wall_id
- change only center_u, width, height, sill_height
- delegate to Document::UpdateWindow

ChangeStraightWallGeometry must classify Door or Window ids as
ElementKindMismatch rather than ElementNotFound.

DeleteElement remains generic.

## Required query behavior

Add thin read-only forwards:
- FindDoor
- FindWindow
- ListDoors
- ListWindows

## Required tests

Prove:
- Door / Window create
- Door / Window change
- host/id preservation
- InvalidElement validation propagation
- global duplicate ids
- missing/wrong-kind host
- hosted out-of-bounds mapping
- hosted conflict mapping
- missing/wrong-kind change targets
- StraightWall change wrong-kind against Door/Window
- hosted delete
- wall dependent protection
- zero mutation on command failure
- deterministic hosted query lists
- CommandResultCode numeric stability
- existing VS1 command/query regressions
- architecture checker rejects hosted mutations from read-only query/direct boundaries

ACR: NONE