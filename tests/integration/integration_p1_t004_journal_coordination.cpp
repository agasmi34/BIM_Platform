// P1-T004 Persistence Schema v2 - journal coordination proof (Architecture Gate
// BIM-AG-P1-T004 section 12; Implementation Brief BIM-IB-P1-T004 sections 6 and
// 13).
//
// The Document keeps a private, ordered queue of pending journal transactions.
// Each successful production mutation prepares exactly one transaction holding
// exactly one record; a failed mutation prepares none; Open and Save prepare
// none. The queue is not observable through the Document API, so this proof
// observes it where it becomes durable: it saves, then reads the durable journal
// back through the private journal store. It also proves the journal is
// bookkeeping and not authority: the snapshot alone defines the reopened
// document, and nothing is ever replayed.
//
// P1-VS2-T004 (Persistence Schema v3) completes the coordination for hosted
// elements. Besides the five frozen P1-T004 kinds, every successful Door or
// Window mutation now prepares exactly one transaction with exactly one record:
// bim.document.add_door.v1, update_door.v1, add_window.v1 and update_window.v1,
// each over the 16 bytes of the opening's ElementId; deleting a Door or Window
// uses the existing bim.document.delete_element.v1. A rejected hosted mutation
// prepares nothing, and Open and Save still prepare nothing.
#include "../../src/persistence/src/detail/journal_store.hpp"
#include "../../src/persistence/src/detail/schema_v3.hpp"
#include "../../src/persistence/src/detail/sqlite_connection.hpp"
#include "../../src/persistence/src/detail/sqlite_statement.hpp"

#include "bim/document/document.hpp"
#include "bim/persistence/document_store.hpp"
#include "bim/transactions/journal.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using bim::document::Document;
using bim::document::DocumentLifecycleResult;
using bim::document::DocumentResult;
using bim::document::DocumentResultCode;
using bim::model::Door;
using bim::model::ElementId;
using bim::model::Level;
using bim::model::Point2D;
using bim::model::StraightWall;
using bim::model::Window;
using bim::persistence::detail::SqliteConnection;
using bim::persistence::detail::SqliteStatement;
using bim::transactions::JournalTransaction;

constexpr std::string_view kAddLevel = "bim.document.add_level.v1";
constexpr std::string_view kUpdateLevelElevation = "bim.document.update_level_elevation.v1";
constexpr std::string_view kAddStraightWall = "bim.document.add_straight_wall.v1";
constexpr std::string_view kUpdateStraightWall = "bim.document.update_straight_wall.v1";
constexpr std::string_view kDeleteElement = "bim.document.delete_element.v1";
// The four hosted kinds P1-VS2-T004 appends to the journal contract.
constexpr std::string_view kAddDoor = "bim.document.add_door.v1";
constexpr std::string_view kUpdateDoor = "bim.document.update_door.v1";
constexpr std::string_view kAddWindow = "bim.document.add_window.v1";
constexpr std::string_view kUpdateWindow = "bim.document.update_window.v1";

class TempDatabasePath {
public:
    TempDatabasePath() : path_(MakeUniquePath()) { RemoveSidecarFiles(path_); }
    ~TempDatabasePath() { RemoveSidecarFiles(path_); }

    TempDatabasePath(const TempDatabasePath&) = delete;
    TempDatabasePath& operator=(const TempDatabasePath&) = delete;
    TempDatabasePath(TempDatabasePath&&) = delete;
    TempDatabasePath& operator=(TempDatabasePath&&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    static std::filesystem::path MakeUniquePath() {
        static std::atomic<std::uint64_t> counter{0};
        const auto now_ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        const std::uint64_t unique = counter.fetch_add(1, std::memory_order_relaxed);
        std::ostringstream name;
        name << "bim_p1_t004_journal_coordination_" << now_ticks << "_" << unique << ".db";
        return std::filesystem::temp_directory_path() / name.str();
    }

    static void RemoveSidecarFiles(const std::filesystem::path& db_path) {
        std::error_code ec;
        std::filesystem::remove(db_path, ec);
        ec.clear();
        std::filesystem::remove(std::filesystem::path(db_path).concat("-wal"), ec);
        ec.clear();
        std::filesystem::remove(std::filesystem::path(db_path).concat("-shm"), ec);
    }

    std::filesystem::path path_;
};

ElementId Id(std::uint8_t first, std::uint8_t last = 0x01) {
    ElementId id;
    id.bytes[0] = first;
    id.bytes[15] = last;
    return id;
}

StraightWall MakeWall(const ElementId& id, const ElementId& level_id, double length = 5.0) {
    return StraightWall{.id = id,
                        .level_id = level_id,
                        .start = Point2D{0.0, 0.0},
                        .end = Point2D{length, 0.0},
                        .thickness = 0.2,
                        .height = 3.0,
                        .base_offset = 0.0};
}

Door MakeDoor(const ElementId& id, const ElementId& host, double center_u = 1.5, double width = 0.9,
              double height = 2.1) {
    return Door{
        .id = id, .host_wall_id = host, .center_u = center_u, .width = width, .height = height};
}

Window MakeWindow(const ElementId& id, const ElementId& host, double center_u = 3.5,
                  double width = 1.2, double height = 1.0, double sill_height = 0.9) {
    return Window{.id = id,
                  .host_wall_id = host,
                  .center_u = center_u,
                  .width = width,
                  .height = height,
                  .sill_height = sill_height};
}

void RequireOk(const DocumentResult result) {
    INFO(bim::document::ToString(result.code));
    REQUIRE(result.ok());
}

void RequireLifecycleOk(const DocumentLifecycleResult result) {
    INFO(bim::document::ToString(result.code));
    REQUIRE(result.ok());
}

std::vector<JournalTransaction> ReadJournal(const std::filesystem::path& path) {
    SqliteConnection connection;
    REQUIRE(SqliteConnection::OpenFileWithPolicy(path, connection).ok());
    std::vector<JournalTransaction> journal;
    REQUIRE(bim::persistence::detail::ReadJournalTransactions(connection.handle(), journal).ok());
    return journal;
}

void RunRaw(const std::filesystem::path& path, std::string_view sql) {
    SqliteConnection connection;
    REQUIRE(SqliteConnection::OpenFileWithPolicy(path, connection).ok());
    SqliteStatement statement;
    INFO(std::string(sql));
    REQUIRE(SqliteStatement::Prepare(connection.handle(), sql, statement).ok());
    bool has_row = false;
    REQUIRE(statement.Step(has_row).ok());
}

std::vector<std::byte> BytesOf(const ElementId& id) {
    std::vector<std::byte> bytes;
    for (const std::uint8_t byte : id.bytes) {
        bytes.push_back(static_cast<std::byte>(byte));
    }
    return bytes;
}

// The transaction is exactly one record of `kind` over the 16 bytes of `target`.
void RequireOneRecord(const JournalTransaction& transaction, std::string_view kind,
                      const ElementId& target) {
    INFO(transaction.id);
    REQUIRE(transaction.records.size() == 1);
    REQUIRE(transaction.records[0].kind == kind);
    REQUIRE(transaction.records[0].payload.size() == 16);
    REQUIRE(transaction.records[0].payload == BytesOf(target));
}

// Canonical lowercase UUID-v4 text: 36 characters, hyphens at 8/13/18/23,
// version nibble 4, variant nibble one of 8, 9, a, b.
bool IsCanonicalUuidV4(const std::string& text) {
    if (text.size() != 36) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') {
                return false;
            }
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    if (text[14] != '4') {
        return false;
    }
    const char variant = text[19];
    return variant == '8' || variant == '9' || variant == 'a' || variant == 'b';
}

} // namespace

TEST_CASE(
    "each production mutation prepares exactly one transaction with the frozen kind and payload",
    "[p1_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    Document document;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    const ElementId doomed = Id(0x32);

    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireOk(document.AddStraightWall(MakeWall(wall, level)));
    RequireOk(document.AddStraightWall(MakeWall(doomed, level, 7.0)));
    RequireOk(document.UpdateLevelElevation(level, 2.0));
    RequireOk(document.UpdateStraightWall(MakeWall(wall, level, 6.0)));
    RequireOk(document.DeleteElement(doomed));
    RequireLifecycleOk(document.Save(db_path.path()));

    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    REQUIRE(journal.size() == 6); // one per successful mutation, oldest first
    RequireOneRecord(journal[0], kAddLevel, level);
    RequireOneRecord(journal[1], kAddStraightWall, wall);
    RequireOneRecord(journal[2], kAddStraightWall, doomed);
    RequireOneRecord(journal[3], kUpdateLevelElevation, level);
    RequireOneRecord(journal[4], kUpdateStraightWall, wall);
    RequireOneRecord(journal[5], kDeleteElement, doomed);
}

TEST_CASE("transaction ids are canonical lowercase UUID-v4 text and are all distinct",
          "[p1_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    Document document;
    const ElementId level = Id(0x10);
    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    for (std::uint8_t i = 0; i < 20; ++i) {
        RequireOk(
            document.AddStraightWall(MakeWall(Id(static_cast<std::uint8_t>(0x40 + i)), level)));
    }
    for (std::uint8_t i = 0; i < 10; ++i) {
        RequireOk(document.UpdateLevelElevation(level, static_cast<double>(i)));
    }
    RequireLifecycleOk(document.Save(db_path.path()));

    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    REQUIRE(journal.size() == 31);
    std::set<std::string> seen;
    for (const JournalTransaction& transaction : journal) {
        INFO(transaction.id);
        REQUIRE(IsCanonicalUuidV4(transaction.id));
        REQUIRE(seen.insert(transaction.id).second);
    }
    // The transaction id is independent of the affected ElementId.
    for (const JournalTransaction& transaction : journal) {
        REQUIRE(transaction.id != bim::model::ToString(level));
    }
}

TEST_CASE("failed mutations prepare no transaction", "[p1_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    Document document;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    constexpr double kHuge = 1.7e308;

    // On an empty document every one of these fails; none may leave a record.
    REQUIRE_FALSE(document.AddStraightWall(MakeWall(wall, level)).ok());    // LevelNotFound
    REQUIRE_FALSE(document.UpdateLevelElevation(level, 1.0).ok());          // ElementNotFound
    REQUIRE_FALSE(document.UpdateStraightWall(MakeWall(wall, level)).ok()); // ElementNotFound
    REQUIRE_FALSE(document.DeleteElement(level).ok());                      // ElementNotFound
    REQUIRE_FALSE(document.AddLevel(Level{.id = ElementId{}, .elevation = 0}).ok()); // invalid id
    RequireLifecycleOk(document.Save(db_path.path()));
    REQUIRE(ReadJournal(db_path.path()).empty());

    // Now a model with exactly two successful mutations, then a barrage of failures.
    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireOk(document.AddStraightWall(MakeWall(wall, level)));

    REQUIRE(document.AddLevel(Level{.id = level, .elevation = 5.0}).code ==
            DocumentResultCode::DuplicateElementId);
    REQUIRE(document.AddStraightWall(MakeWall(wall, level)).code ==
            DocumentResultCode::DuplicateElementId);
    REQUIRE(document.AddStraightWall(MakeWall(Id(0x32), Id(0x99))).code ==
            DocumentResultCode::LevelNotFound);
    REQUIRE(document.AddLevel(Level{.id = Id(0x11), .elevation = std::nan("")}).code ==
            DocumentResultCode::InvalidElement);
    REQUIRE(document.UpdateLevelElevation(wall, 1.0).code ==
            DocumentResultCode::ElementKindMismatch);
    REQUIRE(document.UpdateStraightWall(MakeWall(level, level)).code ==
            DocumentResultCode::ElementKindMismatch);
    RequireOk(document.AddLevel(Level{.id = Id(0x12), .elevation = 9.0}));
    REQUIRE(document.UpdateStraightWall(MakeWall(wall, Id(0x12))).code ==
            DocumentResultCode::RehostNotAllowed);
    REQUIRE(document.DeleteElement(level).code == DocumentResultCode::ElementHasDependents);
    REQUIRE(document.DeleteElement(Id(0x77)).code == DocumentResultCode::ElementNotFound);
    REQUIRE(document
                .AddStraightWall(StraightWall{.id = Id(0x34),
                                              .level_id = level,
                                              .start = Point2D{-kHuge, 0.0},
                                              .end = Point2D{kHuge, 0.0},
                                              .thickness = 0.2,
                                              .height = 3.0,
                                              .base_offset = 0.0})
                .code == DocumentResultCode::DerivedGeometryInvalid);
    REQUIRE(document.UpdateLevelElevation(level, std::nan("")).code ==
            DocumentResultCode::InvalidElement);

    RequireLifecycleOk(document.Save(db_path.path()));
    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    // add level, add wall, and the one successful "add level 0x12" - nothing else.
    REQUIRE(journal.size() == 3);
    RequireOneRecord(journal[0], kAddLevel, level);
    RequireOneRecord(journal[1], kAddStraightWall, wall);
    RequireOneRecord(journal[2], kAddLevel, Id(0x12));
}

TEST_CASE("a successful save clears the queue and history accumulates across saves",
          "[p1_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    Document document;
    const ElementId level = Id(0x10);

    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireLifecycleOk(document.Save(db_path.path()));
    REQUIRE(ReadJournal(db_path.path()).size() == 1);

    // Saving again with nothing pending adds nothing, however often it happens.
    RequireLifecycleOk(document.Save(db_path.path()));
    RequireLifecycleOk(document.Save(db_path.path()));
    const std::vector<JournalTransaction> after_idle_saves = ReadJournal(db_path.path());
    REQUIRE(after_idle_saves.size() == 1);

    RequireOk(document.AddStraightWall(MakeWall(Id(0x31), level)));
    RequireOk(document.UpdateLevelElevation(level, 1.5));
    RequireLifecycleOk(document.Save(db_path.path()));
    const std::vector<JournalTransaction> after_second = ReadJournal(db_path.path());
    REQUIRE(after_second.size() == 3);
    // Old history is preserved verbatim and in place; the new ones follow it.
    REQUIRE(after_second[0].id == after_idle_saves[0].id);
    RequireOneRecord(after_second[0], kAddLevel, level);
    RequireOneRecord(after_second[1], kAddStraightWall, Id(0x31));
    RequireOneRecord(after_second[2], kUpdateLevelElevation, level);

    RequireOk(document.DeleteElement(Id(0x31)));
    RequireLifecycleOk(document.Save(db_path.path()));
    const std::vector<JournalTransaction> after_third = ReadJournal(db_path.path());
    REQUIRE(after_third.size() == 4);
    for (std::size_t i = 0; i < after_second.size(); ++i) {
        REQUIRE(after_third[i].id == after_second[i].id);
    }
    RequireOneRecord(after_third[3], kDeleteElement, Id(0x31));
}

TEST_CASE("open and save create no journal records", "[p1_t004][journal_coordination]") {
    const TempDatabasePath first;
    const TempDatabasePath second;
    Document original;
    const ElementId level = Id(0x10);
    RequireOk(original.AddLevel(Level{.id = level, .elevation = 1.0}));
    RequireOk(original.AddStraightWall(MakeWall(Id(0x31), level)));
    RequireLifecycleOk(original.Save(first.path()));
    const std::vector<JournalTransaction> saved = ReadJournal(first.path());
    REQUIRE(saved.size() == 2);

    // Reopening a populated document builds the whole model but prepares nothing:
    // saving it elsewhere writes an empty journal, and saving it back over the same
    // file leaves the journal exactly as it was.
    Document reopened;
    RequireLifecycleOk(Document::Open(first.path(), reopened));
    RequireLifecycleOk(reopened.Save(second.path()));
    REQUIRE(ReadJournal(second.path()).empty());
    RequireLifecycleOk(reopened.Save(first.path()));
    const std::vector<JournalTransaction> resaved = ReadJournal(first.path());
    REQUIRE(resaved.size() == saved.size());
    for (std::size_t i = 0; i < saved.size(); ++i) {
        REQUIRE(resaved[i].id == saved[i].id);
        REQUIRE(resaved[i].records.size() == saved[i].records.size());
        REQUIRE(resaved[i].records[0].kind == saved[i].records[0].kind);
        REQUIRE(resaved[i].records[0].payload == saved[i].records[0].payload);
    }

    // A failed Open prepares nothing either: the target keeps what it had.
    Document target;
    RequireOk(target.AddLevel(Level{.id = Id(0x50), .elevation = 0.0}));
    const TempDatabasePath missing;
    REQUIRE_FALSE(Document::Open(missing.path(), target).ok());
    RequireLifecycleOk(target.Save(second.path()));
    const std::vector<JournalTransaction> target_journal = ReadJournal(second.path());
    REQUIRE(target_journal.size() == 1);
    RequireOneRecord(target_journal[0], kAddLevel, Id(0x50));
}

TEST_CASE("a mutation after open appends after the old history",
          "[p1_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    const ElementId level = Id(0x10);
    {
        Document original;
        RequireOk(original.AddLevel(Level{.id = level, .elevation = 0.0}));
        RequireOk(original.AddStraightWall(MakeWall(Id(0x31), level)));
        RequireLifecycleOk(original.Save(db_path.path()));
    }
    const std::vector<JournalTransaction> history = ReadJournal(db_path.path());
    REQUIRE(history.size() == 2);

    Document reopened;
    RequireLifecycleOk(Document::Open(db_path.path(), reopened));
    RequireOk(reopened.UpdateStraightWall(MakeWall(Id(0x31), level, 8.0)));
    RequireOk(reopened.AddStraightWall(MakeWall(Id(0x32), level)));
    RequireLifecycleOk(reopened.Save(db_path.path()));

    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    REQUIRE(journal.size() == 4);
    REQUIRE(journal[0].id == history[0].id);
    REQUIRE(journal[1].id == history[1].id);
    RequireOneRecord(journal[2], kUpdateStraightWall, Id(0x31));
    RequireOneRecord(journal[3], kAddStraightWall, Id(0x32));
}

TEST_CASE("a failed save keeps the whole queue pending for the next save",
          "[p1_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    const ElementId level = Id(0x10);
    Document document;
    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireLifecycleOk(document.Save(db_path.path()));

    RequireOk(document.AddStraightWall(MakeWall(Id(0x31), level)));
    RequireOk(document.UpdateLevelElevation(level, 4.0));

    // Make the next save fail by pointing it at a path that cannot be a database.
    std::error_code ec;
    const std::filesystem::path blocked =
        std::filesystem::temp_directory_path() / "bim_p1_t004_no_such_directory" / "doc.db";
    REQUIRE_FALSE(document.Save(blocked).ok());
    REQUIRE_FALSE(std::filesystem::exists(blocked, ec));

    // The durable file was not touched by the failed attempt ...
    REQUIRE(ReadJournal(db_path.path()).size() == 1);
    // ... and both prepared transactions are still pending: the real save writes them.
    RequireLifecycleOk(document.Save(db_path.path()));
    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    REQUIRE(journal.size() == 3);
    RequireOneRecord(journal[1], kAddStraightWall, Id(0x31));
    RequireOneRecord(journal[2], kUpdateLevelElevation, level);
}

TEST_CASE("the journal is not authority and is never replayed", "[p1_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    const ElementId level = Id(0x10);
    Document original;
    RequireOk(original.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireOk(original.AddStraightWall(MakeWall(Id(0x31), level)));
    RequireOk(original.AddStraightWall(MakeWall(Id(0x32), level)));
    RequireOk(original.UpdateLevelElevation(level, 3.5));
    RequireOk(original.DeleteElement(Id(0x32)));
    RequireLifecycleOk(original.Save(db_path.path()));
    REQUIRE(ReadJournal(db_path.path()).size() == 5);

    const auto expected_levels = original.ListLevels();
    const auto expected_walls = original.ListStraightWalls();

    // A journal that disagrees with the snapshot (here: every record deleted) does
    // not change what Open builds. The snapshot alone defines the document.
    RunRaw(db_path.path(), "DELETE FROM journal_entries;");
    RunRaw(db_path.path(), "DELETE FROM journal_transactions;");
    Document reopened;
    RequireLifecycleOk(Document::Open(db_path.path(), reopened));
    REQUIRE(reopened.ListLevels() == expected_levels);
    REQUIRE(reopened.ListStraightWalls() == expected_walls);
    REQUIRE(ReadJournal(db_path.path()).empty());

    // Opening did not replay or rewrite anything.
    RequireLifecycleOk(reopened.Save(db_path.path()));
    REQUIRE(ReadJournal(db_path.path()).empty());
}

// ----------------------------------------------------------------------------
// P1-VS2-T004: hosted elements
// ----------------------------------------------------------------------------

TEST_CASE("each hosted mutation prepares exactly one transaction with its kind and payload",
          "[p1_vs2_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    Document document;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    const ElementId door = Id(0x51);
    const ElementId window = Id(0x61);
    const ElementId second_door = Id(0x52);
    const ElementId second_window = Id(0x62);

    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireOk(document.AddStraightWall(MakeWall(wall, level, 8.0)));
    RequireOk(document.AddDoor(MakeDoor(door, wall)));
    RequireOk(document.AddWindow(MakeWindow(window, wall)));
    RequireOk(document.UpdateDoor(MakeDoor(door, wall, 1.6)));
    RequireOk(document.UpdateWindow(MakeWindow(window, wall, 3.6)));
    RequireOk(document.AddDoor(MakeDoor(second_door, wall, 5.5)));
    RequireOk(document.AddWindow(MakeWindow(second_window, wall, 7.0, 0.8)));
    RequireOk(document.DeleteElement(second_door));   // hosted delete: delete_element kind
    RequireOk(document.DeleteElement(second_window)); // hosted delete: delete_element kind
    RequireLifecycleOk(document.Save(db_path.path()));

    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    REQUIRE(journal.size() == 10); // one per successful mutation, oldest first
    RequireOneRecord(journal[0], kAddLevel, level);
    RequireOneRecord(journal[1], kAddStraightWall, wall);
    RequireOneRecord(journal[2], kAddDoor, door);
    RequireOneRecord(journal[3], kAddWindow, window);
    RequireOneRecord(journal[4], kUpdateDoor, door);
    RequireOneRecord(journal[5], kUpdateWindow, window);
    RequireOneRecord(journal[6], kAddDoor, second_door);
    RequireOneRecord(journal[7], kAddWindow, second_window);
    RequireOneRecord(journal[8], kDeleteElement, second_door);
    RequireOneRecord(journal[9], kDeleteElement, second_window);

    // The transaction ids are canonical, distinct and independent of the target.
    std::set<std::string> seen;
    for (const JournalTransaction& transaction : journal) {
        REQUIRE(IsCanonicalUuidV4(transaction.id));
        REQUIRE(seen.insert(transaction.id).second);
    }
    // The new kinds are new strings, distinct from each other and from the five
    // frozen kinds.
    const std::set<std::string_view> kinds = {
        kAddLevel, kUpdateLevelElevation, kAddStraightWall, kUpdateStraightWall, kDeleteElement,
        kAddDoor,  kUpdateDoor,           kAddWindow,       kUpdateWindow};
    REQUIRE(kinds.size() == 9);
}

TEST_CASE("rejected hosted mutations prepare no transaction",
          "[p1_vs2_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    Document document;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    const ElementId door = Id(0x51);
    const ElementId window = Id(0x61);

    // On an empty document every hosted mutation fails; none may leave a record.
    REQUIRE_FALSE(document.AddDoor(MakeDoor(door, wall)).ok());          // host wall not found
    REQUIRE_FALSE(document.AddWindow(MakeWindow(window, wall)).ok());    // host wall not found
    REQUIRE_FALSE(document.UpdateDoor(MakeDoor(door, wall)).ok());       // ElementNotFound
    REQUIRE_FALSE(document.UpdateWindow(MakeWindow(window, wall)).ok()); // ElementNotFound
    REQUIRE_FALSE(document.DeleteElement(door).ok());                    // ElementNotFound
    RequireLifecycleOk(document.Save(db_path.path()));
    REQUIRE(ReadJournal(db_path.path()).empty());

    // A model with exactly four successful mutations, then a barrage of rejections.
    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireOk(document.AddStraightWall(MakeWall(wall, level, 6.0)));
    RequireOk(document.AddDoor(MakeDoor(door, wall)));            // spans u 1.05 .. 1.95
    RequireOk(document.AddWindow(MakeWindow(window, wall, 4.0))); // spans u 3.4 .. 4.6

    REQUIRE(document.AddDoor(MakeDoor(door, wall, 5.0)).code ==
            DocumentResultCode::DuplicateElementId);
    REQUIRE(document.AddWindow(MakeWindow(door, wall, 5.0)).code ==
            DocumentResultCode::DuplicateElementId); // an id used by another kind
    REQUIRE(document.AddDoor(MakeDoor(Id(0x53), Id(0x99))).code ==
            DocumentResultCode::ElementNotFound); // missing host
    REQUIRE(document.AddDoor(MakeDoor(Id(0x53), level)).code ==
            DocumentResultCode::ElementKindMismatch); // host is a Level
    REQUIRE(document.AddWindow(MakeWindow(Id(0x63), door)).code ==
            DocumentResultCode::ElementKindMismatch); // host is a Door
    REQUIRE(document.AddDoor(MakeDoor(Id(0x53), wall, 1.5, 0.0)).code ==
            DocumentResultCode::InvalidElement); // zero width
    REQUIRE(document.AddWindow(MakeWindow(Id(0x63), wall, 5.0, 0.4, 0.5, 0.0)).code ==
            DocumentResultCode::InvalidElement); // zero sill height
    REQUIRE(document.AddDoor(MakeDoor(Id(0x53), wall, 0.3, 1.0)).code ==
            DocumentResultCode::HostedOpeningOutOfBounds); // overhangs the wall start
    REQUIRE(document.AddWindow(MakeWindow(Id(0x63), wall, 5.9, 0.8)).code ==
            DocumentResultCode::HostedOpeningOutOfBounds); // overhangs the wall end
    REQUIRE(document.AddDoor(MakeDoor(Id(0x53), wall, 5.0, 0.6, 3.0)).code ==
            DocumentResultCode::HostedOpeningOutOfBounds); // as tall as the wall
    REQUIRE(document.AddDoor(MakeDoor(Id(0x53), wall, 1.5, 0.9)).code ==
            DocumentResultCode::HostedOpeningConflict); // overlaps Door 0x51
    REQUIRE(document.AddWindow(MakeWindow(Id(0x63), wall, 4.5, 0.4, 0.5, 0.5)).code ==
            DocumentResultCode::HostedOpeningConflict); // overlaps Window 0x61
    REQUIRE(document.UpdateDoor(MakeDoor(door, wall, 4.0)).code ==
            DocumentResultCode::HostedOpeningConflict); // update moves onto Window 0x61
    REQUIRE(document.UpdateWindow(MakeWindow(window, wall, 9.0)).code ==
            DocumentResultCode::HostedOpeningOutOfBounds);
    REQUIRE(document.UpdateDoor(MakeDoor(door, Id(0x99))).code ==
            DocumentResultCode::RehostNotAllowed); // the host never changes
    REQUIRE(document.UpdateDoor(MakeDoor(window, wall)).code ==
            DocumentResultCode::ElementKindMismatch); // the id names a Window
    REQUIRE(document.UpdateWindow(MakeWindow(door, wall)).code ==
            DocumentResultCode::ElementKindMismatch); // the id names a Door
    REQUIRE(document.DeleteElement(wall).code == DocumentResultCode::ElementHasDependents);
    REQUIRE(document.DeleteElement(Id(0x77)).code == DocumentResultCode::ElementNotFound);
    // A wall edit that would strand a hosted child is rejected as a whole.
    REQUIRE(document.UpdateStraightWall(MakeWall(wall, level, 3.0)).code ==
            DocumentResultCode::HostedOpeningOutOfBounds);

    RequireLifecycleOk(document.Save(db_path.path()));
    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    // Level, wall, Door, Window - and nothing from the rejected barrage.
    REQUIRE(journal.size() == 4);
    RequireOneRecord(journal[0], kAddLevel, level);
    RequireOneRecord(journal[1], kAddStraightWall, wall);
    RequireOneRecord(journal[2], kAddDoor, door);
    RequireOneRecord(journal[3], kAddWindow, window);
}

TEST_CASE("open and save create no journal records for a hosted document",
          "[p1_vs2_t004][journal_coordination]") {
    const TempDatabasePath first;
    const TempDatabasePath second;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    Document original;
    RequireOk(original.AddLevel(Level{.id = level, .elevation = 1.0}));
    RequireOk(original.AddStraightWall(MakeWall(wall, level, 8.0)));
    RequireOk(original.AddDoor(MakeDoor(Id(0x51), wall)));
    RequireOk(original.AddWindow(MakeWindow(Id(0x61), wall)));
    RequireLifecycleOk(original.Save(first.path()));
    const std::vector<JournalTransaction> saved = ReadJournal(first.path());
    REQUIRE(saved.size() == 4);

    // Reopening builds the whole hosted model but prepares nothing: saving it
    // elsewhere writes an empty journal, and saving it back over the same file
    // leaves the journal exactly as it was.
    Document reopened;
    RequireLifecycleOk(Document::Open(first.path(), reopened));
    REQUIRE(reopened.ListDoors().size() == 1);
    REQUIRE(reopened.ListWindows().size() == 1);
    RequireLifecycleOk(reopened.Save(second.path()));
    REQUIRE(ReadJournal(second.path()).empty());
    RequireLifecycleOk(reopened.Save(first.path()));
    const std::vector<JournalTransaction> resaved = ReadJournal(first.path());
    REQUIRE(resaved.size() == saved.size());
    for (std::size_t i = 0; i < saved.size(); ++i) {
        REQUIRE(resaved[i].id == saved[i].id);
        REQUIRE(resaved[i].records[0].kind == saved[i].records[0].kind);
        REQUIRE(resaved[i].records[0].payload == saved[i].records[0].payload);
    }

    // A failed Open of a hosted file prepares nothing either: the target keeps its
    // own single pending transaction.
    {
        SqliteConnection connection;
        REQUIRE(SqliteConnection::OpenFileWithPolicy(second.path(), connection).ok());
        const std::vector<std::string> damage = {"PRAGMA foreign_keys = OFF;",
                                                 "UPDATE doors SET width = 100.0;"};
        for (const std::string& sql : damage) {
            SqliteStatement statement;
            INFO(sql);
            REQUIRE(SqliteStatement::Prepare(connection.handle(), sql, statement).ok());
            bool has_row = false;
            REQUIRE(statement.Step(has_row).ok());
        }
    }
    Document target;
    RequireOk(target.AddLevel(Level{.id = Id(0x50), .elevation = 0.0}));
    REQUIRE_FALSE(Document::Open(second.path(), target).ok());
    const TempDatabasePath third;
    RequireLifecycleOk(target.Save(third.path()));
    const std::vector<JournalTransaction> target_journal = ReadJournal(third.path());
    REQUIRE(target_journal.size() == 1);
    RequireOneRecord(target_journal[0], kAddLevel, Id(0x50));
}

TEST_CASE("a hosted mutation after open appends after the old history",
          "[p1_vs2_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    {
        Document original;
        RequireOk(original.AddLevel(Level{.id = level, .elevation = 0.0}));
        RequireOk(original.AddStraightWall(MakeWall(wall, level, 8.0)));
        RequireOk(original.AddDoor(MakeDoor(Id(0x51), wall)));
        RequireLifecycleOk(original.Save(db_path.path()));
    }
    const std::vector<JournalTransaction> history = ReadJournal(db_path.path());
    REQUIRE(history.size() == 3);

    Document reopened;
    RequireLifecycleOk(Document::Open(db_path.path(), reopened));
    RequireOk(reopened.UpdateDoor(MakeDoor(Id(0x51), wall, 1.7)));
    RequireOk(reopened.AddWindow(MakeWindow(Id(0x61), wall)));
    RequireOk(reopened.DeleteElement(Id(0x51)));
    RequireLifecycleOk(reopened.Save(db_path.path()));

    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    REQUIRE(journal.size() == 6);
    for (std::size_t i = 0; i < history.size(); ++i) {
        REQUIRE(journal[i].id == history[i].id);
    }
    RequireOneRecord(journal[3], kUpdateDoor, Id(0x51));
    RequireOneRecord(journal[4], kAddWindow, Id(0x61));
    RequireOneRecord(journal[5], kDeleteElement, Id(0x51));
}

TEST_CASE("a failed save keeps the hosted queue pending for the next save",
          "[p1_vs2_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    Document document;
    RequireOk(document.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireOk(document.AddStraightWall(MakeWall(wall, level, 8.0)));
    RequireLifecycleOk(document.Save(db_path.path()));

    RequireOk(document.AddDoor(MakeDoor(Id(0x51), wall)));
    RequireOk(document.AddWindow(MakeWindow(Id(0x61), wall)));

    const std::filesystem::path blocked =
        std::filesystem::temp_directory_path() / "bim_p1_vs2_t004_no_such_directory" / "doc.db";
    REQUIRE_FALSE(document.Save(blocked).ok());
    // The durable file was not touched by the failed attempt ...
    REQUIRE(ReadJournal(db_path.path()).size() == 2);
    // ... and both prepared hosted transactions are still pending.
    RequireLifecycleOk(document.Save(db_path.path()));
    const std::vector<JournalTransaction> journal = ReadJournal(db_path.path());
    REQUIRE(journal.size() == 4);
    RequireOneRecord(journal[2], kAddDoor, Id(0x51));
    RequireOneRecord(journal[3], kAddWindow, Id(0x61));
}

TEST_CASE("the journal is not authority for hosted elements either",
          "[p1_vs2_t004][journal_coordination]") {
    const TempDatabasePath db_path;
    const ElementId level = Id(0x10);
    const ElementId wall = Id(0x31);
    Document original;
    RequireOk(original.AddLevel(Level{.id = level, .elevation = 0.0}));
    RequireOk(original.AddStraightWall(MakeWall(wall, level, 8.0)));
    RequireOk(original.AddDoor(MakeDoor(Id(0x51), wall)));
    RequireOk(original.AddWindow(MakeWindow(Id(0x61), wall)));
    RequireOk(original.AddDoor(MakeDoor(Id(0x52), wall, 6.0)));
    RequireOk(original.DeleteElement(Id(0x52)));
    RequireLifecycleOk(original.Save(db_path.path()));
    REQUIRE(ReadJournal(db_path.path()).size() == 6);

    const std::vector<Door> expected_doors = original.ListDoors();
    const std::vector<Window> expected_windows = original.ListWindows();

    // A journal that disagrees with the snapshot (every record deleted) does not
    // change what Open builds: the snapshot alone defines the document.
    RunRaw(db_path.path(), "DELETE FROM journal_entries;");
    RunRaw(db_path.path(), "DELETE FROM journal_transactions;");
    Document reopened;
    RequireLifecycleOk(Document::Open(db_path.path(), reopened));
    REQUIRE(reopened.ListDoors() == expected_doors);
    REQUIRE(reopened.ListWindows() == expected_windows);
    REQUIRE(expected_doors.size() == 1);
    REQUIRE(ReadJournal(db_path.path()).empty());

    // Opening replayed and rewrote nothing.
    RequireLifecycleOk(reopened.Save(db_path.path()));
    REQUIRE(ReadJournal(db_path.path()).empty());
}
