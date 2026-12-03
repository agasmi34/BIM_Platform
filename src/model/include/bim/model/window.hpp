#pragma once

#include "bim/model/element_id.hpp"

// P1-VS2-T001 Hosted Elements Domain Model - Window (Architecture Gate
// BIM-AG-P1-VS2-T001 section 4; Implementation Brief BIM-IB-P1-VS2-T001
// section 5).
//
// Authoritative state only, sharing the Door host-local placement convention:
// host_wall_id is the durable ElementId of the hosting wall, and center_u is a
// physical distance measured from the ordered wall start toward the wall end
// (any finite value is structurally valid). sill_height is measured upward from
// the host wall base.
//
// A Window persists no world placement, no wall thickness, no derived geometry
// and no runtime identity. All host and fit questions belong to later runtime
// tasks. Structural validity is checked by ValidateWindow() in validation.hpp.

namespace bim::model {

struct Window {
    ElementId id;
    ElementId host_wall_id;
    double center_u = 0.0;
    double width = 0.0;
    double height = 0.0;
    double sill_height = 0.0;

    friend constexpr bool operator==(const Window&, const Window&) noexcept = default;
};

} // namespace bim::model
