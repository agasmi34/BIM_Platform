// P1-VS2-T002 Hosted Runtime & Dependency Recompute - unit proof of the public
// hosted Door / Window API of bim::document (Architecture Gate
// BIM-AG-P1-VS2-T002; Implementation Brief BIM-IB-P1-VS2-T002). Links
// bim::document and Catch2 only. It uses the public document API exclusively:
// the private runtime identity, graph and state are not reachable, so every
// atomicity claim below is proved through observable committed values.
//
// Fixture geometry (all values binary-exact, so equality is meaningful):
//   Level 0x01 at elevation 0
//   Wall  0x10 on Level 0x01, axis (0,0) -> (10,0), thickness 0.5, height 3
//   Wall  0x11 on Level 0x01, axis (0,5) -> (6,5),  thickness 0.5, height 3

#include "bim/document/document.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

using bim::document::Document;
using bim::document::DocumentResult;
using bim::document::DocumentResultCode;
using bim::geometry_api::LinearExtrusionSpec;
using bim::model::Door;
using bim::model::ElementId;
using bim::model::Level;
using bim::model::Point2D;
using bim::model::StraightWall;
using bim::model::ValidationCode;
using bim::model::Window;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kMax = std::numeric_limits<double>::max();

ElementId Id(std::uint8_t last) {
    ElementId id;
    id.bytes[15] = last;
    return id;
}

// Fixed identities of the fixture.
const ElementId kLevel = Id(0x01);
const ElementId kWall = Id(0x10);
const ElementId kOtherWall = Id(0x11);

StraightWall MakeWall(const ElementId& id, Point2D start, Point2D end, double height = 3.0) {
    return StraightWall{.id = id,
                        .level_id = kLevel,
                        .start = start,
                        .end = end,
                        .thickness = 0.5,
                        .height = height,
                        .base_offset = 0.0};
}

Door MakeDoor(std::uint8_t id_last, double center_u, double width = 1.0, double height = 2.0,
              const ElementId& host = kWall) {
    return Door{.id = Id(id_last),
                .host_wall_id = host,
                .center_u = center_u,
                .width = width,
                .height = height};
}

Window MakeWindow(std::uint8_t id_last, double center_u, double width = 1.0, double sill = 1.0,
                  double height = 1.0, const ElementId& host = kWall) {
    return Window{.id = Id(id_last),
                  .host_wall_id = host,
                  .center_u = center_u,
                  .width = width,
                  .height = height,
                  .sill_height = sill};
}

// A fresh document holding the Level and the two walls of the fixture.
Document MakeDocument() {
    Document document;
    REQUIRE(document.AddLevel(Level{.id = kLevel, .elevation = 0.0}).ok());
    REQUIRE(document.AddStraightWall(MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0})).ok());
    REQUIRE(document.AddStraightWall(MakeWall(kOtherWall, {0.0, 5.0}, {6.0, 5.0})).ok());
    return document;
}

bool SpecEqual(const LinearExtrusionSpec& a, const LinearExtrusionSpec& b) {
    return a.profile.origin.x == b.profile.origin.x && a.profile.origin.y == b.profile.origin.y &&
           a.profile.origin.z == b.profile.origin.z && a.profile.u_axis.x == b.profile.u_axis.x &&
           a.profile.u_axis.y == b.profile.u_axis.y && a.profile.u_axis.z == b.profile.u_axis.z &&
           a.profile.v_axis.x == b.profile.v_axis.x && a.profile.v_axis.y == b.profile.v_axis.y &&
           a.profile.v_axis.z == b.profile.v_axis.z && a.profile.size_u == b.profile.size_u &&
           a.profile.size_v == b.profile.size_v && a.direction.x == b.direction.x &&
           a.direction.y == b.direction.y && a.direction.z == b.direction.z &&
           a.distance == b.distance;
}

// Everything observable through the public API.
struct Observed {
    std::vector<Level> levels;
    std::vector<StraightWall> walls;
    std::vector<Door> doors;
    std::vector<Window> windows;
    std::vector<LinearExtrusionSpec> wall_geometry; // parallel to `walls`
};

Observed Observe(const Document& document) {
    Observed observed;
    observed.levels = document.ListLevels();
    observed.walls = document.ListStraightWalls();
    observed.doors = document.ListDoors();
    observed.windows = document.ListWindows();
    for (const StraightWall& wall : observed.walls) {
        const auto geometry = document.FindWallGeometry(wall.id);
        REQUIRE(geometry.has_value());
        observed.wall_geometry.push_back(*geometry);
    }
    return observed;
}

bool SameObserved(const Observed& a, const Observed& b) {
    if (a.levels.size() != b.levels.size() || a.walls.size() != b.walls.size() ||
        a.doors.size() != b.doors.size() || a.windows.size() != b.windows.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.levels.size(); ++i) {
        if (!(a.levels[i] == b.levels[i])) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.walls.size(); ++i) {
        if (!(a.walls[i] == b.walls[i]) || !SpecEqual(a.wall_geometry[i], b.wall_geometry[i])) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.doors.size(); ++i) {
        if (!(a.doors[i] == b.doors[i])) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.windows.size(); ++i) {
        if (!(a.windows[i] == b.windows[i])) {
            return false;
        }
    }
    return true;
}

void RequireCode(const DocumentResult& result, DocumentResultCode expected) {
    REQUIRE(result.code == expected);
    REQUIRE(result.ok() == (expected == DocumentResultCode::Ok));
}

// A mutation that must fail with `expected` and change nothing observable.
template <typename Mutation>
void RequireRejectedWithoutMutation(Document& document, DocumentResultCode expected,
                                    Mutation&& mutation) {
    const Observed before = Observe(document);
    const DocumentResult result = mutation(document);
    REQUIRE(result.code == expected);
    REQUIRE(SameObserved(Observe(document), before));
}

// --- compile-time contract ---------------------------------------------------

static_assert(noexcept(std::declval<Document&>().AddDoor(std::declval<const Door&>())));
static_assert(noexcept(std::declval<Document&>().AddWindow(std::declval<const Window&>())));
static_assert(noexcept(std::declval<Document&>().UpdateDoor(std::declval<const Door&>())));
static_assert(noexcept(std::declval<Document&>().UpdateWindow(std::declval<const Window&>())));
static_assert(noexcept(std::declval<const Document&>().FindDoor(std::declval<const ElementId&>())));
static_assert(
    noexcept(std::declval<const Document&>().FindWindow(std::declval<const ElementId&>())));
static_assert(
    std::is_same_v<decltype(std::declval<const Document&>().ListDoors()), std::vector<Door>>);
static_assert(
    std::is_same_v<decltype(std::declval<const Document&>().ListWindows()), std::vector<Window>>);
static_assert(std::is_trivially_copyable_v<DocumentResult>);

constexpr std::uint8_t N(DocumentResultCode code) {
    return static_cast<std::uint8_t>(code);
}

} // namespace

// ---- result contract ----------------------------------------------------------

TEST_CASE("existing DocumentResultCode values are unchanged and the two new codes are appended",
          "[unit][document][p1-vs2-t002][result_code]") {
    static_assert(N(DocumentResultCode::Ok) == 0);
    static_assert(N(DocumentResultCode::InvalidElement) == 1);
    static_assert(N(DocumentResultCode::DuplicateElementId) == 2);
    static_assert(N(DocumentResultCode::LevelNotFound) == 3);
    static_assert(N(DocumentResultCode::ElementNotFound) == 4);
    static_assert(N(DocumentResultCode::ElementKindMismatch) == 5);
    static_assert(N(DocumentResultCode::RehostNotAllowed) == 6);
    static_assert(N(DocumentResultCode::NodeIdExhausted) == 7);
    static_assert(N(DocumentResultCode::GraphRejected) == 8);
    static_assert(N(DocumentResultCode::DerivedGeometryInvalid) == 9);
    static_assert(N(DocumentResultCode::RecomputeFailed) == 10);
    static_assert(N(DocumentResultCode::InternalFailure) == 11);
    static_assert(N(DocumentResultCode::ElementHasDependents) == 12);
    // Appended, in exactly this order.
    static_assert(N(DocumentResultCode::HostedOpeningOutOfBounds) == 13);
    static_assert(N(DocumentResultCode::HostedOpeningConflict) == 14);

    CHECK(std::string_view{ToString(DocumentResultCode::HostedOpeningOutOfBounds)} ==
          "HostedOpeningOutOfBounds");
    CHECK(std::string_view{ToString(DocumentResultCode::HostedOpeningConflict)} ==
          "HostedOpeningConflict");
    CHECK(std::string_view{ToString(DocumentResultCode::ElementHasDependents)} ==
          "ElementHasDependents");
    CHECK(std::string_view{ToString(DocumentResultCode::Ok)} == "Ok");
    CHECK(std::string_view{ToString(static_cast<DocumentResultCode>(15))} == "Unknown");
    CHECK(std::string_view{ToString(static_cast<DocumentResultCode>(250))} == "Unknown");

    // Every code has a distinct non-empty name.
    for (std::uint8_t a = 0; a <= 14; ++a) {
        const std::string_view name{ToString(static_cast<DocumentResultCode>(a))};
        CHECK_FALSE(name.empty());
        CHECK(name != "Unknown");
        for (std::uint8_t b = static_cast<std::uint8_t>(a + 1); b <= 14; ++b) {
            CHECK(name != std::string_view{ToString(static_cast<DocumentResultCode>(b))});
        }
    }
}

// ---- add --------------------------------------------------------------------

TEST_CASE("an empty document answers every hosted lookup with nothing",
          "[unit][document][p1-vs2-t002]") {
    const Document document;
    CHECK_FALSE(document.FindDoor(Id(0x20)).has_value());
    CHECK_FALSE(document.FindWindow(Id(0x20)).has_value());
    CHECK(document.ListDoors().empty());
    CHECK(document.ListWindows().empty());

    Document fresh;
    RequireCode(fresh.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::ElementNotFound);
    RequireCode(fresh.AddWindow(MakeWindow(0x21, 2.0)), DocumentResultCode::ElementNotFound);
    CHECK(fresh.ListDoors().empty());
}

TEST_CASE("AddDoor succeeds and the Door reads back as committed value data",
          "[unit][document][p1-vs2-t002][door]") {
    Document document = MakeDocument();
    const Observed before = Observe(document);

    const Door door = MakeDoor(0x20, 2.0, 1.0, 2.0);
    RequireCode(document.AddDoor(door), DocumentResultCode::Ok);

    const auto found = document.FindDoor(door.id);
    REQUIRE(found.has_value());
    CHECK(*found == door);
    CHECK_FALSE(document.FindWindow(door.id).has_value());
    CHECK_FALSE(document.FindStraightWall(door.id).has_value());
    CHECK_FALSE(document.FindLevel(door.id).has_value());
    // A hosted element has no geometry of its own, and the base wall extrusion
    // is exactly what it was.
    CHECK_FALSE(document.FindWallGeometry(door.id).has_value());

    const Observed after = Observe(document);
    REQUIRE(after.doors.size() == 1);
    CHECK(after.windows.empty());
    CHECK(after.levels == before.levels);
    CHECK(after.walls == before.walls);
    for (std::size_t i = 0; i < before.wall_geometry.size(); ++i) {
        CHECK(SpecEqual(before.wall_geometry[i], after.wall_geometry[i]));
    }
}

TEST_CASE("AddWindow succeeds and the Window reads back as committed value data",
          "[unit][document][p1-vs2-t002][window]") {
    Document document = MakeDocument();
    const Window window = MakeWindow(0x30, 4.0, 2.0, 0.75, 1.25);
    RequireCode(document.AddWindow(window), DocumentResultCode::Ok);

    const auto found = document.FindWindow(window.id);
    REQUIRE(found.has_value());
    CHECK(*found == window);
    CHECK_FALSE(document.FindDoor(window.id).has_value());
    CHECK_FALSE(document.FindWallGeometry(window.id).has_value());
    CHECK(document.ListDoors().empty());
    REQUIRE(document.ListWindows().size() == 1);
}

TEST_CASE("openings of both kinds can share a wall and several walls can be hosts",
          "[unit][document][p1-vs2-t002]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 1.5)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 4.0)), DocumentResultCode::Ok);
    RequireCode(document.AddDoor(MakeDoor(0x21, 8.0)), DocumentResultCode::Ok);
    // The same U on the other wall is a different wall's interval: no conflict.
    RequireCode(document.AddDoor(MakeDoor(0x22, 1.5, 1.0, 2.0, kOtherWall)),
                DocumentResultCode::Ok);
    CHECK(document.ListDoors().size() == 3);
    CHECK(document.ListWindows().size() == 1);
}

TEST_CASE("structural model failures are InvalidElement with the exact ValidationCode",
          "[unit][document][p1-vs2-t002][validation]") {
    Document document = MakeDocument();

    SECTION("door") {
        Door door = MakeDoor(0x20, 2.0);
        door.id = ElementId{};
        auto result = document.AddDoor(door);
        CHECK(result.code == DocumentResultCode::InvalidElement);
        CHECK(result.validation == ValidationCode::InvalidElementId);

        door = MakeDoor(0x20, 2.0);
        door.host_wall_id = ElementId{};
        result = document.AddDoor(door);
        CHECK(result.code == DocumentResultCode::InvalidElement);
        CHECK(result.validation == ValidationCode::InvalidHostWallReference);

        door = MakeDoor(0x20, 2.0);
        door.host_wall_id = door.id;
        result = document.AddDoor(door);
        CHECK(result.code == DocumentResultCode::InvalidElement);
        CHECK(result.validation == ValidationCode::ElementIdEqualsHostWallId);

        door = MakeDoor(0x20, kNaN);
        result = document.AddDoor(door);
        CHECK(result.validation == ValidationCode::NonFiniteHostCoordinate);
        door = MakeDoor(0x20, 2.0, 0.0);
        CHECK(document.AddDoor(door).validation == ValidationCode::NonPositiveWidth);
        door = MakeDoor(0x20, 2.0, kInf);
        CHECK(document.AddDoor(door).validation == ValidationCode::NonFiniteWidth);
        door = MakeDoor(0x20, 2.0, 1.0, -1.0);
        CHECK(document.AddDoor(door).validation == ValidationCode::NonPositiveHeight);
        door = MakeDoor(0x20, 2.0, 1.0, kNaN);
        CHECK(document.AddDoor(door).validation == ValidationCode::NonFiniteHeight);
    }
    SECTION("window") {
        Window window = MakeWindow(0x30, 2.0, 1.0, 0.0);
        auto result = document.AddWindow(window);
        CHECK(result.code == DocumentResultCode::InvalidElement);
        CHECK(result.validation == ValidationCode::NonPositiveSillHeight);

        window = MakeWindow(0x30, 2.0, 1.0, kNaN);
        CHECK(document.AddWindow(window).validation == ValidationCode::NonFiniteSillHeight);
        window = MakeWindow(0x30, 2.0);
        window.id = ElementId{};
        CHECK(document.AddWindow(window).validation == ValidationCode::InvalidElementId);
    }

    // Nothing was added by any of the failures above.
    CHECK(document.ListDoors().empty());
    CHECK(document.ListWindows().empty());
}

TEST_CASE("structural validation runs before host resolution",
          "[unit][document][p1-vs2-t002][ordering]") {
    Document document = MakeDocument();
    // Invalid width AND a host that does not exist: structural failure wins.
    Door door = MakeDoor(0x20, 2.0, -1.0, 2.0, Id(0x77));
    const auto result = document.AddDoor(door);
    CHECK(result.code == DocumentResultCode::InvalidElement);
    CHECK(result.validation == ValidationCode::NonPositiveWidth);
}

// ---- identity -----------------------------------------------------------------

TEST_CASE("the ElementId namespace is global across Level, wall, Door and Window",
          "[unit][document][p1-vs2-t002][identity]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 1.5)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 5.0)), DocumentResultCode::Ok);

    SECTION("a Door cannot reuse the id of a Level, wall, Door or Window") {
        for (const ElementId& used : {kLevel, kWall, Id(0x20), Id(0x30)}) {
            RequireRejectedWithoutMutation(
                document, DocumentResultCode::DuplicateElementId, [&](Document& d) {
                    // A wall id as the Door id would equal its own host.
                    Door door = MakeDoor(0x40, 8.5, 1.0, 2.0, used == kWall ? kOtherWall : kWall);
                    door.id = used;
                    return d.AddDoor(door);
                });
        }
    }
    SECTION("a Window cannot reuse the id of a Level, wall, Door or Window") {
        for (const ElementId& used : {kLevel, kWall, Id(0x20), Id(0x30)}) {
            RequireRejectedWithoutMutation(
                document, DocumentResultCode::DuplicateElementId, [&](Document& d) {
                    Window window =
                        MakeWindow(0x40, 8.5, 1.0, 1.0, 1.0, used == kWall ? kOtherWall : kWall);
                    window.id = used;
                    return d.AddWindow(window);
                });
        }
    }
    SECTION("a Level or wall cannot reuse the id of a Door or Window") {
        for (const std::uint8_t used : {std::uint8_t{0x20}, std::uint8_t{0x30}}) {
            RequireRejectedWithoutMutation(
                document, DocumentResultCode::DuplicateElementId,
                [&](Document& d) { return d.AddLevel(Level{.id = Id(used), .elevation = 1.0}); });
            RequireRejectedWithoutMutation(
                document, DocumentResultCode::DuplicateElementId, [&](Document& d) {
                    StraightWall wall = MakeWall(Id(used), {0.0, 9.0}, {4.0, 9.0});
                    return d.AddStraightWall(wall);
                });
        }
    }
    SECTION("the uniqueness check comes before the host check") {
        Door door = MakeDoor(0x20, 8.5, 1.0, 2.0, Id(0x77)); // duplicate id AND missing host
        CHECK(document.AddDoor(door).code == DocumentResultCode::DuplicateElementId);
    }
}

TEST_CASE("an id freed by deleting an opening can be used again",
          "[unit][document][p1-vs2-t002][identity]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.DeleteElement(Id(0x20)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x20, 6.0)), DocumentResultCode::Ok);
    CHECK(document.ListDoors().empty());
    CHECK(document.FindWindow(Id(0x20)).has_value());
}

// ---- host resolution ----------------------------------------------------------

TEST_CASE("a missing host wall is ElementNotFound", "[unit][document][p1-vs2-t002][host]") {
    Document document = MakeDocument();
    RequireRejectedWithoutMutation(document, DocumentResultCode::ElementNotFound, [](Document& d) {
        return d.AddDoor(MakeDoor(0x20, 2.0, 1.0, 2.0, Id(0x77)));
    });
    RequireRejectedWithoutMutation(document, DocumentResultCode::ElementNotFound, [](Document& d) {
        return d.AddWindow(MakeWindow(0x30, 2.0, 1.0, 1.0, 1.0, Id(0x77)));
    });
}

TEST_CASE("a host that is a Level, Door or Window is ElementKindMismatch",
          "[unit][document][p1-vs2-t002][host]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);

    for (const ElementId& not_a_wall : {kLevel, Id(0x20), Id(0x30)}) {
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::ElementKindMismatch,
            [&](Document& d) { return d.AddDoor(MakeDoor(0x40, 8.5, 1.0, 2.0, not_a_wall)); });
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::ElementKindMismatch, [&](Document& d) {
                return d.AddWindow(MakeWindow(0x41, 8.5, 1.0, 1.0, 1.0, not_a_wall));
            });
    }
}

// ---- strict fit ---------------------------------------------------------------

TEST_CASE("an opening touching or crossing the wall start is out of bounds",
          "[unit][document][p1-vs2-t002][fit]") {
    Document document = MakeDocument();
    // C - O/2 == 0: touches the start.
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningOutOfBounds,
                                   [](Document& d) { return d.AddDoor(MakeDoor(0x20, 0.5, 1.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, 0.5, 1.0)); });
    // C - O/2 < 0: crosses the start.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, 0.25, 1.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, -2.0, 1.0)); });
    // A centre behind the start is not "negative is fine": the interval must fit.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, -5.0, 1.0)); });
}

TEST_CASE("an opening touching or crossing the wall end is out of bounds",
          "[unit][document][p1-vs2-t002][fit]") {
    Document document = MakeDocument();
    // C + O/2 == L (10): touches the end.
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningOutOfBounds,
                                   [](Document& d) { return d.AddDoor(MakeDoor(0x20, 9.5, 1.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, 9.5, 1.0)); });
    // C + O/2 > L: crosses the end.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, 9.75, 1.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, 12.0, 1.0)); });
    // An opening as wide as the wall cannot fit strictly.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, 5.0, 10.0)); });
}

TEST_CASE("fit has no epsilon: the next representable value inside is legal",
          "[unit][document][p1-vs2-t002][fit][epsilon]") {
    Document document = MakeDocument();
    // lo = C - 0.5 is the smallest positive step above 0.
    const double just_inside_start = std::nextafter(0.5, 1.0);
    RequireCode(document.AddDoor(MakeDoor(0x20, just_inside_start, 1.0)), DocumentResultCode::Ok);
    // hi = C + 0.5 is the largest representable value below 10.
    const double just_inside_end = std::nextafter(9.5, 0.0);
    RequireCode(document.AddWindow(MakeWindow(0x30, just_inside_end, 1.0)), DocumentResultCode::Ok);
    // ... and one ulp the other way is not.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x21, std::nextafter(0.5, 0.0), 1.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x31, std::nextafter(9.5, 10.0), 1.0)); });
}

TEST_CASE("Door vertical fit is height < wall height, with no epsilon",
          "[unit][document][p1-vs2-t002][fit][door]") {
    Document document = MakeDocument();
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, 2.0, 1.0, 3.0)); }); // equal
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, 2.0, 1.0, 3.5)); }); // taller
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, 2.0, 1.0, std::nextafter(3.0, 4.0))); });
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0, 1.0, std::nextafter(3.0, 0.0))),
                DocumentResultCode::Ok);
}

TEST_CASE("Window vertical fit is sill_height + height < wall height, with no epsilon",
          "[unit][document][p1-vs2-t002][fit][window]") {
    Document document = MakeDocument();
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, 2.0, 1.0, 1.5, 1.5)); }); // == 3
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, 2.0, 1.0, 2.5, 1.0)); }); // 3.5
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
            return d.AddWindow(MakeWindow(0x30, 2.0, 1.0, 1.5, std::nextafter(1.5, 2.0)));
        });
    // 1.5 + (1.5 - 2 ulp) is the largest sum below 3 (a one-ulp step would round to 3).
    RequireCode(document.AddWindow(
                    MakeWindow(0x30, 2.0, 1.0, 1.5, std::nextafter(std::nextafter(1.5, 0.0), 0.0))),
                DocumentResultCode::Ok);
    // A sill alone at or above the wall height cannot hold any opening.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x31, 6.0, 1.0, 3.0, 0.5)); });
}

TEST_CASE("a non-finite runtime-derived comparison fails closed",
          "[unit][document][p1-vs2-t002][fit][fail_closed]") {
    Document document = MakeDocument();
    // Finite inputs whose derived values overflow: C + O/2 and sill + height.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, kMax, kMax, 2.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, 2.0, 1.0, kMax, kMax)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, -kMax, kMax, 2.0)); });
}

TEST_CASE("fit is checked before conflict", "[unit][document][p1-vs2-t002][ordering]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    // Overlaps the Door at [1.5, 2.5] AND is too tall: out of bounds wins.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.AddWindow(MakeWindow(0x30, 2.0, 1.0, 2.5, 1.0)); });
}

// ---- conflicts ----------------------------------------------------------------

TEST_CASE("Door / Door overlap and touch are conflicts, strict separation is legal",
          "[unit][document][p1-vs2-t002][conflict][door]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 3.0, 2.0)), DocumentResultCode::Ok); // [2, 4]

    // Overlap, containment and identical interval.
    for (const double center : {3.5, 3.0, 2.5, 4.5, 1.5}) {
        CAPTURE(center);
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::HostedOpeningConflict,
            [&](Document& d) { return d.AddDoor(MakeDoor(0x21, center, 2.0)); });
    }
    // A narrow opening fully inside.
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningConflict,
                                   [](Document& d) { return d.AddDoor(MakeDoor(0x21, 3.0, 0.5)); });
    // Touching on either side: [4, 6] and [0.., 2].
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningConflict,
                                   [](Document& d) { return d.AddDoor(MakeDoor(0x21, 5.0, 2.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningConflict,
        [](Document& d) { return d.AddDoor(MakeDoor(0x21, 1.25, 1.5)); }); // [0.5, 2] touches 2
    // The smallest legal gap, in both directions.
    RequireCode(document.AddDoor(MakeDoor(0x22, std::nextafter(5.0, 6.0), 2.0)),
                DocumentResultCode::Ok);
    // And a legal opening before it: [0.5, 1.5] ends strictly before 2.
    RequireCode(document.AddDoor(MakeDoor(0x23, 1.0, 1.0)), DocumentResultCode::Ok);
}

TEST_CASE("Window / Window overlap and touch are conflicts",
          "[unit][document][p1-vs2-t002][conflict][window]") {
    Document document = MakeDocument();
    RequireCode(document.AddWindow(MakeWindow(0x30, 5.0, 2.0)), DocumentResultCode::Ok); // [4, 6]
    for (const double center : {5.0, 4.0, 6.0, 5.5}) {
        CAPTURE(center);
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::HostedOpeningConflict,
            [&](Document& d) { return d.AddWindow(MakeWindow(0x31, center, 2.0)); });
    }
    // Touching: [6, 8] and [2, 4].
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningConflict,
        [](Document& d) { return d.AddWindow(MakeWindow(0x31, 7.0, 2.0)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningConflict,
        [](Document& d) { return d.AddWindow(MakeWindow(0x31, 3.0, 2.0)); });
    RequireCode(document.AddWindow(MakeWindow(0x31, 7.5, 2.0)), DocumentResultCode::Ok);
}

TEST_CASE("Door / Window overlap and touch are conflicts in either order",
          "[unit][document][p1-vs2-t002][conflict][mixed]") {
    SECTION("Door first") {
        Document document = MakeDocument();
        RequireCode(document.AddDoor(MakeDoor(0x20, 3.0, 2.0)), DocumentResultCode::Ok); // [2, 4]
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::HostedOpeningConflict,
            [](Document& d) { return d.AddWindow(MakeWindow(0x30, 3.5, 2.0)); });
        RequireRejectedWithoutMutation( // touching
            document, DocumentResultCode::HostedOpeningConflict,
            [](Document& d) { return d.AddWindow(MakeWindow(0x30, 5.0, 2.0)); });
        RequireCode(document.AddWindow(MakeWindow(0x30, 5.5, 2.0)), DocumentResultCode::Ok);
    }
    SECTION("Window first") {
        Document document = MakeDocument();
        RequireCode(document.AddWindow(MakeWindow(0x30, 3.0, 2.0)), DocumentResultCode::Ok);
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::HostedOpeningConflict,
            [](Document& d) { return d.AddDoor(MakeDoor(0x20, 3.5, 2.0)); });
        RequireRejectedWithoutMutation( // touching
            document, DocumentResultCode::HostedOpeningConflict,
            [](Document& d) { return d.AddDoor(MakeDoor(0x20, 5.0, 2.0)); });
        RequireCode(document.AddDoor(MakeDoor(0x20, 5.5, 2.0)), DocumentResultCode::Ok);
    }
}

TEST_CASE("vertical separation does not make overlapping U intervals legal",
          "[unit][document][p1-vs2-t002][conflict]") {
    Document document = MakeDocument();
    // A window high on the wall: z in [2.0, 2.5].
    RequireCode(document.AddWindow(MakeWindow(0x30, 5.0, 2.0, 2.0, 0.5)), DocumentResultCode::Ok);
    // A low window, z in [0.25, 0.5], vertically disjoint but the same U span.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningConflict,
        [](Document& d) { return d.AddWindow(MakeWindow(0x31, 5.0, 2.0, 0.25, 0.25)); });
    // A short Door, z in [0, 1], under the same span.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningConflict,
        [](Document& d) { return d.AddDoor(MakeDoor(0x20, 5.0, 2.0, 1.0)); });
}

// ---- update ---------------------------------------------------------------------

TEST_CASE("UpdateDoor replaces the defining values and keeps the id and host",
          "[unit][document][p1-vs2-t002][update][door]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0, 1.0, 2.0)), DocumentResultCode::Ok);
    const Observed before = Observe(document);

    const Door updated = MakeDoor(0x20, 3.0, 1.5, 2.25);
    RequireCode(document.UpdateDoor(updated), DocumentResultCode::Ok);
    const auto found = document.FindDoor(updated.id);
    REQUIRE(found.has_value());
    CHECK(*found == updated);

    const Observed after = Observe(document);
    CHECK(after.doors.size() == 1);
    CHECK(after.walls == before.walls);
    for (std::size_t i = 0; i < before.wall_geometry.size(); ++i) {
        CHECK(SpecEqual(before.wall_geometry[i], after.wall_geometry[i]));
    }

    // Updating to the same values is a legal no-op; it never conflicts with itself.
    RequireCode(document.UpdateDoor(updated), DocumentResultCode::Ok);
    // Sliding within and across its own previous interval is legal.
    RequireCode(document.UpdateDoor(MakeDoor(0x20, 3.25, 1.5, 2.25)), DocumentResultCode::Ok);
}

TEST_CASE("UpdateWindow replaces the defining values and keeps the id and host",
          "[unit][document][p1-vs2-t002][update][window]") {
    Document document = MakeDocument();
    RequireCode(document.AddWindow(MakeWindow(0x30, 5.0, 2.0, 1.0, 1.0)), DocumentResultCode::Ok);
    const Window updated = MakeWindow(0x30, 5.5, 1.5, 0.5, 2.0);
    RequireCode(document.UpdateWindow(updated), DocumentResultCode::Ok);
    const auto found = document.FindWindow(updated.id);
    REQUIRE(found.has_value());
    CHECK(*found == updated);
    RequireCode(document.UpdateWindow(updated), DocumentResultCode::Ok);
}

TEST_CASE("an update target must exist as exactly the requested kind",
          "[unit][document][p1-vs2-t002][update]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);

    // Missing.
    RequireRejectedWithoutMutation(document, DocumentResultCode::ElementNotFound,
                                   [](Document& d) { return d.UpdateDoor(MakeDoor(0x50, 8.0)); });
    RequireRejectedWithoutMutation(document, DocumentResultCode::ElementNotFound, [](Document& d) {
        return d.UpdateWindow(MakeWindow(0x51, 8.0));
    });
    // UpdateDoor on a Window / wall / Level id; UpdateWindow on a Door / wall / Level id.
    for (const std::uint8_t other : {std::uint8_t{0x30}, std::uint8_t{0x10}, std::uint8_t{0x01}}) {
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::ElementKindMismatch,
            [&](Document& d) { return d.UpdateDoor(MakeDoor(other, 8.0)); });
    }
    for (const std::uint8_t other : {std::uint8_t{0x20}, std::uint8_t{0x10}, std::uint8_t{0x01}}) {
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::ElementKindMismatch,
            [&](Document& d) { return d.UpdateWindow(MakeWindow(other, 8.0)); });
    }
}

TEST_CASE("an update revalidates structure, fit and conflict and changes nothing on failure",
          "[unit][document][p1-vs2-t002][update]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);     // [1.5, 2.5]
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok); // [5.5, 6.5]

    RequireRejectedWithoutMutation(document, DocumentResultCode::InvalidElement, [](Document& d) {
        return d.UpdateDoor(MakeDoor(0x20, 2.0, -1.0));
    });
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningOutOfBounds,
                                   [](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 0.5)); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 2.0, 1.0, 3.0)); });
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningConflict,
                                   [](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 6.0)); });
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningConflict,
                                   [](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 5.0)); });
    RequireRejectedWithoutMutation(document, DocumentResultCode::HostedOpeningConflict,
                                   [](Document& d) {
                                       return d.UpdateWindow(MakeWindow(0x30, 3.0, 2.0));
                                   }); // [2,4] vs [1.5,2.5]
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.UpdateWindow(MakeWindow(0x30, 6.0, 1.0, 2.0, 1.0)); });
    RequireRejectedWithoutMutation(document, DocumentResultCode::InvalidElement, [](Document& d) {
        return d.UpdateWindow(MakeWindow(0x30, 6.0, 1.0, 0.0, 1.0));
    });
}

TEST_CASE("changing host_wall_id on an update is RehostNotAllowed",
          "[unit][document][p1-vs2-t002][update][rehost]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);

    // To another existing wall, to a missing id, to a non-wall.
    for (const ElementId& host : {kOtherWall, Id(0x77), kLevel}) {
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::RehostNotAllowed,
            [&](Document& d) { return d.UpdateDoor(MakeDoor(0x20, 2.0, 1.0, 2.0, host)); });
        RequireRejectedWithoutMutation(
            document, DocumentResultCode::RehostNotAllowed, [&](Document& d) {
                return d.UpdateWindow(MakeWindow(0x30, 6.0, 1.0, 1.0, 1.0, host));
            });
    }
    CHECK(document.FindDoor(Id(0x20))->host_wall_id == kWall);
    CHECK(document.FindWindow(Id(0x30))->host_wall_id == kWall);
}

// ---- reads ----------------------------------------------------------------------

TEST_CASE("FindDoor and FindWindow are kind-exact", "[unit][document][p1-vs2-t002][find]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);

    CHECK(document.FindDoor(Id(0x20)).has_value());
    CHECK_FALSE(document.FindDoor(Id(0x30)).has_value());
    CHECK_FALSE(document.FindDoor(kWall).has_value());
    CHECK_FALSE(document.FindDoor(ElementId{}).has_value());
    CHECK(document.FindWindow(Id(0x30)).has_value());
    CHECK_FALSE(document.FindWindow(Id(0x20)).has_value());
    CHECK_FALSE(document.FindWindow(kLevel).has_value());
    CHECK_FALSE(document.FindWindow(ElementId{}).has_value());
}

TEST_CASE("ListDoors and ListWindows are sorted by ElementId whatever the insertion order",
          "[unit][document][p1-vs2-t002][list]") {
    Document document = MakeDocument();
    // Insertion order deliberately not ascending; positions do not touch.
    RequireCode(document.AddDoor(MakeDoor(0x40, 8.0)), DocumentResultCode::Ok);
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddDoor(MakeDoor(0x30, 5.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x90, 9.0, 0.5)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x50, 1.0, 0.5)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x70, 6.5, 0.5)), DocumentResultCode::Ok);

    const std::vector<Door> doors = document.ListDoors();
    REQUIRE(doors.size() == 3);
    CHECK(doors[0].id == Id(0x20));
    CHECK(doors[1].id == Id(0x30));
    CHECK(doors[2].id == Id(0x40));

    const std::vector<Window> windows = document.ListWindows();
    REQUIRE(windows.size() == 3);
    CHECK(windows[0].id == Id(0x50));
    CHECK(windows[1].id == Id(0x70));
    CHECK(windows[2].id == Id(0x90));

    // Deterministic: a second read is identical, and the lists hold values.
    CHECK(document.ListDoors() == doors);
    CHECK(document.ListWindows() == windows);
}

// ---- delete ---------------------------------------------------------------------

TEST_CASE("DeleteElement deletes a Door and leaves the host wall valid",
          "[unit][document][p1-vs2-t002][delete][door]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddDoor(MakeDoor(0x21, 6.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 8.0)), DocumentResultCode::Ok);
    const auto wall_before = document.FindStraightWall(kWall);
    const auto geometry_before = document.FindWallGeometry(kWall);
    REQUIRE(wall_before.has_value());
    REQUIRE(geometry_before.has_value());

    RequireCode(document.DeleteElement(Id(0x20)), DocumentResultCode::Ok);
    CHECK_FALSE(document.FindDoor(Id(0x20)).has_value());
    CHECK(document.FindDoor(Id(0x21)).has_value()); // survivors untouched
    CHECK(document.FindWindow(Id(0x30)).has_value());
    CHECK(document.FindStraightWall(kWall) == wall_before);
    REQUIRE(document.FindWallGeometry(kWall).has_value());
    CHECK(SpecEqual(*document.FindWallGeometry(kWall), *geometry_before));
    // A second delete of the same id is a plain not-found.
    RequireCode(document.DeleteElement(Id(0x20)), DocumentResultCode::ElementNotFound);
    // The freed span is available again.
    RequireCode(document.AddDoor(MakeDoor(0x22, 2.0)), DocumentResultCode::Ok);
}

TEST_CASE("DeleteElement deletes a Window and leaves the host wall valid",
          "[unit][document][p1-vs2-t002][delete][window]") {
    Document document = MakeDocument();
    RequireCode(document.AddWindow(MakeWindow(0x30, 4.0)), DocumentResultCode::Ok);
    RequireCode(document.AddDoor(MakeDoor(0x20, 8.0)), DocumentResultCode::Ok);
    RequireCode(document.DeleteElement(Id(0x30)), DocumentResultCode::Ok);
    CHECK(document.ListWindows().empty());
    CHECK(document.ListDoors().size() == 1);
    CHECK(document.FindStraightWall(kWall).has_value());
    RequireCode(document.AddWindow(MakeWindow(0x31, 4.0)), DocumentResultCode::Ok);
}

TEST_CASE("a wall cannot be deleted while it hosts a Door or Window",
          "[unit][document][p1-vs2-t002][delete][dependents]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);

    RequireRejectedWithoutMutation(document, DocumentResultCode::ElementHasDependents,
                                   [](Document& d) { return d.DeleteElement(kWall); });

    // One child left is still a dependent.
    RequireCode(document.DeleteElement(Id(0x20)), DocumentResultCode::Ok);
    RequireRejectedWithoutMutation(document, DocumentResultCode::ElementHasDependents,
                                   [](Document& d) { return d.DeleteElement(kWall); });

    // No cascade: the survivors are exactly as they were.
    CHECK(document.FindWindow(Id(0x30)).has_value());

    RequireCode(document.DeleteElement(Id(0x30)), DocumentResultCode::Ok);
    RequireCode(document.DeleteElement(kWall), DocumentResultCode::Ok);
    CHECK_FALSE(document.FindStraightWall(kWall).has_value());
    CHECK_FALSE(document.FindWallGeometry(kWall).has_value());
}

TEST_CASE("a wall with children on another wall can still be deleted",
          "[unit][document][p1-vs2-t002][delete]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok); // on kWall
    RequireCode(document.DeleteElement(kOtherWall), DocumentResultCode::Ok);
    CHECK(document.FindDoor(Id(0x20)).has_value());
    CHECK(document.FindStraightWall(kWall).has_value());
}

TEST_CASE("Level deletion semantics are unchanged by hosted openings",
          "[unit][document][p1-vs2-t002][delete][level]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);

    // Still hosted by walls: rejected, nothing changed.
    RequireRejectedWithoutMutation(document, DocumentResultCode::ElementHasDependents,
                                   [](Document& d) { return d.DeleteElement(kLevel); });

    // A Level with no walls deletes cleanly, even with hosted openings elsewhere.
    Document second;
    RequireCode(second.AddLevel(Level{.id = Id(0x02), .elevation = 3.0}), DocumentResultCode::Ok);
    RequireCode(second.DeleteElement(Id(0x02)), DocumentResultCode::Ok);
    RequireCode(second.DeleteElement(Id(0x02)), DocumentResultCode::ElementNotFound);

    // Delete the whole chain bottom-up.
    RequireCode(document.DeleteElement(Id(0x20)), DocumentResultCode::Ok);
    RequireCode(document.DeleteElement(kWall), DocumentResultCode::Ok);
    RequireCode(document.DeleteElement(kOtherWall), DocumentResultCode::Ok);
    RequireCode(document.DeleteElement(kLevel), DocumentResultCode::Ok);
    CHECK(document.ListLevels().empty());
    CHECK(document.ListStraightWalls().empty());
}

// ---- wall edits revalidate hosted children ------------------------------------

TEST_CASE("a wall edit that keeps every hosted child valid is accepted",
          "[unit][document][p1-vs2-t002][wall_update]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0, 1.0, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0, 1.0, 1.0, 1.0)), DocumentResultCode::Ok);

    // Longer, taller, and translated in the plane: U-relative hosting is unaffected.
    RequireCode(document.UpdateStraightWall(MakeWall(kWall, {5.0, 5.0}, {17.0, 5.0}, 4.0)),
                DocumentResultCode::Ok);
    CHECK(document.FindDoor(Id(0x20)).has_value());
    CHECK(document.FindWindow(Id(0x30)).has_value());
    const auto geometry = document.FindWallGeometry(kWall);
    REQUIRE(geometry.has_value());
    CHECK(geometry->profile.size_u == 12.0);
    CHECK(geometry->distance == 4.0);
}

TEST_CASE("a wall edit that pushes a hosted child out of bounds is rejected with zero mutation",
          "[unit][document][p1-vs2-t002][wall_update][atomic]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0, 1.0, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 8.0, 1.0, 1.0, 1.0)), DocumentResultCode::Ok);

    // Shorter wall: the window spans [7.5, 8.5]. Length exactly 8.5 only touches its
    // end, and length 6 crosses it; both are out of bounds.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {8.5, 0.0})); });
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds,
        [](Document& d) { return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {6.0, 0.0})); });
    // A wall exactly one ulp longer than the window's end is legal.
    RequireCode(
        document.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {std::nextafter(8.5, 9.0), 0.0})),
        DocumentResultCode::Ok);
}

TEST_CASE("a wall edit that lowers the wall below a hosted child is rejected with zero mutation",
          "[unit][document][p1-vs2-t002][wall_update][atomic]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0, 1.0, 2.0)), DocumentResultCode::Ok);
    // Window top = 1.0 + 1.25 = 2.25: the limiting child.
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0, 1.0, 1.0, 1.25)), DocumentResultCode::Ok);

    // Window top == wall height (equality is invalid), Door still fits.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
            return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0}, 2.25));
        });
    // Door height == wall height.
    RequireRejectedWithoutMutation(
        document, DocumentResultCode::HostedOpeningOutOfBounds, [](Document& d) {
            return d.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0}, 2.0));
        });
    // One ulp above the window top is legal, and so is a taller wall.
    RequireCode(document.UpdateStraightWall(
                    MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0}, std::nextafter(2.25, 3.0))),
                DocumentResultCode::Ok);
    RequireCode(document.UpdateStraightWall(MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0}, 5.0)),
                DocumentResultCode::Ok);
}

TEST_CASE("wall edits of walls without hosted children behave as before",
          "[unit][document][p1-vs2-t002][wall_update][regression]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    // kOtherWall hosts nothing: any valid edit is accepted, even a tiny wall.
    RequireCode(document.UpdateStraightWall(MakeWall(kOtherWall, {0.0, 5.0}, {0.5, 5.0}, 0.25)),
                DocumentResultCode::Ok);
    // A rehosted wall is still rejected as before.
    StraightWall moved = MakeWall(kWall, {0.0, 0.0}, {10.0, 0.0});
    moved.level_id = Id(0x77);
    RequireRejectedWithoutMutation(document, DocumentResultCode::RehostNotAllowed,
                                   [&](Document& d) { return d.UpdateStraightWall(moved); });
}

TEST_CASE("a Level elevation change leaves hosted values unchanged",
          "[unit][document][p1-vs2-t002][level_regression]") {
    Document document = MakeDocument();
    RequireCode(document.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(document.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);
    const Door door = *document.FindDoor(Id(0x20));
    const Window window = *document.FindWindow(Id(0x30));

    RequireCode(document.UpdateLevelElevation(kLevel, 4.5), DocumentResultCode::Ok);
    CHECK(*document.FindDoor(Id(0x20)) == door);
    CHECK(*document.FindWindow(Id(0x30)) == window);
    const auto geometry = document.FindWallGeometry(kWall);
    REQUIRE(geometry.has_value());
    CHECK(geometry->profile.origin.z == 4.5);
}

TEST_CASE("an existing wall plus hosted state is observationally independent of build order",
          "[unit][document][p1-vs2-t002][determinism]") {
    Document first = MakeDocument();
    RequireCode(first.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(first.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);
    RequireCode(first.AddDoor(MakeDoor(0x21, 8.0)), DocumentResultCode::Ok);

    Document second = MakeDocument();
    RequireCode(second.AddDoor(MakeDoor(0x21, 8.0)), DocumentResultCode::Ok);
    RequireCode(second.AddDoor(MakeDoor(0x20, 2.0)), DocumentResultCode::Ok);
    RequireCode(second.AddWindow(MakeWindow(0x30, 6.0)), DocumentResultCode::Ok);

    CHECK(SameObserved(Observe(first), Observe(second)));
}
