// P1-VS2-T001 Hosted Elements Domain Model - structural proof (Architecture
// Gate BIM-AG-P1-VS2-T001 section 14; Implementation Brief BIM-IB-P1-VS2-T001
// section 14). Links bim::model only. Validation is structural: no host lookup,
// no fit test, no geometry and no hidden epsilon.

#include "bim/model/door.hpp"
#include "bim/model/element_id.hpp"
#include "bim/model/level.hpp"
#include "bim/model/opening_face_reference.hpp"
#include "bim/model/straight_wall.hpp"
#include "bim/model/validation.hpp"
#include "bim/model/wall_face_reference.hpp"
#include "bim/model/window.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <type_traits>
#include <vector>

using bim::model::Door;
using bim::model::ElementId;
using bim::model::IsValidOpeningFaceRole;
using bim::model::IsValidWallFaceRole;
using bim::model::Level;
using bim::model::OpeningFaceReference;
using bim::model::OpeningFaceRole;
using bim::model::Point2D;
using bim::model::StraightWall;
using bim::model::ToString;
using bim::model::ValidateDoor;
using bim::model::ValidateLevel;
using bim::model::ValidateOpeningFaceReference;
using bim::model::ValidateStraightWall;
using bim::model::ValidateWindow;
using bim::model::ValidationCode;
using bim::model::ValidationResult;
using bim::model::WallFaceReference;
using bim::model::WallFaceRole;
using bim::model::Window;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPosInf = std::numeric_limits<double>::infinity();
constexpr double kNegInf = -std::numeric_limits<double>::infinity();
constexpr double kTiny = std::numeric_limits<double>::denorm_min();
constexpr double kMax = std::numeric_limits<double>::max();

ElementId IdWithLastByte(std::uint8_t value) {
    ElementId id;
    id.bytes[15] = value;
    return id;
}

ElementId OpeningId() {
    return IdWithLastByte(0x10);
}
ElementId HostId() {
    return IdWithLastByte(0x20);
}

Door ValidDoor() {
    return Door{OpeningId(), HostId(), 2.5, 0.9, 2.1};
}

Window ValidWindow() {
    return Window{OpeningId(), HostId(), 3.0, 1.2, 1.1, 0.9};
}

// Bit-exact comparison, so a NaN field compares equal to itself.
bool SameBits(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

bool SameBits(const Door& a, const Door& b) {
    return a.id == b.id && a.host_wall_id == b.host_wall_id && SameBits(a.center_u, b.center_u) &&
           SameBits(a.width, b.width) && SameBits(a.height, b.height);
}

bool SameBits(const Window& a, const Window& b) {
    return a.id == b.id && a.host_wall_id == b.host_wall_id && SameBits(a.center_u, b.center_u) &&
           SameBits(a.width, b.width) && SameBits(a.height, b.height) &&
           SameBits(a.sill_height, b.sill_height);
}

void RequireCode(const ValidationResult& result, ValidationCode expected) {
    REQUIRE(result.code == expected);
    REQUIRE(result.ok() == (expected == ValidationCode::Ok));
}

constexpr std::uint8_t U(ValidationCode code) {
    return static_cast<std::uint8_t>(code);
}

} // namespace

// ---- frozen enumeration shapes ------------------------------------------------

TEST_CASE("existing ValidationCode values are unchanged and the new codes are appended",
          "[p1_vs2_t001][validation_code]") {
    // Existing codes keep their order and numeric value (P1-T001).
    static_assert(U(ValidationCode::Ok) == 0);
    static_assert(U(ValidationCode::InvalidElementId) == 1);
    static_assert(U(ValidationCode::InvalidLevelReference) == 2);
    static_assert(U(ValidationCode::WallIdEqualsLevelId) == 3);
    static_assert(U(ValidationCode::NonFiniteElevation) == 4);
    static_assert(U(ValidationCode::NonFiniteCoordinate) == 5);
    static_assert(U(ValidationCode::CoincidentEndpoints) == 6);
    static_assert(U(ValidationCode::NonFiniteThickness) == 7);
    static_assert(U(ValidationCode::NonPositiveThickness) == 8);
    static_assert(U(ValidationCode::NonFiniteHeight) == 9);
    static_assert(U(ValidationCode::NonPositiveHeight) == 10);
    static_assert(U(ValidationCode::NonFiniteBaseOffset) == 11);
    static_assert(U(ValidationCode::InvalidWallFaceRole) == 12);
    // Exactly the eight new codes follow, in the frozen order.
    static_assert(U(ValidationCode::InvalidHostWallReference) == 13);
    static_assert(U(ValidationCode::ElementIdEqualsHostWallId) == 14);
    static_assert(U(ValidationCode::NonFiniteHostCoordinate) == 15);
    static_assert(U(ValidationCode::NonFiniteWidth) == 16);
    static_assert(U(ValidationCode::NonPositiveWidth) == 17);
    static_assert(U(ValidationCode::NonFiniteSillHeight) == 18);
    static_assert(U(ValidationCode::NonPositiveSillHeight) == 19);
    static_assert(U(ValidationCode::InvalidOpeningFaceRole) == 20);
    SUCCEED();
}

TEST_CASE("ToString names every new code and keeps the existing behavior",
          "[p1_vs2_t001][validation_code]") {
    CHECK(std::string_view(ToString(ValidationCode::InvalidHostWallReference)) ==
          "InvalidHostWallReference");
    CHECK(std::string_view(ToString(ValidationCode::ElementIdEqualsHostWallId)) ==
          "ElementIdEqualsHostWallId");
    CHECK(std::string_view(ToString(ValidationCode::NonFiniteHostCoordinate)) ==
          "NonFiniteHostCoordinate");
    CHECK(std::string_view(ToString(ValidationCode::NonFiniteWidth)) == "NonFiniteWidth");
    CHECK(std::string_view(ToString(ValidationCode::NonPositiveWidth)) == "NonPositiveWidth");
    CHECK(std::string_view(ToString(ValidationCode::NonFiniteSillHeight)) ==
          "NonFiniteSillHeight");
    CHECK(std::string_view(ToString(ValidationCode::NonPositiveSillHeight)) ==
          "NonPositiveSillHeight");
    CHECK(std::string_view(ToString(ValidationCode::InvalidOpeningFaceRole)) ==
          "InvalidOpeningFaceRole");

    // Existing names are untouched.
    CHECK(std::string_view(ToString(ValidationCode::Ok)) == "Ok");
    CHECK(std::string_view(ToString(ValidationCode::InvalidElementId)) == "InvalidElementId");
    CHECK(std::string_view(ToString(ValidationCode::NonFiniteHeight)) == "NonFiniteHeight");
    CHECK(std::string_view(ToString(ValidationCode::NonPositiveHeight)) == "NonPositiveHeight");
    CHECK(std::string_view(ToString(ValidationCode::InvalidWallFaceRole)) ==
          "InvalidWallFaceRole");

    // Out-of-range values still yield "Unknown", including the first value
    // past the last new code.
    CHECK(std::string_view(ToString(static_cast<ValidationCode>(21))) == "Unknown");
    CHECK(std::string_view(ToString(static_cast<ValidationCode>(200))) == "Unknown");
    CHECK(std::string_view(ToString(static_cast<ValidationCode>(255))) == "Unknown");

    // Every name is distinct and non-empty.
    std::vector<std::string_view> names;
    for (std::uint8_t value = 0; value <= 20; ++value) {
        names.emplace_back(ToString(static_cast<ValidationCode>(value)));
        CHECK_FALSE(names.back().empty());
        CHECK(names.back() != "Unknown");
    }
    for (std::size_t i = 0; i < names.size(); ++i) {
        for (std::size_t j = i + 1; j < names.size(); ++j) {
            CHECK(names[i] != names[j]);
        }
    }
}

TEST_CASE("OpeningFaceRole has exactly the four named values", "[p1_vs2_t001][role]") {
    static_assert(std::is_same_v<std::underlying_type_t<OpeningFaceRole>, std::uint8_t>);
    static_assert(static_cast<std::uint8_t>(OpeningFaceRole::JambStart) == 0);
    static_assert(static_cast<std::uint8_t>(OpeningFaceRole::JambEnd) == 1);
    static_assert(static_cast<std::uint8_t>(OpeningFaceRole::Head) == 2);
    static_assert(static_cast<std::uint8_t>(OpeningFaceRole::Sill) == 3);
    static_assert(!std::is_same_v<OpeningFaceRole, WallFaceRole>);

    constexpr std::array<OpeningFaceRole, 4> kRoles{OpeningFaceRole::JambStart,
                                                    OpeningFaceRole::JambEnd, OpeningFaceRole::Head,
                                                    OpeningFaceRole::Sill};
    for (const OpeningFaceRole role : kRoles) {
        CHECK(IsValidOpeningFaceRole(role));
    }

    // Everything else a uint8_t can hold is not a role, which is also what proves
    // that no fifth role exists.
    std::size_t valid_count = 0;
    for (unsigned value = 0; value <= 255; ++value) {
        if (IsValidOpeningFaceRole(static_cast<OpeningFaceRole>(value))) {
            ++valid_count;
        }
    }
    CHECK(valid_count == 4);
    CHECK_FALSE(IsValidOpeningFaceRole(static_cast<OpeningFaceRole>(4)));
    CHECK_FALSE(IsValidOpeningFaceRole(static_cast<OpeningFaceRole>(5)));
    CHECK_FALSE(IsValidOpeningFaceRole(static_cast<OpeningFaceRole>(255)));

    // Distinct constexpr results.
    static_assert(IsValidOpeningFaceRole(OpeningFaceRole::Sill));
    static_assert(!IsValidOpeningFaceRole(static_cast<OpeningFaceRole>(4)));
}

TEST_CASE("WallFaceRole remains exactly the six semantic wall roles",
          "[p1_vs2_t001][wall_regression]") {
    static_assert(static_cast<std::uint8_t>(WallFaceRole::Bottom) == 0);
    static_assert(static_cast<std::uint8_t>(WallFaceRole::Top) == 1);
    static_assert(static_cast<std::uint8_t>(WallFaceRole::Start) == 2);
    static_assert(static_cast<std::uint8_t>(WallFaceRole::End) == 3);
    static_assert(static_cast<std::uint8_t>(WallFaceRole::SideA) == 4);
    static_assert(static_cast<std::uint8_t>(WallFaceRole::SideB) == 5);

    std::size_t valid_count = 0;
    for (unsigned value = 0; value <= 255; ++value) {
        if (IsValidWallFaceRole(static_cast<WallFaceRole>(value))) {
            ++valid_count;
        }
    }
    CHECK(valid_count == 6);
    CHECK_FALSE(IsValidWallFaceRole(static_cast<WallFaceRole>(6)));

    // The wall reference semantics are unchanged and independent of the opening
    // reference.
    const WallFaceReference wall_ref{HostId(), WallFaceRole::SideB};
    RequireCode(bim::model::ValidateWallFaceReference(wall_ref), ValidationCode::Ok);
    RequireCode(bim::model::ValidateWallFaceReference(
                    WallFaceReference{ElementId{}, WallFaceRole::Top}),
                ValidationCode::InvalidElementId);
    RequireCode(bim::model::ValidateWallFaceReference(
                    WallFaceReference{HostId(), static_cast<WallFaceRole>(6)}),
                ValidationCode::InvalidWallFaceRole);
}

// ---- Door -----------------------------------------------------------------------

TEST_CASE("a Door holds exactly its five authoritative fields", "[p1_vs2_t001][door]") {
    const Door door = ValidDoor();
    const auto& [id, host, center_u, width, height] = door; // exactly five members
    CHECK(id == OpeningId());
    CHECK(host == HostId());
    CHECK(center_u == 2.5);
    CHECK(width == 0.9);
    CHECK(height == 2.1);

    // Value semantics.
    const Door copy = door;
    CHECK(copy == door);
    Door changed = door;
    changed.center_u = 2.6;
    CHECK_FALSE(changed == door);
    static_assert(std::is_nothrow_copy_constructible_v<Door>);
    static_assert(std::is_trivially_copyable_v<Door>);
}

TEST_CASE("a valid Door passes", "[p1_vs2_t001][door]") {
    RequireCode(ValidateDoor(ValidDoor()), ValidationCode::Ok);
    static_assert(noexcept(ValidateDoor(Door{})));
}

TEST_CASE("Door identity rules", "[p1_vs2_t001][door]") {
    SECTION("a zero Door id is InvalidElementId") {
        Door door = ValidDoor();
        door.id = ElementId{};
        RequireCode(ValidateDoor(door), ValidationCode::InvalidElementId);
    }
    SECTION("a zero host id is InvalidHostWallReference") {
        Door door = ValidDoor();
        door.host_wall_id = ElementId{};
        RequireCode(ValidateDoor(door), ValidationCode::InvalidHostWallReference);
    }
    SECTION("an id equal to the host id is ElementIdEqualsHostWallId") {
        Door door = ValidDoor();
        door.host_wall_id = door.id;
        RequireCode(ValidateDoor(door), ValidationCode::ElementIdEqualsHostWallId);
    }
    SECTION("ids that differ in one byte are different ids") {
        Door door = ValidDoor();
        door.host_wall_id = door.id;
        door.host_wall_id.bytes[0] = 0x01;
        RequireCode(ValidateDoor(door), ValidationCode::Ok);
    }
    SECTION("a default Door fails on its id first") {
        RequireCode(ValidateDoor(Door{}), ValidationCode::InvalidElementId);
    }
}

TEST_CASE("Door center_u accepts every finite value and rejects non-finite ones",
          "[p1_vs2_t001][door]") {
    for (const double center_u : {-1.0e9, -2.5, -kTiny, -0.0, 0.0, kTiny, 0.001, 1.0, 1.0e9,
                                  kMax, -kMax}) {
        CAPTURE(center_u);
        Door door = ValidDoor();
        door.center_u = center_u;
        RequireCode(ValidateDoor(door), ValidationCode::Ok);
    }
    for (const double center_u : {kNaN, kPosInf, kNegInf}) {
        CAPTURE(center_u);
        Door door = ValidDoor();
        door.center_u = center_u;
        RequireCode(ValidateDoor(door), ValidationCode::NonFiniteHostCoordinate);
    }
}

TEST_CASE("Door width rules", "[p1_vs2_t001][door]") {
    for (const double width : {kTiny, 1.0e-12, 0.9, 1.0e9, kMax}) {
        CAPTURE(width);
        Door door = ValidDoor();
        door.width = width;
        RequireCode(ValidateDoor(door), ValidationCode::Ok); // no hidden epsilon
    }
    for (const double width : {kNaN, kPosInf, kNegInf}) {
        CAPTURE(width);
        Door door = ValidDoor();
        door.width = width;
        RequireCode(ValidateDoor(door), ValidationCode::NonFiniteWidth);
    }
    for (const double width : {0.0, -0.0, -kTiny, -0.9, -kMax}) {
        CAPTURE(width);
        Door door = ValidDoor();
        door.width = width;
        RequireCode(ValidateDoor(door), ValidationCode::NonPositiveWidth);
    }
}

TEST_CASE("Door height rules reuse the existing height codes", "[p1_vs2_t001][door]") {
    for (const double height : {kTiny, 1.0e-12, 2.1, 1.0e9, kMax}) {
        CAPTURE(height);
        Door door = ValidDoor();
        door.height = height;
        RequireCode(ValidateDoor(door), ValidationCode::Ok);
    }
    for (const double height : {kNaN, kPosInf, kNegInf}) {
        CAPTURE(height);
        Door door = ValidDoor();
        door.height = height;
        RequireCode(ValidateDoor(door), ValidationCode::NonFiniteHeight);
    }
    for (const double height : {0.0, -0.0, -kTiny, -2.1, -kMax}) {
        CAPTURE(height);
        Door door = ValidDoor();
        door.height = height;
        RequireCode(ValidateDoor(door), ValidationCode::NonPositiveHeight);
    }
}

TEST_CASE("Door validation reports the first violated rule in the frozen order",
          "[p1_vs2_t001][door][ordering]") {
    // Start with a Door that violates every rule, then repair one rule at a time:
    // each repair must expose exactly the next rule in the frozen order.
    Door door;
    door.id = ElementId{};
    door.host_wall_id = ElementId{};
    door.center_u = kNaN;
    door.width = kNaN;
    door.height = kNaN;
    RequireCode(ValidateDoor(door), ValidationCode::InvalidElementId); // 1

    door.id = OpeningId();
    RequireCode(ValidateDoor(door), ValidationCode::InvalidHostWallReference); // 2

    door.host_wall_id = door.id;
    RequireCode(ValidateDoor(door), ValidationCode::ElementIdEqualsHostWallId); // 3

    door.host_wall_id = HostId();
    RequireCode(ValidateDoor(door), ValidationCode::NonFiniteHostCoordinate); // 4

    door.center_u = -4.0;
    RequireCode(ValidateDoor(door), ValidationCode::NonFiniteWidth); // 5

    door.width = 0.0;
    RequireCode(ValidateDoor(door), ValidationCode::NonPositiveWidth); // 6 (before height)

    door.width = 0.9;
    RequireCode(ValidateDoor(door), ValidationCode::NonFiniteHeight); // 7

    door.height = -1.0;
    RequireCode(ValidateDoor(door), ValidationCode::NonPositiveHeight); // 8

    door.height = 2.1;
    RequireCode(ValidateDoor(door), ValidationCode::Ok);
}

TEST_CASE("Door validation pairs: the earlier rule always wins", "[p1_vs2_t001][door][ordering]") {
    {
        // id and host both zero: id first.
        Door door = ValidDoor();
        door.id = ElementId{};
        door.host_wall_id = ElementId{};
        RequireCode(ValidateDoor(door), ValidationCode::InvalidElementId);
    }
    {
        // zero host and non-finite center_u: host first.
        Door door = ValidDoor();
        door.host_wall_id = ElementId{};
        door.center_u = kNaN;
        RequireCode(ValidateDoor(door), ValidationCode::InvalidHostWallReference);
    }
    {
        // id == host with a bad width: the identity rule first.
        Door door = ValidDoor();
        door.host_wall_id = door.id;
        door.width = -1.0;
        RequireCode(ValidateDoor(door), ValidationCode::ElementIdEqualsHostWallId);
    }
    {
        // NaN center_u beats non-positive width and height.
        Door door = ValidDoor();
        door.center_u = kPosInf;
        door.width = 0.0;
        door.height = 0.0;
        RequireCode(ValidateDoor(door), ValidationCode::NonFiniteHostCoordinate);
    }
    {
        // Non-positive width is reported before a non-finite height.
        Door door = ValidDoor();
        door.width = -1.0;
        door.height = kNaN;
        RequireCode(ValidateDoor(door), ValidationCode::NonPositiveWidth);
    }
    {
        // Non-finite width is reported before a non-positive height.
        Door door = ValidDoor();
        door.width = kNegInf;
        door.height = 0.0;
        RequireCode(ValidateDoor(door), ValidationCode::NonFiniteWidth);
    }
}

// ---- Window ---------------------------------------------------------------------

TEST_CASE("a Window holds exactly its six authoritative fields", "[p1_vs2_t001][window]") {
    const Window window = ValidWindow();
    const auto& [id, host, center_u, width, height, sill_height] = window; // exactly six
    CHECK(id == OpeningId());
    CHECK(host == HostId());
    CHECK(center_u == 3.0);
    CHECK(width == 1.2);
    CHECK(height == 1.1);
    CHECK(sill_height == 0.9);

    const Window copy = window;
    CHECK(copy == window);
    Window changed = window;
    changed.sill_height = 1.0;
    CHECK_FALSE(changed == window);
    static_assert(std::is_trivially_copyable_v<Window>);
}

TEST_CASE("a valid Window passes", "[p1_vs2_t001][window]") {
    RequireCode(ValidateWindow(ValidWindow()), ValidationCode::Ok);
    static_assert(noexcept(ValidateWindow(Window{})));
}

TEST_CASE("Window shares the Door identity and placement rules", "[p1_vs2_t001][window]") {
    SECTION("a zero Window id") {
        Window window = ValidWindow();
        window.id = ElementId{};
        RequireCode(ValidateWindow(window), ValidationCode::InvalidElementId);
    }
    SECTION("a zero host id") {
        Window window = ValidWindow();
        window.host_wall_id = ElementId{};
        RequireCode(ValidateWindow(window), ValidationCode::InvalidHostWallReference);
    }
    SECTION("id equals host id") {
        Window window = ValidWindow();
        window.host_wall_id = window.id;
        RequireCode(ValidateWindow(window), ValidationCode::ElementIdEqualsHostWallId);
    }
    SECTION("negative, zero and positive finite center_u are valid") {
        for (const double center_u : {-12.5, -kTiny, -0.0, 0.0, kTiny, 7.0, kMax, -kMax}) {
            CAPTURE(center_u);
            Window window = ValidWindow();
            window.center_u = center_u;
            RequireCode(ValidateWindow(window), ValidationCode::Ok);
        }
    }
    SECTION("non-finite center_u") {
        for (const double center_u : {kNaN, kPosInf, kNegInf}) {
            CAPTURE(center_u);
            Window window = ValidWindow();
            window.center_u = center_u;
            RequireCode(ValidateWindow(window), ValidationCode::NonFiniteHostCoordinate);
        }
    }
    SECTION("width") {
        for (const double width : {kTiny, 1.2, kMax}) {
            Window window = ValidWindow();
            window.width = width;
            RequireCode(ValidateWindow(window), ValidationCode::Ok);
        }
        for (const double width : {kNaN, kPosInf, kNegInf}) {
            Window window = ValidWindow();
            window.width = width;
            RequireCode(ValidateWindow(window), ValidationCode::NonFiniteWidth);
        }
        for (const double width : {0.0, -0.0, -kTiny, -1.2}) {
            Window window = ValidWindow();
            window.width = width;
            RequireCode(ValidateWindow(window), ValidationCode::NonPositiveWidth);
        }
    }
    SECTION("height") {
        for (const double height : {kTiny, 1.1, kMax}) {
            Window window = ValidWindow();
            window.height = height;
            RequireCode(ValidateWindow(window), ValidationCode::Ok);
        }
        for (const double height : {kNaN, kPosInf, kNegInf}) {
            Window window = ValidWindow();
            window.height = height;
            RequireCode(ValidateWindow(window), ValidationCode::NonFiniteHeight);
        }
        for (const double height : {0.0, -0.0, -kTiny, -1.1}) {
            Window window = ValidWindow();
            window.height = height;
            RequireCode(ValidateWindow(window), ValidationCode::NonPositiveHeight);
        }
    }
}

TEST_CASE("Window sill_height rules", "[p1_vs2_t001][window]") {
    for (const double sill : {kTiny, 1.0e-12, 0.9, 1.0e9, kMax}) {
        CAPTURE(sill);
        Window window = ValidWindow();
        window.sill_height = sill;
        RequireCode(ValidateWindow(window), ValidationCode::Ok); // no fit test, no epsilon
    }
    for (const double sill : {kNaN, kPosInf, kNegInf}) {
        CAPTURE(sill);
        Window window = ValidWindow();
        window.sill_height = sill;
        RequireCode(ValidateWindow(window), ValidationCode::NonFiniteSillHeight);
    }
    for (const double sill : {0.0, -0.0, -kTiny, -0.9, -kMax}) {
        CAPTURE(sill);
        Window window = ValidWindow();
        window.sill_height = sill;
        RequireCode(ValidateWindow(window), ValidationCode::NonPositiveSillHeight);
    }
}

TEST_CASE("Window validation reports the first violated rule in the frozen order",
          "[p1_vs2_t001][window][ordering]") {
    Window window;
    window.id = ElementId{};
    window.host_wall_id = ElementId{};
    window.center_u = kNaN;
    window.width = kNaN;
    window.height = kNaN;
    window.sill_height = kNaN;
    RequireCode(ValidateWindow(window), ValidationCode::InvalidElementId); // 1

    window.id = OpeningId();
    RequireCode(ValidateWindow(window), ValidationCode::InvalidHostWallReference); // 2

    window.host_wall_id = window.id;
    RequireCode(ValidateWindow(window), ValidationCode::ElementIdEqualsHostWallId); // 3

    window.host_wall_id = HostId();
    RequireCode(ValidateWindow(window), ValidationCode::NonFiniteHostCoordinate); // 4

    window.center_u = 0.0;
    RequireCode(ValidateWindow(window), ValidationCode::NonFiniteWidth); // 5

    window.width = -1.0;
    RequireCode(ValidateWindow(window), ValidationCode::NonPositiveWidth); // 6

    window.width = 1.2;
    RequireCode(ValidateWindow(window), ValidationCode::NonFiniteHeight); // 7

    window.height = 0.0;
    RequireCode(ValidateWindow(window), ValidationCode::NonPositiveHeight); // 8

    window.height = 1.1;
    RequireCode(ValidateWindow(window), ValidationCode::NonFiniteSillHeight); // 9

    window.sill_height = 0.0;
    RequireCode(ValidateWindow(window), ValidationCode::NonPositiveSillHeight); // 10

    window.sill_height = 0.9;
    RequireCode(ValidateWindow(window), ValidationCode::Ok);
}

TEST_CASE("sill_height is checked after every Door-shared rule",
          "[p1_vs2_t001][window][ordering]") {
    // A bad sill never masks an earlier violation.
    {
        Window window = ValidWindow();
        window.sill_height = kNaN;
        window.height = -1.0;
        RequireCode(ValidateWindow(window), ValidationCode::NonPositiveHeight);
    }
    {
        Window window = ValidWindow();
        window.sill_height = -2.0;
        window.height = kPosInf;
        RequireCode(ValidateWindow(window), ValidationCode::NonFiniteHeight);
    }
    {
        Window window = ValidWindow();
        window.sill_height = 0.0;
        window.center_u = kNaN;
        RequireCode(ValidateWindow(window), ValidationCode::NonFiniteHostCoordinate);
    }
    {
        Window window = ValidWindow();
        window.sill_height = kNegInf;
        window.id = ElementId{};
        RequireCode(ValidateWindow(window), ValidationCode::InvalidElementId);
    }
    // And the Door-shared rules agree with ValidateDoor on every shared field.
    const Door door = ValidDoor();
    Window shared{door.id, door.host_wall_id, door.center_u, door.width, door.height, 0.5};
    RequireCode(ValidateWindow(shared), ValidateDoor(door).code);
    shared.width = 0.0;
    Door bad_door = door;
    bad_door.width = 0.0;
    RequireCode(ValidateWindow(shared), ValidateDoor(bad_door).code);
}

// ---- OpeningFaceReference -------------------------------------------------------

TEST_CASE("OpeningFaceReference holds exactly an opening id and a role",
          "[p1_vs2_t001][reference]") {
    const OpeningFaceReference reference{OpeningId(), OpeningFaceRole::Head};
    const auto& [opening_id, role] = reference; // exactly two members, or this fails to compile
    CHECK(opening_id == OpeningId());
    CHECK(role == OpeningFaceRole::Head);
    static_assert(std::is_same_v<decltype(OpeningFaceReference::opening_id), ElementId>);
    static_assert(std::is_same_v<decltype(OpeningFaceReference::role), OpeningFaceRole>);
    static_assert(std::is_trivially_copyable_v<OpeningFaceReference>);

    CHECK(reference == OpeningFaceReference{OpeningId(), OpeningFaceRole::Head});
    CHECK_FALSE(reference == OpeningFaceReference{OpeningId(), OpeningFaceRole::Sill});
    CHECK_FALSE(reference == OpeningFaceReference{HostId(), OpeningFaceRole::Head});
}

TEST_CASE("a valid OpeningFaceReference passes for each of the four roles",
          "[p1_vs2_t001][reference]") {
    for (const OpeningFaceRole role : {OpeningFaceRole::JambStart, OpeningFaceRole::JambEnd,
                                       OpeningFaceRole::Head, OpeningFaceRole::Sill}) {
        CAPTURE(static_cast<int>(role));
        RequireCode(ValidateOpeningFaceReference(OpeningFaceReference{OpeningId(), role}),
                    ValidationCode::Ok);
    }
    static_assert(noexcept(ValidateOpeningFaceReference(OpeningFaceReference{})));
}

TEST_CASE("a zero opening owner is InvalidElementId", "[p1_vs2_t001][reference]") {
    for (const OpeningFaceRole role : {OpeningFaceRole::JambStart, OpeningFaceRole::JambEnd,
                                       OpeningFaceRole::Head, OpeningFaceRole::Sill}) {
        RequireCode(ValidateOpeningFaceReference(OpeningFaceReference{ElementId{}, role}),
                    ValidationCode::InvalidElementId);
    }
    RequireCode(ValidateOpeningFaceReference(OpeningFaceReference{}),
                ValidationCode::InvalidElementId);
}

TEST_CASE("an out-of-range casted role is InvalidOpeningFaceRole", "[p1_vs2_t001][reference]") {
    for (const unsigned value : {4U, 5U, 6U, 127U, 128U, 254U, 255U}) {
        CAPTURE(value);
        RequireCode(ValidateOpeningFaceReference(OpeningFaceReference{
                        OpeningId(), static_cast<OpeningFaceRole>(value)}),
                    ValidationCode::InvalidOpeningFaceRole);
    }
}

TEST_CASE("the owner id is checked before the role", "[p1_vs2_t001][reference][ordering]") {
    RequireCode(ValidateOpeningFaceReference(
                    OpeningFaceReference{ElementId{}, static_cast<OpeningFaceRole>(99)}),
                ValidationCode::InvalidElementId);
}

TEST_CASE("model-only validation does not reject a Door + Sill reference",
          "[p1_vs2_t001][reference]") {
    // The model cannot tell what kind of element an ElementId names, so the
    // generic structural check accepts this value. The Door has no semantic Sill
    // face; later runtime resolution owns that fail-closed rule.
    const Door door = ValidDoor();
    RequireCode(ValidateDoor(door), ValidationCode::Ok);
    const OpeningFaceReference door_sill{door.id, OpeningFaceRole::Sill};
    RequireCode(ValidateOpeningFaceReference(door_sill), ValidationCode::Ok);

    // The validators take no document, so the same reference for a Window is
    // indistinguishable at this layer.
    const Window window = ValidWindow();
    RequireCode(
        ValidateOpeningFaceReference(OpeningFaceReference{window.id, OpeningFaceRole::Sill}),
        ValidationCode::Ok);
}

TEST_CASE("an opening reference and a wall reference are separate contracts",
          "[p1_vs2_t001][reference]") {
    static_assert(!std::is_same_v<OpeningFaceReference, WallFaceReference>);
    static_assert(!std::is_convertible_v<OpeningFaceReference, WallFaceReference>);
    static_assert(!std::is_convertible_v<WallFaceReference, OpeningFaceReference>);
    static_assert(!std::is_convertible_v<OpeningFaceRole, WallFaceRole>);
    // The role 4 is a valid wall role and an invalid opening role; 3 is valid for both.
    CHECK(IsValidWallFaceRole(static_cast<WallFaceRole>(4)));
    CHECK_FALSE(IsValidOpeningFaceRole(static_cast<OpeningFaceRole>(4)));
    CHECK(IsValidWallFaceRole(static_cast<WallFaceRole>(3)));
    CHECK(IsValidOpeningFaceRole(static_cast<OpeningFaceRole>(3)));
}

// ---- determinism and side-effect freedom ---------------------------------------

TEST_CASE("validation is deterministic and side-effect free", "[p1_vs2_t001][determinism]") {
    std::vector<Door> doors;
    doors.push_back(ValidDoor());
    for (int field = 0; field < 5; ++field) {
        Door door = ValidDoor();
        switch (field) {
            case 0:
                door.id = ElementId{};
                break;
            case 1:
                door.host_wall_id = ElementId{};
                break;
            case 2:
                door.center_u = kNaN;
                break;
            case 3:
                door.width = kNegInf;
                break;
            default:
                door.height = -0.0;
                break;
        }
        doors.push_back(door);
    }
    for (const Door& door : doors) {
        const Door before = door;
        const ValidationResult first = ValidateDoor(door);
        for (int repeat = 0; repeat < 100; ++repeat) {
            REQUIRE(ValidateDoor(door) == first);
        }
        REQUIRE(SameBits(door, before)); // unchanged, including a NaN field
    }

    std::vector<Window> windows;
    windows.push_back(ValidWindow());
    for (int field = 0; field < 6; ++field) {
        Window window = ValidWindow();
        switch (field) {
            case 0:
                window.id = ElementId{};
                break;
            case 1:
                window.host_wall_id = window.id;
                break;
            case 2:
                window.center_u = kPosInf;
                break;
            case 3:
                window.width = 0.0;
                break;
            case 4:
                window.height = kNaN;
                break;
            default:
                window.sill_height = -1.0;
                break;
        }
        windows.push_back(window);
    }
    for (const Window& window : windows) {
        const Window before = window;
        const ValidationResult first = ValidateWindow(window);
        for (int repeat = 0; repeat < 100; ++repeat) {
            REQUIRE(ValidateWindow(window) == first);
        }
        REQUIRE(SameBits(window, before));
    }

    for (const unsigned value : {0U, 3U, 4U, 255U}) {
        OpeningFaceReference reference{OpeningId(), static_cast<OpeningFaceRole>(value)};
        const OpeningFaceReference before = reference;
        const ValidationResult first = ValidateOpeningFaceReference(reference);
        for (int repeat = 0; repeat < 100; ++repeat) {
            REQUIRE(ValidateOpeningFaceReference(reference) == first);
        }
        REQUIRE(reference == before);
    }
}

TEST_CASE("validation has no hidden dependency between independent values",
          "[p1_vs2_t001][determinism]") {
    // Two independent validations in either order give the same results: there
    // is no hidden state, lookup or cache.
    const Door good = ValidDoor();
    Door bad = ValidDoor();
    bad.width = 0.0;
    const ValidationResult good_first = ValidateDoor(good);
    const ValidationResult bad_first = ValidateDoor(bad);
    const ValidationResult bad_second = ValidateDoor(bad);
    const ValidationResult good_second = ValidateDoor(good);
    CHECK(good_first == good_second);
    CHECK(bad_first == bad_second);
    CHECK(good_first.code == ValidationCode::Ok);
    CHECK(bad_first.code == ValidationCode::NonPositiveWidth);
}

// ---- existing P1-T001 regression -----------------------------------------------

TEST_CASE("Level validation is unchanged", "[p1_vs2_t001][level_regression]") {
    RequireCode(ValidateLevel(Level{HostId(), 0.0}), ValidationCode::Ok);
    RequireCode(ValidateLevel(Level{HostId(), -3.5}), ValidationCode::Ok);
    RequireCode(ValidateLevel(Level{HostId(), 12.0}), ValidationCode::Ok);
    RequireCode(ValidateLevel(Level{ElementId{}, 1.0}), ValidationCode::InvalidElementId);
    RequireCode(ValidateLevel(Level{HostId(), kNaN}), ValidationCode::NonFiniteElevation);
    RequireCode(ValidateLevel(Level{HostId(), kPosInf}), ValidationCode::NonFiniteElevation);
    RequireCode(ValidateLevel(Level{HostId(), kNegInf}), ValidationCode::NonFiniteElevation);
    // The id is checked before the elevation.
    RequireCode(ValidateLevel(Level{ElementId{}, kNaN}), ValidationCode::InvalidElementId);
}

TEST_CASE("StraightWall validation is unchanged", "[p1_vs2_t001][wall_regression]") {
    const auto valid_wall = [] {
        StraightWall wall;
        wall.id = HostId();
        wall.level_id = IdWithLastByte(0x30);
        wall.start = Point2D{0.0, 0.0};
        wall.end = Point2D{6.0, 0.0};
        wall.thickness = 0.2;
        wall.height = 3.0;
        wall.base_offset = 0.0;
        return wall;
    };
    RequireCode(ValidateStraightWall(valid_wall()), ValidationCode::Ok);

    StraightWall wall = valid_wall();
    wall.base_offset = -0.5; // negative base offset stays valid
    RequireCode(ValidateStraightWall(wall), ValidationCode::Ok);

    wall = valid_wall();
    wall.id = ElementId{};
    RequireCode(ValidateStraightWall(wall), ValidationCode::InvalidElementId);

    wall = valid_wall();
    wall.level_id = ElementId{};
    RequireCode(ValidateStraightWall(wall), ValidationCode::InvalidLevelReference);

    wall = valid_wall();
    wall.level_id = wall.id;
    RequireCode(ValidateStraightWall(wall), ValidationCode::WallIdEqualsLevelId);

    wall = valid_wall();
    wall.end.y = kNaN;
    RequireCode(ValidateStraightWall(wall), ValidationCode::NonFiniteCoordinate);

    wall = valid_wall();
    wall.end = wall.start;
    RequireCode(ValidateStraightWall(wall), ValidationCode::CoincidentEndpoints);

    wall = valid_wall();
    wall.thickness = kPosInf;
    RequireCode(ValidateStraightWall(wall), ValidationCode::NonFiniteThickness);

    wall = valid_wall();
    wall.thickness = 0.0;
    RequireCode(ValidateStraightWall(wall), ValidationCode::NonPositiveThickness);

    wall = valid_wall();
    wall.height = kNaN;
    RequireCode(ValidateStraightWall(wall), ValidationCode::NonFiniteHeight);

    wall = valid_wall();
    wall.height = -1.0;
    RequireCode(ValidateStraightWall(wall), ValidationCode::NonPositiveHeight);

    wall = valid_wall();
    wall.base_offset = kNegInf;
    RequireCode(ValidateStraightWall(wall), ValidationCode::NonFiniteBaseOffset);

    // The existing height codes keep serving walls as before.
    wall = valid_wall();
    wall.height = 0.0;
    wall.base_offset = kNaN;
    RequireCode(ValidateStraightWall(wall), ValidationCode::NonPositiveHeight);
}
