# BIM Platform - P1-VS2-T001 Implementation Authorization

**Document ID:** BIM-AUTH-P1-VS2-T001  
**Version:** 1.0  
**Task:** P1-VS2-T001 - Hosted Elements Domain Model  
**Architecture Authority:** Product Authority + ChatGPT  
**Architecture Contract:** APPROVED / FROZEN  
**Authorization Materialization:** A7-R0  
**Authorization Effective State:** PENDING A7-R1 BYTE LOCK  
**ACR:** NONE

## 1. Authoritative Baseline

Implementation is anchored to:

    HEAD = d7e0dae8b7ce6cf6394981376aabc36061ccc2ab
    TREE = d215c634ea70f08684c753b7cee0d422b6349902

Task branch:

    task/P1-VS2-T001-hosted-elements-domain-model

Task worktree:

    D:\Projects\BIM-Platform-WT-P1-VS2-T001

Canonical main remains read-only during task implementation.

## 2. Frozen Governance Inputs

The following governance documents are immutable implementation inputs:

    docs/tasks/P1-VS2-T001/00-TASK-RECORD.md
    SHA256 = 78BC14A29FA03AAE3CE1F1E93D2A3545C4501729BBACD2CFD972401D2E427EBA

    docs/tasks/P1-VS2-T001/01-ARCHITECTURE-GATE.md
    SHA256 = 27D471E29E02E0F1EEA88B511BFEE7A95E7FF3D04F0AB0AD42AE8A71B69ED4FB

    docs/tasks/P1-VS2-T001/02-IMPLEMENTATION-BRIEF.md
    SHA256 = C41ABBF85552A3A7923B41C05A85F26A84457B2B35C29D5289E04849E3EC7E9B

Claude must not modify these files.

This authorization file must also remain unchanged after A7-R1 freezes its SHA256.

## 3. Authorization Effectiveness

This A7-R0 checkpoint materializes the authorization record only.

Implementation authorization is NOT yet effective.

Claude remains NOT AUTHORIZED to modify production/test/architecture files until:

    P1-VS2-T001 A7-R1 = PASS / CLOSED

and Architecture Authority explicitly confirms:

    P1-VS2-T001 IMPLEMENTATION = AUTHORIZED

No implementation may begin merely because this file exists.

## 4. Exact Authorized Implementation Footprint

Once A7-R1 passes and implementation becomes effective, Claude may create or modify only these ten tracked implementation paths:

    src/model/include/bim/model/door.hpp
    src/model/include/bim/model/window.hpp
    src/model/include/bim/model/opening_face_reference.hpp
    src/model/include/bim/model/validation.hpp
    src/model/src/validation.cpp
    tests/unit/unit_p1_vs2_t001_hosted_elements_domain.cpp
    tests/unit/CMakeLists.txt
    tools/architecture_checker.cmake
    tests/architecture/CMakeLists.txt
    tests/fixtures/p1_vs2_t001_bad_hosted_model_boundary/model/include/bim/model/bad_hosted_element.hpp

No other tracked implementation path is authorized.

In particular:

    src/model/CMakeLists.txt

must remain unchanged.

## 5. Required Production Contract

Implementation must conform exactly to the frozen Architecture Gate and Implementation Brief.

Required model contracts:

    Door
    Window
    OpeningFaceRole
    OpeningFaceReference

Required structural validation additions:

    InvalidHostWallReference
    ElementIdEqualsHostWallId
    NonFiniteHostCoordinate
    NonFiniteWidth
    NonPositiveWidth
    NonFiniteSillHeight
    NonPositiveSillHeight
    InvalidOpeningFaceRole

Existing:

    InvalidElementId
    NonFiniteHeight
    NonPositiveHeight

must be reused as frozen.

Existing validation semantics must remain unchanged.

## 6. Door Validation Order

ValidateDoor must check exactly:

1. id valid
2. host_wall_id valid
3. id != host_wall_id
4. center_u finite
5. width finite
6. width > 0
7. height finite
8. height > 0

First failure wins.

## 7. Window Validation Order

ValidateWindow must check exactly:

1. id valid
2. host_wall_id valid
3. id != host_wall_id
4. center_u finite
5. width finite
6. width > 0
7. height finite
8. height > 0
9. sill_height finite
10. sill_height > 0

First failure wins.

No hidden epsilon is permitted.

Finite negative, zero and positive center_u values are structurally valid.

## 8. Opening Semantic Reference Contract

OpeningFaceRole contains exactly:

    JambStart
    JambEnd
    Head
    Sill

No fifth role is authorized.

WallFaceRole must not change.

OpeningFaceReference contains only:

    ElementId opening_id
    OpeningFaceRole role

No raw topology, kernel, runtime, storage or viewport identity may be embedded.

Door + Sill is not rejected by structural reference validation alone.

Later semantic resolution must fail closed for Door + Sill.

## 9. Architecture Enforcement

Implementation must add the frozen minimum-delta rule:

    R28 / HOSTED_MODEL_DOMAIN_BOUNDARY

The rule must protect the hosted model-domain surface against coupling to:

- document;
- dependency_graph;
- commands;
- query;
- transactions;
- persistence;
- geometry_occt;
- viewport;
- desktop;
- Qt;
- bgfx;
- SQLite;
- ODA;
- IfcOpenShell.

Required proof:

- positive real-tree architecture test;
- controlled negative fixture;
- negative fixture registered WILL_FAIL TRUE.

Existing architecture rules must not be weakened.

Existing R1 and R7 remain authoritative.

## 10. Scope Prohibitions

Implementation must not add:

- document runtime ownership;
- NodeId state;
- graph registration;
- dependency edges;
- recompute;
- host existence lookup;
- host-type lookup;
- opening-fit checks;
- overlap checks;
- geometry generation;
- OCCT Boolean operations;
- persistence/schema v3;
- commands;
- query;
- transaction/journal behavior;
- viewport;
- desktop;
- rehost;
- cascade deletion;
- families/types;
- materials;
- arbitrary-profile openings.

## 11. Dependency and Toolchain Law

No new dependency is authorized.

No modification is authorized to:

    vcpkg.json
    vcpkg-configuration.json
    CMakePresets.json

No first-party dependency cycle is permitted.

No geometry API modification is authorized.

No ElementId contract modification is authorized.

No P0-T008 contract modification is authorized.

## 12. Claude Execution Rules

After A7-R1 PASS and explicit Architecture Authority activation, Claude may implement P1-VS2-T001 only.

Claude must:

- work only in the isolated P1-VS2-T001 worktree;
- preserve governance files byte-identically;
- stay within the exact ten-path footprint;
- implement minimum delta only;
- run required build/tests;
- report exact evidence;
- STOP on any architecture contradiction.

Claude must not:

- commit;
- push;
- merge;
- rebase;
- reset;
- restore;
- clean;
- prune worktrees;
- modify canonical main;
- modify governance files;
- expand scope;
- invoke Kimi;
- silently resolve a stop condition.

## 13. Stop Conditions

Claude must STOP and return to Architecture Authority if implementation appears to require:

- any tracked path outside the ten-path footprint;
- src/model/CMakeLists.txt modification;
- a new Door/Window/OpeningFaceReference .cpp file;
- new dependency;
- toolchain change;
- ElementId changes;
- WallFaceRole changes;
- P0-T008 changes;
- geometry API changes;
- runtime/document lookup in model validation;
- hidden tolerance;
- world-space authoritative hosted placement;
- persistence/schema work;
- raw kernel identity;
- architecture-checker weakening;
- first-party dependency cycle.

No workaround is authorized.

## 14. Required Evidence After Implementation

Claude's implementation report must provide:

1. starting HEAD;
2. starting TREE;
3. governance SHA verification;
4. exact changed paths;
5. proof no path outside the authorized footprint changed;
6. implementation summary;
7. focused P1-VS2-T001 unit test result;
8. architecture result;
9. relevant model regressions;
10. full applicable regression result;
11. build result;
12. git diff --check;
13. final git status --short;
14. confirmation src/model/CMakeLists.txt is unchanged;
15. confirmation of no dependency/toolchain change;
16. unresolved concerns;
17. ACR assessment.

## 15. Lifecycle Restrictions

At A7-R0 completion:

    A1 = PASS / CLOSED
    A2 = APPROVED / FROZEN / CLOSED
    A3 = PASS / CLOSED
    A4 = PASS / CLOSED
    A5 = PASS / CLOSED
    A6 = PASS / CLOSED

    A7-R0 authorization record = MATERIALIZED
    A7-R1 byte lock            = REQUIRED

    Implementation effective   = NO
    Claude                     = NOT AUTHORIZED YET
    Kimi                       = NOT AUTHORIZED
    Staging                    = NOT AUTHORIZED
    Commit                     = NOT AUTHORIZED
    Push                       = NOT AUTHORIZED
    Integration                = NOT AUTHORIZED
    Cleanup                    = NOT AUTHORIZED
    ACR                        = NONE
