#pragma once

#include "bim/model/element_id.hpp"

// P1-VS2-T001 Hosted Elements Domain Model - Door (Architecture Gate
// BIM-AG-P1-VS2-T001 section 3; Implementation Brief BIM-IB-P1-VS2-T001
// section 4).
//
// Authoritative state only. host_wall_id is the durable ElementId of the
// hosting wall and is the semantic hosting data. center_u is measured along the
// host wall's ordered frame, from the wall start toward the wall end, as a
// physical distance in model units (never a normalized percentage); any finite
// value, negative, zero or positive, is structurally valid. width and height
// are the rough opening extents.
//
// A Door persists no world coordinates, no wall thickness, no derived opening
// geometry, no runtime node identity and no topology identity. Whether the host
// exists, whether it is a wall, and whether the opening fits it are runtime
// questions answered by later tasks, never by the model layer. Structural
// validity is checked by ValidateDoor() in validation.hpp.

namespace bim::model {

struct Door {
    ElementId id;
    ElementId host_wall_id;
    double center_u = 0.0;
    double width = 0.0;
    double height = 0.0;

    friend constexpr bool operator==(const Door&, const Door&) noexcept = default;
};

} // namespace bim::model
