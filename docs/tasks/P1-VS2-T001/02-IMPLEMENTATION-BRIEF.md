# BIM Platform - P1-VS2-T001 Implementation Brief

**Document ID:** BIM-IB-P1-VS2-T001  
**Version:** 1.0  
**Task:** P1-VS2-T001 - Hosted Elements Domain Model  
**Architecture Authority:** Product Authority + ChatGPT  
**Architecture Approval:** APPROVED / FROZEN  
**Implementation Authorization:** NOT AUTHORIZED BY THIS BRIEF  
**ACR:** NONE

## 1. Authoritative Baseline

Implementation, if separately authorized later, must start from:

    HEAD = d7e0dae8b7ce6cf6394981376aabc36061ccc2ab
    TREE = d215c634ea70f08684c753b7cee0d422b6349902

Task branch:

    task/P1-VS2-T001-hosted-elements-domain-model

Task worktree:

    D:\Projects\BIM-Platform-WT-P1-VS2-T001

## 2. Objective

Implement only the frozen P1-VS2-T001 model-domain contract for:

- Door;
- Window;
- OpeningFaceRole;
- OpeningFaceReference;
- structural validation;
- R28 hosted-model boundary enforcement.

No document runtime, persistence, geometry or UI behavior belongs to this task.

## 3. Authorized Implementation Footprint

When implementation is separately authorized, Claude may create or modify only:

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

Exactly ten tracked implementation paths are authorized by the frozen footprint.

No other tracked path may be changed without Architecture Authority approval.

In particular:

    src/model/CMakeLists.txt

must remain unchanged.

## 4. Required Door Contract

Implement:

    struct Door {
        ElementId id;
        ElementId host_wall_id;
        double center_u;
        double width;
        double height;
    };

The type is a project-owned, vendor-neutral value contract.

No raw runtime, persistence, kernel, viewport or UI type may appear in it.

## 5. Required Window Contract

Implement:

    struct Window {
        ElementId id;
        ElementId host_wall_id;
        double center_u;
        double width;
        double height;
        double sill_height;
    };

The type is a project-owned, vendor-neutral value contract.

## 6. Required Opening Reference Contract

Implement:

    enum class OpeningFaceRole : std::uint8_t {
        JambStart,
        JambEnd,
        Head,
        Sill,
    };

and:

    struct OpeningFaceReference {
        ElementId opening_id;
        OpeningFaceRole role;
    };

Provide explicit validity checking for casted out-of-range enum values.

Do not extend WallFaceRole.

Do not reuse P0-T008 FaceRole or PersistentFaceReference.

## 7. ValidationCode Additions

Add exactly the project-owned validation codes required by the frozen contract:

    InvalidHostWallReference
    ElementIdEqualsHostWallId
    NonFiniteHostCoordinate
    NonFiniteWidth
    NonPositiveWidth
    NonFiniteSillHeight
    NonPositiveSillHeight
    InvalidOpeningFaceRole

Reuse the existing:

    InvalidElementId
    NonFiniteHeight
    NonPositiveHeight

Existing ValidationCode meanings must remain unchanged.

ToString(ValidationCode) must return stable names for all new codes.

Unknown/out-of-range ValidationCode behavior must remain unchanged.

## 8. Door Validation Ordering

ValidateDoor must check exactly:

1. id valid
2. host_wall_id valid
3. id != host_wall_id
4. center_u finite
5. width finite
6. width > 0
7. height finite
8. height > 0

Return the first violated rule.

## 9. Window Validation Ordering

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

Return the first violated rule.

## 10. Important center_u Rule

center_u is structural host-local data.

Any finite value is structurally accepted, including:

- negative;
- zero;
- positive.

P1-VS2-T001 must not perform wall-length lookup or fit evaluation.

There is no hidden epsilon.

## 11. Opening Face Semantics

JambStart is toward ordered wall start / minimum U.

JambEnd is toward ordered wall end / maximum U.

Head is the upper horizontal reveal.

Sill is the lower horizontal Window reveal.

Door has no semantic Sill face.

Model-only OpeningFaceReference validation checks only:

- opening_id validity;
- OpeningFaceRole validity.

It does not inspect the owner element type.

Later runtime/geometry semantic resolution must fail closed when Sill is requested for a Door.

## 12. Header-Only Types

The following are header-only model value types:

    door.hpp
    window.hpp
    opening_face_reference.hpp

Do not add corresponding .cpp files.

Do not modify src/model/CMakeLists.txt.

Behavior requiring implementation belongs in the existing validation.cpp only.

## 13. Architecture Rule R28

Implement one minimum-delta architecture rule:

    R28 / HOSTED_MODEL_DOMAIN_BOUNDARY

The rule must mechanically protect the P1-VS2-T001 hosted-domain surface against coupling to:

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

R28 must be comment-aware where necessary so architecture prose does not produce false positives.

Do not weaken any existing architecture rule.

Add:

- one positive real-tree architecture test;
- one controlled negative fixture test;
- WILL_FAIL TRUE for the negative fixture.

## 14. Unit Test Requirements

Use:

    tests/unit/unit_p1_vs2_t001_hosted_elements_domain.cpp

as the single new unit-test source for this task.

The proof must cover the complete frozen structural contract, including:

- Door value semantics;
- Window value semantics;
- all validation failures;
- exact first-failure ordering;
- finite center_u behavior;
- OpeningFaceRole validity;
- OpeningFaceReference validity;
- ToString for new validation codes;
- deterministic repeated validation;
- side-effect-free validation;
- regression of Level;
- regression of StraightWall;
- regression of WallFaceRole.

The target must link only the minimum required neutral model contract and Catch2.

It must not link document, dependency_graph, persistence or geometry_occt.

## 15. Existing Contract Protection

Do not modify the semantic meaning of:

- ElementId;
- Level;
- Point2D;
- StraightWall;
- WallFaceRole;
- WallFaceReference;
- P0-T008 spike identity/reference contracts.

Existing tests remain regression assets.

## 16. Explicitly Prohibited Implementation

Do not implement:

- host lookup;
- host type lookup;
- host graph;
- runtime NodeId;
- wall recompute;
- opening fitting;
- overlap checking;
- geometry cutters;
- Boolean operations;
- persistence;
- schema migration;
- commands;
- query;
- journal;
- viewport;
- desktop;
- Door swing;
- frame/panel/glazing behavior;
- rehost;
- cascade delete.

## 17. Dependency Law

P1-VS2-T001 introduces no dependency.

No toolchain modification is authorized.

No vcpkg modification is authorized.

No preset modification is authorized.

No first-party dependency cycle is permitted.

## 18. Stop and Escalate Conditions

Claude must STOP and return to Architecture Authority if implementation appears to require:

- any tracked path outside the exact ten-path footprint;
- src/model/CMakeLists.txt modification;
- new .cpp files for Door, Window or OpeningFaceReference;
- new dependency;
- toolchain change;
- ElementId contract modification;
- WallFaceRole modification;
- runtime/document lookup inside model validation;
- hidden tolerance;
- world-space authoritative hosted-element coordinates;
- P0-T008 contract changes;
- persistence/schema changes;
- geometry API changes;
- raw kernel identity;
- architecture-checker weakening;
- a first-party dependency cycle.

Do not silently work around a stop condition.

## 19. Required Implementation Evidence

When implementation is separately authorized, the implementation report must include:

1. exact starting HEAD and TREE;
2. exact changed path list;
3. explicit proof the changed path list equals the frozen footprint subset actually required;
4. implementation summary by contract area;
5. build result;
6. focused P1-VS2-T001 unit-test result;
7. architecture-test result;
8. relevant existing model regression result;
9. applicable full regression result;
10. git diff --check;
11. final git status --short;
12. confirmation that src/model/CMakeLists.txt is unchanged;
13. confirmation of no dependency/toolchain change;
14. unresolved concerns, if any;
15. ACR assessment.

## 20. Lifecycle Restrictions

This Brief does not itself authorize implementation.

Current state:

    Architecture contract = APPROVED / FROZEN
    Governance            = MATERIALIZED BY A6
    Implementation        = NOT AUTHORIZED
    Claude                = NOT AUTHORIZED
    Kimi                  = NOT AUTHORIZED
    Staging               = NOT AUTHORIZED
    Commit                = NOT AUTHORIZED
    Push                  = NOT AUTHORIZED
    Integration           = NOT AUTHORIZED
    Cleanup               = NOT AUTHORIZED
    ACR                   = NONE
