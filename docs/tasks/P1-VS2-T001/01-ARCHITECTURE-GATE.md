# BIM Platform - P1-VS2-T001 Architecture Gate

**Document ID:** BIM-AG-P1-VS2-T001  
**Version:** 1.0  
**Task:** P1-VS2-T001 - Hosted Elements Domain Model  
**Architecture Authority:** Product Authority + ChatGPT  
**Product Authority Decision:** APPROVED  
**Architecture Status:** FROZEN / APPROVED  
**Implementation Status:** NOT AUTHORIZED  
**ACR:** NONE

## 1. Baseline

    HEAD = d7e0dae8b7ce6cf6394981376aabc36061ccc2ab
    TREE = d215c634ea70f08684c753b7cee0d422b6349902

No dependency-baseline or toolchain modification is authorized.

## 2. Module Ownership

P1-VS2-T001 belongs to:

    bim_model
    bim::model
    src/model/**

No new first-party module is introduced.

The model layer remains kernel-neutral, persistence-neutral, runtime-neutral and UI-neutral.

## 3. Door Contract

Frozen authoritative state:

    struct Door {
        ElementId id;
        ElementId host_wall_id;
        double center_u;
        double width;
        double height;
    };

host_wall_id is authoritative semantic hosting data.

center_u is measured from the ordered StraightWall start toward end along wall-local U.

center_u is a physical distance, not a normalized percentage.

Door does not persist:

- world coordinates;
- wall thickness;
- derived opening geometry;
- runtime node identity;
- topology identity.

## 4. Window Contract

Frozen authoritative state:

    struct Window {
        ElementId id;
        ElementId host_wall_id;
        double center_u;
        double width;
        double height;
        double sill_height;
    };

Window shares the Door host-local placement convention.

sill_height is measured upward from the host wall base.

Window does not persist world placement, wall thickness, derived geometry or runtime identity.

## 5. Structural Validation Contract

Validation is model-only.

### Door

Checks occur in this exact order:

1. id valid
2. host_wall_id valid
3. id != host_wall_id
4. center_u finite
5. width finite
6. width > 0
7. height finite
8. height > 0

Codes:

- InvalidElementId
- InvalidHostWallReference
- ElementIdEqualsHostWallId
- NonFiniteHostCoordinate
- NonFiniteWidth
- NonPositiveWidth
- NonFiniteHeight
- NonPositiveHeight

### Window

Window applies the same first eight checks, then:

9. sill_height finite
10. sill_height > 0

Additional codes:

- NonFiniteSillHeight
- NonPositiveSillHeight

Existing ValidationCode meanings remain unchanged.

Existing NonFiniteHeight and NonPositiveHeight are reused.

No hidden geometric epsilon is authorized.

Finite negative, zero and positive center_u values are structurally valid.

## 6. Structural versus Runtime Validation

The model layer must not answer questions requiring live document state.

Therefore P1-VS2-T001 does not determine:

- whether host_wall_id exists;
- whether host_wall_id identifies a StraightWall;
- wall length;
- wall height;
- whether an opening fits the wall;
- whether an opening touches an end;
- whether two openings touch;
- whether two openings overlap;
- whether a later wall edit invalidates an opening.

Those rules belong to P1-VS2-T002 runtime/document coordination.

## 7. OpeningFaceRole

Frozen enum:

    enum class OpeningFaceRole : std::uint8_t {
        JambStart,
        JambEnd,
        Head,
        Sill,
    };

Exactly these four named values are valid.

Enumeration order is not persistent identity.

No fifth role is authorized by P1-VS2-T001.

## 8. OpeningFaceReference

Frozen reference shape:

    struct OpeningFaceReference {
        ElementId opening_id;
        OpeningFaceRole role;
    };

Structural validity requires:

- opening_id is a valid non-zero ElementId;
- role is one of the four named OpeningFaceRole values.

Required new validation code:

    InvalidOpeningFaceRole

The reference must contain no:

- raw face index;
- topology traversal ordinal;
- memory pointer;
- kernel handle;
- kernel-native identity;
- transient geometry identifier.

## 9. Opening Face Semantics

Using the ordered host-wall frame:

    U = normalize(end - start)
    W = +Z

JambStart:

    u = center_u - width / 2

It is the reveal toward the ordered wall start.

JambEnd:

    u = center_u + width / 2

It is the reveal toward the ordered wall end.

Door Head:

    z = wall_base + door.height

Window Head:

    z = wall_base + window.sill_height + window.height

Window Sill:

    z = wall_base + window.sill_height

Door intentionally has no semantic Sill face.

Because structural model validation does not inspect document element types, Door + Sill is not rejected structurally solely from an OpeningFaceReference value.

Later semantic resolution must fail closed for that combination.

## 10. Existing Wall Contract Protection

The existing WallFaceRole remains exactly:

- Bottom
- Top
- Start
- End
- SideA
- SideB

P1-VS2-T001 must not add Door/Window roles to WallFaceRole.

Existing WallFaceReference semantics remain unchanged.

Existing P0-T008 historical spike contracts remain distinct and unchanged.

## 11. Validation API

The production public API must provide behavior equivalent to:

    ValidationResult ValidateDoor(const Door&) noexcept;
    ValidationResult ValidateWindow(const Window&) noexcept;
    bool IsValidOpeningFaceRole(OpeningFaceRole) noexcept;
    ValidationResult ValidateOpeningFaceReference(
        const OpeningFaceReference&) noexcept;

Exact formatting may follow repository style, but semantic behavior and validation ordering are frozen.

## 12. Implementation Footprint

Implementation, when separately authorized, is restricted to exactly:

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

src/model/CMakeLists.txt must not be modified for this task.

No additional implementation path is authorized without Architecture Authority review.

## 13. Architecture Rule R28

P1-VS2-T001 adds:

    R28 / HOSTED_MODEL_DOMAIN_BOUNDARY

Purpose:

Mechanically prove that the hosted model-domain contract remains isolated from runtime, storage, geometry-kernel and UI layers.

The rule must cover the P1-VS2-T001 hosted-domain surface and reject prohibited first-party or third-party coupling.

Permitted dependency vocabulary is limited to standard-library facilities and bim/model contracts required by the frozen model types.

Forbidden coupling includes:

- document
- dependency_graph
- commands
- query
- transactions
- persistence
- geometry_occt
- viewport
- desktop
- Qt
- bgfx
- SQLite
- ODA
- IfcOpenShell

The implementation must include:

1. positive real-tree architecture registration;
2. controlled bad fixture;
3. negative fixture registration with WILL_FAIL TRUE.

The architecture checker must not be weakened.

Existing R1 and R7 remain active and unchanged in meaning.

## 14. Testing Contract

The unit proof must cover at minimum:

- valid Door;
- valid Window;
- zero Door id;
- zero Window id;
- zero host id;
- element id equal to host id;
- finite center_u acceptance;
- negative center_u acceptance;
- zero center_u acceptance;
- positive center_u acceptance;
- NaN/Inf center_u rejection;
- finite positive width acceptance;
- zero/negative width rejection;
- non-finite width rejection;
- finite positive height acceptance;
- zero/negative height rejection;
- non-finite height rejection;
- Window positive sill_height acceptance;
- zero/negative sill_height rejection;
- non-finite sill_height rejection;
- exact validation ordering;
- exactly four valid OpeningFaceRole values;
- invalid casted OpeningFaceRole rejection;
- zero OpeningFaceReference owner rejection;
- valid OpeningFaceReference acceptance;
- deterministic side-effect-free validation;
- unchanged Level validation;
- unchanged StraightWall validation;
- unchanged six-value WallFaceRole contract.

All relevant existing regression and architecture tests must remain green.

## 15. Explicit Non-Goals

P1-VS2-T001 does not own:

- document runtime;
- dependency graph integration;
- NodeId allocation;
- hosted recompute;
- wall regeneration;
- host existence validation;
- host type validation;
- wall extent validation;
- opening overlap detection;
- commands;
- query;
- transactions or journal;
- persistence;
- schema v3;
- geometry generation;
- Boolean cuts;
- OCCT;
- tessellation;
- viewport;
- desktop;
- rehosting;
- cascade deletion;
- family/type systems;
- materials;
- arbitrary opening profiles.

## 16. Stop Conditions

Implementation must STOP and return to Architecture Authority if it appears to require:

- a new first-party module;
- a new third-party dependency;
- ElementId changes;
- WallFaceRole changes;
- P0-T008 contract changes;
- world-space Door/Window authoritative placement;
- runtime/document lookup in model validation;
- tolerance-based validation in P1-VS2-T001;
- modification of src/model/CMakeLists.txt;
- a path outside the frozen ten-path footprint;
- dependency_graph coupling in model;
- document coupling in model;
- persistence coupling in model;
- raw kernel identity;
- architecture-checker weakening;
- a first-party dependency cycle;
- toolchain changes.

Do not silently work around a stop condition.

## 17. Lifecycle

    Architecture = APPROVED / FROZEN
    ACR          = NONE

    Implementation = NOT AUTHORIZED
    Claude         = NOT AUTHORIZED
    Kimi           = NOT AUTHORIZED
    Commit         = NOT AUTHORIZED
    Push           = NOT AUTHORIZED

This Architecture Gate does not authorize production implementation.
