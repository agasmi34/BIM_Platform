# BIM Platform - P1-VS2-T001 Task Record

**Document ID:** BIM-TR-P1-VS2-T001  
**Version:** 1.0  
**Task:** P1-VS2-T001 - Hosted Elements Domain Model  
**Vertical Slice:** VS2 - Hosted Door + Window  
**Architecture Authority:** Product Authority + ChatGPT  
**Architecture Status:** APPROVED / FROZEN  
**Implementation Status:** NOT AUTHORIZED  
**ACR:** NONE

## 1. Authoritative Baseline

P1-VS2-T001 starts from the accepted VS1 baseline:

    HEAD = d7e0dae8b7ce6cf6394981376aabc36061ccc2ab
    TREE = d215c634ea70f08684c753b7cee0d422b6349902

Baseline subject:

    feat(desktop): add VS1 end-to-end acceptance

Task branch:

    task/P1-VS2-T001-hosted-elements-domain-model

Task worktree:

    D:\Projects\BIM-Platform-WT-P1-VS2-T001

Canonical main remains the integration authority.

## 2. Governance Lineage

- P1-T006 = CLOSED / INTEGRATED / VALIDATED / REVIEWED / PUSHED / CLEANED.
- P1-NEXT-A1 = PASS / CLOSED.
- P1-NEXT-A2 = APPROVED / FROZEN / CLOSED.
- P1-NEXT-A3 = APPROVED / FROZEN / CLOSED.
- P1-VS2-T001 A1 = PASS / CLOSED.
- P1-VS2-T001 A2 = APPROVED / FROZEN / CLOSED.
- P1-VS2-T001 A3 = PASS / CLOSED.
- P1-VS2-T001 A4 = PASS / CLOSED.
- P1-VS2-T001 A5 = PASS / CLOSED.
- P1-VS2-T001 A6 materializes governance only.

No production implementation is authorized by this record.

## 3. Objective

P1-VS2-T001 introduces the production model-domain contracts required for the first VS2 hosted elements.

The task owns only:

- Door;
- Window;
- OpeningFaceRole;
- OpeningFaceReference;
- structural validation for the new model values;
- mechanical architecture enforcement of the hosted-model boundary.

The task extends the existing production bim_model module.

It does not introduce a new first-party module.

## 4. Door Authoritative State

Door authoritative state is:

    struct Door {
        ElementId id;
        ElementId host_wall_id;
        double center_u;
        double width;
        double height;
    };

Meaning:

- id is the durable Door ElementId.
- host_wall_id is the durable ElementId of the intended StraightWall host.
- center_u is a physical scalar distance measured from the ordered wall start along the wall U axis.
- width is the opening extent along wall-local U.
- height is measured upward from the host wall base.
- wall thickness is inherited from the host and is not duplicated in Door state.
- no world-space placement is authoritative Door state.

## 5. Window Authoritative State

Window authoritative state is:

    struct Window {
        ElementId id;
        ElementId host_wall_id;
        double center_u;
        double width;
        double height;
        double sill_height;
    };

Meaning:

- id is the durable Window ElementId.
- host_wall_id is the durable ElementId of the intended StraightWall host.
- center_u follows the same host-local wall-axis convention as Door.
- width is the opening extent along wall-local U.
- height is the vertical opening extent.
- sill_height is measured upward from the host wall base.
- wall thickness is inherited from the host and is not duplicated.
- no world-space placement is authoritative Window state.

## 6. Structural Validation Boundary

P1-VS2-T001 validation remains deterministic, side-effect free and vendor-neutral.

It performs no:

- document lookup;
- host existence lookup;
- host element-kind lookup;
- dependency-graph lookup;
- persistence access;
- geometry generation;
- tolerance-based geometric qualification;
- opening-fit evaluation;
- opening-overlap evaluation.

Door validation order is:

1. id valid -> InvalidElementId
2. host_wall_id valid -> InvalidHostWallReference
3. id != host_wall_id -> ElementIdEqualsHostWallId
4. center_u finite -> NonFiniteHostCoordinate
5. width finite -> NonFiniteWidth
6. width > 0 -> NonPositiveWidth
7. height finite -> NonFiniteHeight
8. height > 0 -> NonPositiveHeight

Window validation uses the same first eight checks followed by:

9. sill_height finite -> NonFiniteSillHeight
10. sill_height > 0 -> NonPositiveSillHeight

Finite negative, zero and positive center_u values are structurally valid.

Whether the opening actually fits inside its host is runtime/document responsibility.

## 7. Opening Semantic Reference Contract

WallFaceRole remains unchanged.

No Door/Window role is added to WallFaceRole.

VS2 introduces:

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

OpeningFaceReference stores no raw topology identifier, face index, pointer, kernel handle or transient geometry ordinal.

Semantic meaning relative to the ordered host wall axis:

- JambStart = opening reveal toward wall start / minimum U.
- JambEnd = opening reveal toward wall end / maximum U.
- Head = upper horizontal opening reveal.
- Sill = lower horizontal Window opening reveal.

Door has no semantic Sill face because the Door opening reaches the wall base.

Structural validation cannot determine the element type behind opening_id.

Therefore a structurally well-formed Door + Sill reference is not rejected by model-only validation; later semantic/runtime resolution must fail closed.

## 8. Exact Implementation Footprint

When implementation is separately authorized, the candidate is restricted to exactly these ten paths:

1. src/model/include/bim/model/door.hpp
2. src/model/include/bim/model/window.hpp
3. src/model/include/bim/model/opening_face_reference.hpp
4. src/model/include/bim/model/validation.hpp
5. src/model/src/validation.cpp
6. tests/unit/unit_p1_vs2_t001_hosted_elements_domain.cpp
7. tests/unit/CMakeLists.txt
8. tools/architecture_checker.cmake
9. tests/architecture/CMakeLists.txt
10. tests/fixtures/p1_vs2_t001_bad_hosted_model_boundary/model/include/bim/model/bad_hosted_element.hpp

No other tracked path is authorized by the frozen footprint.

src/model/CMakeLists.txt is explicitly outside the implementation footprint.

The new Door, Window and OpeningFaceReference contracts are header-only value contracts.

## 9. Architecture Enforcement

P1-VS2-T001 introduces one minimum-delta mechanical boundary rule:

    R28 / HOSTED_MODEL_DOMAIN_BOUNDARY

The rule protects the P1-VS2-T001 model-domain surface from runtime, storage, UI and kernel coupling.

The hosted model contract may use:

- C++ standard-library facilities;
- bim/model/** contracts.

It must not acquire coupling to:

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

R28 requires:

- a positive real-tree architecture test;
- one controlled negative fixture;
- the negative fixture to be registered as WILL_FAIL TRUE.

Existing R1 and R7 protections remain unchanged.

## 10. Explicit Non-Goals

P1-VS2-T001 does not implement:

- document ownership of Door or Window;
- ElementId <-> NodeId mapping for hosted elements;
- dependency edges;
- dirty propagation;
- recompute;
- host existence validation;
- host type validation;
- wall-bound checks;
- opening overlap checks;
- rehost behavior;
- cascade deletion;
- commands;
- query APIs;
- journal integration;
- persistence schema v3;
- save/reopen;
- geometry cutters;
- OCCT Boolean operations;
- tessellation;
- viewport integration;
- desktop/UI;
- Door swing;
- Door leaf/frame/hardware;
- Window frame/glazing systems;
- families or types;
- materials or layers;
- arbitrary-profile openings.

## 11. Current Lifecycle

    Architecture contract       = APPROVED / FROZEN
    Baseline verification       = PASS / CLOSED
    Isolated task worktree      = CREATED / VERIFIED
    Implementation footprint    = FROZEN / 10 PATHS
    Governance materialization  = A6 ONLY
    Implementation              = NOT AUTHORIZED
    Claude                      = NOT AUTHORIZED
    Kimi                        = NOT AUTHORIZED
    Staging                     = NOT AUTHORIZED
    Commit                      = NOT AUTHORIZED
    Push                        = NOT AUTHORIZED
    Integration                 = NOT AUTHORIZED
    Cleanup                     = NOT AUTHORIZED
    ACR                         = NONE
