#pragma once

#include "bim/model/element_id.hpp"

#include <cstdint>

// P1-VS2-T001 Hosted Elements Domain Model - opening semantic face roles and
// reference (Architecture Gate BIM-AG-P1-VS2-T001 sections 7-9; Implementation
// Brief BIM-IB-P1-VS2-T001 section 6).
//
// These are production Phase-1 types. They are deliberately separate from
// WallFaceRole (the six wall roles stay exactly as they are) and from the
// historical Phase-0 spike contract in persistent_face_reference.hpp.
//
// Frozen meaning of the four roles, in the ordered host-wall frame
// (U = normalize(end - start), W = +Z):
//
//     JambStart = reveal toward the wall start, u = center_u - width / 2
//     JambEnd   = reveal toward the wall end,   u = center_u + width / 2
//     Head      = upper horizontal reveal
//                   Door:   z = wall_base + height
//                   Window: z = wall_base + sill_height + height
//     Sill      = lower horizontal Window reveal, z = wall_base + sill_height
//
// A Door has no semantic Sill face. The model layer cannot tell what kind of
// element an ElementId names, so a Door + Sill reference is NOT rejected by the
// structural validation here; later runtime resolution must fail closed.
//
// Enumeration order is never identity, and no fifth role is authorized. A
// reference holds only a durable opening ElementId and a role: no raw face
// index, topology ordinal, pointer, kernel handle or transient geometry
// identifier.

namespace bim::model {

enum class OpeningFaceRole : std::uint8_t {
    JambStart,
    JambEnd,
    Head,
    Sill,
};

// True only for one of the four named enumerators. A value obtained by casting
// an out-of-range integer is not a valid role.
[[nodiscard]] constexpr bool IsValidOpeningFaceRole(OpeningFaceRole role) noexcept {
    switch (role) {
        case OpeningFaceRole::JambStart:
        case OpeningFaceRole::JambEnd:
        case OpeningFaceRole::Head:
        case OpeningFaceRole::Sill:
            return true;
    }
    return false;
}

struct OpeningFaceReference {
    ElementId opening_id;
    OpeningFaceRole role = OpeningFaceRole::JambStart;

    friend constexpr bool operator==(const OpeningFaceReference&,
                                     const OpeningFaceReference&) noexcept = default;
};

} // namespace bim::model
