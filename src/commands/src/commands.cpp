#include "bim/commands/commands.hpp"

#include <optional>

// P1-T003 Commands & Query Vertical Slice - implementation of bim::commands
// (Architecture Gate BIM-AG-P1-T003; Implementation Brief P1-T003-IB section 4).
//
// Every command is a stateless delegation to one bim::document mutation, which
// is already strongly atomic, followed by a total translation of the document's
// result into the command contract. This file owns no state, performs no
// identity generation and touches no module other than bim::document and the
// model values it carries. P1-VS2-T003 adds the four hosted-element commands
// (CreateDoor, ChangeDoor, CreateWindow, ChangeWindow) on the same pattern.

namespace bim::commands {

namespace {

using bim::document::DocumentResult;
using bim::document::DocumentResultCode;

[[nodiscard]] constexpr CommandResult Make(CommandResultCode code) noexcept {
    return CommandResult{.code = code, .validation = bim::model::ValidationCode::Ok};
}

// Total mapping of a document result onto the command contract. InvalidElement
// keeps the structural ValidationCode. The document's internal graph-rejection
// and re-host codes are implementation details that no command can legitimately
// provoke, so they surface as InternalFailure, as does any value outside the
// known set. The switch names every current DocumentResultCode enumerator, so a
// compiler's unhandled-enumerator diagnostics (-Wswitch) stay silent; the
// trailing return only covers a value outside the enumeration.
[[nodiscard]] constexpr CommandResult Translate(const DocumentResult& result) noexcept {
    switch (result.code) {
        case DocumentResultCode::Ok:
            return Make(CommandResultCode::Ok);
        case DocumentResultCode::InvalidElement:
            return CommandResult{.code = CommandResultCode::InvalidElement,
                                 .validation = result.validation};
        case DocumentResultCode::DuplicateElementId:
            return Make(CommandResultCode::DuplicateElementId);
        case DocumentResultCode::LevelNotFound:
            return Make(CommandResultCode::LevelNotFound);
        case DocumentResultCode::ElementNotFound:
            return Make(CommandResultCode::ElementNotFound);
        case DocumentResultCode::ElementKindMismatch:
            return Make(CommandResultCode::ElementKindMismatch);
        case DocumentResultCode::ElementHasDependents:
            return Make(CommandResultCode::ElementHasDependents);
        case DocumentResultCode::NodeIdExhausted:
            return Make(CommandResultCode::RuntimeCapacityExhausted);
        case DocumentResultCode::DerivedGeometryInvalid:
            return Make(CommandResultCode::DerivedGeometryInvalid);
        case DocumentResultCode::RecomputeFailed:
            return Make(CommandResultCode::RecomputeFailed);
        case DocumentResultCode::HostedOpeningOutOfBounds:
            return Make(CommandResultCode::HostedOpeningOutOfBounds);
        case DocumentResultCode::HostedOpeningConflict:
            return Make(CommandResultCode::HostedOpeningConflict);
        case DocumentResultCode::GraphRejected:
        case DocumentResultCode::RehostNotAllowed:
        case DocumentResultCode::InternalFailure:
            return Make(CommandResultCode::InternalFailure);
    }
    return Make(CommandResultCode::InternalFailure);
}

// Whether `id` names any committed element, whatever its kind. Used only to tell
// a wrong-kind target (ElementKindMismatch) from an absent one (ElementNotFound)
// after the type-specific lookup has already failed.
[[nodiscard]] bool NamesAnyElement(const bim::document::Document& document,
                                   const bim::model::ElementId& id) noexcept {
    return document.FindLevel(id).has_value() || document.FindStraightWall(id).has_value() ||
           document.FindDoor(id).has_value() || document.FindWindow(id).has_value();
}

} // namespace

CommandResult CreateLevel(bim::document::Document& document,
                          const bim::model::Level& level) noexcept {
    return Translate(document.AddLevel(level));
}

CommandResult ChangeLevelElevation(bim::document::Document& document,
                                   const bim::model::ElementId& level_id,
                                   double elevation) noexcept {
    return Translate(document.UpdateLevelElevation(level_id, elevation));
}

CommandResult CreateStraightWall(bim::document::Document& document,
                                 const bim::model::StraightWall& wall) noexcept {
    return Translate(document.AddStraightWall(wall));
}

CommandResult ChangeStraightWallGeometry(bim::document::Document& document,
                                         const bim::model::ElementId& wall_id,
                                         const bim::model::Point2D& start,
                                         const bim::model::Point2D& end, double thickness,
                                         double base_offset, double height) noexcept {
    const std::optional<bim::model::StraightWall> existing = document.FindStraightWall(wall_id);
    if (!existing.has_value()) {
        // The id names no wall: it is another element kind (a Level, Door or
        // Window) or nothing at all.
        return Make(NamesAnyElement(document, wall_id) ? CommandResultCode::ElementKindMismatch
                                                       : CommandResultCode::ElementNotFound);
    }

    // Start from the committed wall so its id and hosting Level are carried over
    // unchanged; only the five geometry values are replaced.
    bim::model::StraightWall changed = *existing;
    changed.start = start;
    changed.end = end;
    changed.thickness = thickness;
    changed.base_offset = base_offset;
    changed.height = height;
    return Translate(document.UpdateStraightWall(changed));
}

CommandResult DeleteElement(bim::document::Document& document,
                            const bim::model::ElementId& id) noexcept {
    return Translate(document.DeleteElement(id));
}

CommandResult CreateDoor(bim::document::Document& document, const bim::model::Door& door) noexcept {
    return Translate(document.AddDoor(door));
}

CommandResult ChangeDoor(bim::document::Document& document, const bim::model::ElementId& door_id,
                         double center_u, double width, double height) noexcept {
    const std::optional<bim::model::Door> existing = document.FindDoor(door_id);
    if (!existing.has_value()) {
        // The id names no Door: it is another element kind or nothing at all.
        return Make(NamesAnyElement(document, door_id) ? CommandResultCode::ElementKindMismatch
                                                       : CommandResultCode::ElementNotFound);
    }

    // Start from the committed Door so its id and host wall are carried over
    // unchanged; only the three defining values are replaced.
    bim::model::Door changed = *existing;
    changed.center_u = center_u;
    changed.width = width;
    changed.height = height;
    return Translate(document.UpdateDoor(changed));
}

CommandResult CreateWindow(bim::document::Document& document,
                           const bim::model::Window& window) noexcept {
    return Translate(document.AddWindow(window));
}

CommandResult ChangeWindow(bim::document::Document& document,
                           const bim::model::ElementId& window_id, double center_u, double width,
                           double height, double sill_height) noexcept {
    const std::optional<bim::model::Window> existing = document.FindWindow(window_id);
    if (!existing.has_value()) {
        // The id names no Window: it is another element kind or nothing at all.
        return Make(NamesAnyElement(document, window_id) ? CommandResultCode::ElementKindMismatch
                                                         : CommandResultCode::ElementNotFound);
    }

    // Start from the committed Window so its id and host wall are carried over
    // unchanged; only the four defining values are replaced.
    bim::model::Window changed = *existing;
    changed.center_u = center_u;
    changed.width = width;
    changed.height = height;
    changed.sill_height = sill_height;
    return Translate(document.UpdateWindow(changed));
}

} // namespace bim::commands
