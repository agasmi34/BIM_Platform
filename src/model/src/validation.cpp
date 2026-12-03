#include "bim/model/validation.hpp"

#include <cmath>

// P1-T001 Core BIM Identity & Domain Model - structural validation
// (Implementation Brief BIM-TASK-P1-T001-CLAUDE v1.0 section 13), extended by
// P1-VS2-T001 for hosted elements (Door, Window, OpeningFaceReference).
// Structural checks only: no lookup, no geometry, and no epsilon anywhere.

namespace bim::model {

namespace {

[[nodiscard]] ValidationResult Fail(ValidationCode code) noexcept {
    return ValidationResult{code};
}

// The eight rules Door and Window share (P1-VS2-T001), in their frozen order.
// Returns the first violated rule, or Ok.
[[nodiscard]] ValidationResult ValidateHostedCommon(const ElementId& id,
                                                    const ElementId& host_wall_id, double center_u,
                                                    double width, double height) noexcept {
    if (!IsValid(id)) {
        return Fail(ValidationCode::InvalidElementId);
    }
    if (!IsValid(host_wall_id)) {
        return Fail(ValidationCode::InvalidHostWallReference);
    }
    if (id == host_wall_id) {
        return Fail(ValidationCode::ElementIdEqualsHostWallId);
    }
    // Any finite center_u is structurally valid: negative, zero and positive.
    if (!std::isfinite(center_u)) {
        return Fail(ValidationCode::NonFiniteHostCoordinate);
    }
    if (!std::isfinite(width)) {
        return Fail(ValidationCode::NonFiniteWidth);
    }
    if (!(width > 0.0)) {
        return Fail(ValidationCode::NonPositiveWidth);
    }
    if (!std::isfinite(height)) {
        return Fail(ValidationCode::NonFiniteHeight);
    }
    if (!(height > 0.0)) {
        return Fail(ValidationCode::NonPositiveHeight);
    }
    return ValidationResult{};
}

} // namespace

const char* ToString(ValidationCode code) noexcept {
    switch (code) {
        case ValidationCode::Ok:
            return "Ok";
        case ValidationCode::InvalidElementId:
            return "InvalidElementId";
        case ValidationCode::InvalidLevelReference:
            return "InvalidLevelReference";
        case ValidationCode::WallIdEqualsLevelId:
            return "WallIdEqualsLevelId";
        case ValidationCode::NonFiniteElevation:
            return "NonFiniteElevation";
        case ValidationCode::NonFiniteCoordinate:
            return "NonFiniteCoordinate";
        case ValidationCode::CoincidentEndpoints:
            return "CoincidentEndpoints";
        case ValidationCode::NonFiniteThickness:
            return "NonFiniteThickness";
        case ValidationCode::NonPositiveThickness:
            return "NonPositiveThickness";
        case ValidationCode::NonFiniteHeight:
            return "NonFiniteHeight";
        case ValidationCode::NonPositiveHeight:
            return "NonPositiveHeight";
        case ValidationCode::NonFiniteBaseOffset:
            return "NonFiniteBaseOffset";
        case ValidationCode::InvalidWallFaceRole:
            return "InvalidWallFaceRole";
        case ValidationCode::InvalidHostWallReference:
            return "InvalidHostWallReference";
        case ValidationCode::ElementIdEqualsHostWallId:
            return "ElementIdEqualsHostWallId";
        case ValidationCode::NonFiniteHostCoordinate:
            return "NonFiniteHostCoordinate";
        case ValidationCode::NonFiniteWidth:
            return "NonFiniteWidth";
        case ValidationCode::NonPositiveWidth:
            return "NonPositiveWidth";
        case ValidationCode::NonFiniteSillHeight:
            return "NonFiniteSillHeight";
        case ValidationCode::NonPositiveSillHeight:
            return "NonPositiveSillHeight";
        case ValidationCode::InvalidOpeningFaceRole:
            return "InvalidOpeningFaceRole";
    }
    return "Unknown";
}

ValidationResult ValidateElementId(const ElementId& id) noexcept {
    if (!IsValid(id)) {
        return Fail(ValidationCode::InvalidElementId);
    }
    return ValidationResult{};
}

ValidationResult ValidateLevel(const Level& level) noexcept {
    if (!IsValid(level.id)) {
        return Fail(ValidationCode::InvalidElementId);
    }
    if (!std::isfinite(level.elevation)) {
        return Fail(ValidationCode::NonFiniteElevation);
    }
    return ValidationResult{};
}

ValidationResult ValidateStraightWall(const StraightWall& wall) noexcept {
    if (!IsValid(wall.id)) {
        return Fail(ValidationCode::InvalidElementId);
    }
    if (!IsValid(wall.level_id)) {
        return Fail(ValidationCode::InvalidLevelReference);
    }
    if (wall.id == wall.level_id) {
        return Fail(ValidationCode::WallIdEqualsLevelId);
    }
    if (!std::isfinite(wall.start.x) || !std::isfinite(wall.start.y) || !std::isfinite(wall.end.x) ||
        !std::isfinite(wall.end.y)) {
        return Fail(ValidationCode::NonFiniteCoordinate);
    }
    // Exact comparison on purpose: the coordinates are known finite here, and
    // no tolerance is authorized, so only coordinates that compare exactly
    // equal (which includes +0.0 versus -0.0) count as coincident.
    if (wall.start == wall.end) {
        return Fail(ValidationCode::CoincidentEndpoints);
    }
    if (!std::isfinite(wall.thickness)) {
        return Fail(ValidationCode::NonFiniteThickness);
    }
    if (!(wall.thickness > 0.0)) {
        return Fail(ValidationCode::NonPositiveThickness);
    }
    if (!std::isfinite(wall.height)) {
        return Fail(ValidationCode::NonFiniteHeight);
    }
    if (!(wall.height > 0.0)) {
        return Fail(ValidationCode::NonPositiveHeight);
    }
    if (!std::isfinite(wall.base_offset)) {
        return Fail(ValidationCode::NonFiniteBaseOffset);
    }
    return ValidationResult{};
}

ValidationResult ValidateWallFaceReference(const WallFaceReference& reference) noexcept {
    if (!IsValid(reference.wall_id)) {
        return Fail(ValidationCode::InvalidElementId);
    }
    if (!IsValidWallFaceRole(reference.role)) {
        return Fail(ValidationCode::InvalidWallFaceRole);
    }
    return ValidationResult{};
}

ValidationResult ValidateDoor(const Door& door) noexcept {
    return ValidateHostedCommon(door.id, door.host_wall_id, door.center_u, door.width,
                                door.height);
}

ValidationResult ValidateWindow(const Window& window) noexcept {
    const ValidationResult common = ValidateHostedCommon(window.id, window.host_wall_id,
                                                         window.center_u, window.width,
                                                         window.height);
    if (!common.ok()) {
        return common;
    }
    if (!std::isfinite(window.sill_height)) {
        return Fail(ValidationCode::NonFiniteSillHeight);
    }
    if (!(window.sill_height > 0.0)) {
        return Fail(ValidationCode::NonPositiveSillHeight);
    }
    return ValidationResult{};
}

ValidationResult ValidateOpeningFaceReference(const OpeningFaceReference& reference) noexcept {
    if (!IsValid(reference.opening_id)) {
        return Fail(ValidationCode::InvalidElementId);
    }
    if (!IsValidOpeningFaceRole(reference.role)) {
        return Fail(ValidationCode::InvalidOpeningFaceRole);
    }
    return ValidationResult{};
}

} // namespace bim::model
