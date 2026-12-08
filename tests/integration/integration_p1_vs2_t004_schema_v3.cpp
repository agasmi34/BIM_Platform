// P1-VS2-T004 Persistence Schema v3 - schema authority, bootstrap, migration,
// durable-validation and document-store proof for hosted Doors and Windows.
//
// Schema v3 keeps the frozen journal tables and the schema-v2 Level and
// StraightWall tables, widens elements.element_type to the four codes
// (1 Level, 2 StraightWall, 3 Door, 4 Window) and adds the doors and windows
// tables whose host_wall_id is a foreign key to straight_walls. This file proves:
//
//   - the direct, atomic 0 -> 3 bootstrap and the atomic 1 -> 3 and 2 -> 3
//     migrations (journal bytes / order, Levels and Walls preserved, full
//     rollback on any failure, the rejection of a v0 file with a user table);
//   - the complete-v3 validation (exact table set, exact DDL, version authority);
//   - the schema's own integrity rules (codes, one global id namespace, host FKs);
//   - the public document store (bim/persistence/document_store.hpp): Save / Load
//     of all four kinds, deterministic ElementId order, canonical id enforcement
//     and rejection of every inconsistent durable content. These store-level
//     validation proofs moved here from the schema-v2 test, extended to Doors and
//     Windows, because the store now speaks schema v3.
//
// Reaches the private bim::persistence::detail surfaces through file-relative
// quoted includes into src/persistence/src/detail/, exactly as the earlier
// persistence tests do: no public persistence header exposes any of that.
#include "../../src/persistence/src/detail/journal_store.hpp"
#include "../../src/persistence/src/detail/schema_v1.hpp"
#include "../../src/persistence/src/detail/schema_v2.hpp"
#include "../../src/persistence/src/detail/schema_v3.hpp"
#include "../../src/persistence/src/detail/sqlite_connection.hpp"
#include "../../src/persistence/src/detail/sqlite_statement.hpp"

#include "bim/foundation/status.hpp"
#include "bim/model/element_id.hpp"
#include "bim/persistence/document_store.hpp"
#include "bim/transactions/journal.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using bim::model::Door;
using bim::model::ElementId;
using bim::model::Level;
using bim::model::Point2D;
using bim::model::StraightWall;
using bim::model::Window;
using bim::persistence::DocumentSnapshot;
using bim::persistence::detail::SqliteConnection;
using bim::persistence::detail::SqliteStatement;
using bim::transactions::JournalRecord;
using bim::transactions::JournalTransaction;

// RAII owner of a unique, OS-temp-dir-based (never source-tree) database path.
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
        name << "bim_p1_vs2_t004_schema_v3_" << now_ticks << "_" << unique << ".db";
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

// --- raw SQL helpers (test-only; every statement is a fixed string) ---------

bim::foundation::Status Exec(sqlite3* db, std::string_view sql) {
    SqliteStatement statement;
    bim::foundation::Status status = SqliteStatement::Prepare(db, sql, statement);
    if (!status.ok()) {
        return status;
    }
    bool has_row = false;
    return statement.Step(has_row);
}

std::int64_t ScalarInt64(sqlite3* db, std::string_view sql) {
    SqliteStatement statement;
    REQUIRE(SqliteStatement::Prepare(db, sql, statement).ok());
    bool has_row = false;
    REQUIRE(statement.Step(has_row).ok());
    REQUIRE(has_row);
    return statement.ColumnInt64(0);
}

// The first column of every row, as text, in statement order.
std::vector<std::string> Rows(sqlite3* db, std::string_view sql) {
    SqliteStatement statement;
    REQUIRE(SqliteStatement::Prepare(db, sql, statement).ok());
    std::vector<std::string> rows;
    for (;;) {
        bool has_row = false;
        REQUIRE(statement.Step(has_row).ok());
        if (!has_row) {
            break;
        }
        rows.push_back(statement.ColumnText(0));
    }
    return rows;
}

std::vector<std::string> UserTables(sqlite3* db) {
    return Rows(db, "SELECT name FROM sqlite_master WHERE type='table' AND "
                    "substr(name,1,7) <> 'sqlite_' ORDER BY name ASC;");
}

const std::vector<std::string> kV1Tables = {"journal_entries", "journal_transactions"};
const std::vector<std::string> kV2Tables = {"document_metadata",    "elements", "journal_entries",
                                            "journal_transactions", "levels",   "straight_walls"};
const std::vector<std::string> kV3Tables = {
    "document_metadata",    "doors",  "elements",       "journal_entries",
    "journal_transactions", "levels", "straight_walls", "windows"};

// Opens a raw connection with the frozen file runtime policy (foreign keys ON,
// WAL, synchronous FULL) without touching the schema.
SqliteConnection OpenRaw(const std::filesystem::path& path) {
    SqliteConnection connection;
    REQUIRE(SqliteConnection::OpenFileWithPolicy(path, connection).ok());
    return connection;
}

// Runs fixed statements on a raw connection with foreign-key enforcement OFF, so
// a test can write the deliberately inconsistent durable content that only a
// corrupted or hand-edited file could hold.
void Tamper(const std::filesystem::path& path, const std::vector<std::string>& statements) {
    SqliteConnection connection = OpenRaw(path);
    REQUIRE(Exec(connection.handle(), "PRAGMA foreign_keys = OFF;").ok());
    for (const std::string& sql : statements) {
        INFO(sql);
        REQUIRE(Exec(connection.handle(), sql).ok());
    }
}

std::int64_t ReadUserVersionRaw(const std::filesystem::path& path) {
    SqliteConnection connection = OpenRaw(path);
    return ScalarInt64(connection.handle(), "PRAGMA user_version;");
}

std::vector<std::string> UserTablesRaw(const std::filesystem::path& path) {
    SqliteConnection connection = OpenRaw(path);
    return UserTables(connection.handle());
}

std::vector<JournalTransaction> ReadJournalRaw(const std::filesystem::path& path) {
    SqliteConnection connection = OpenRaw(path);
    std::vector<JournalTransaction> journal;
    REQUIRE(bim::persistence::detail::ReadJournalTransactions(connection.handle(), journal).ok());
    return journal;
}

// A deterministic text dump of the BIM state, so "unchanged" is a plain equality.
std::vector<std::string> DumpBim(sqlite3* db, bool with_hosted) {
    std::vector<std::string> dump;
    const auto append = [&](std::string_view sql) {
        for (std::string& row : Rows(db, sql)) {
            dump.push_back(std::move(row));
        }
    };
    append("SELECT 'e|' || element_id || '|' || element_type FROM elements ORDER BY element_id;");
    append("SELECT 'l|' || element_id || '|' || printf('%.17g', elevation) FROM levels ORDER BY "
           "element_id;");
    append("SELECT 'w|' || element_id || '|' || level_id || '|' || printf('%.17g|%.17g|%.17g|%.17g|"
           "%.17g|%.17g|%.17g', start_x, start_y, end_x, end_y, thickness, base_offset, height) "
           "FROM straight_walls ORDER BY element_id;");
    if (with_hosted) {
        append("SELECT 'd|' || element_id || '|' || host_wall_id || '|' || printf('%.17g|%.17g|"
               "%.17g', center_u, width, height) FROM doors ORDER BY element_id;");
        append("SELECT 'n|' || element_id || '|' || host_wall_id || '|' || printf('%.17g|%.17g|"
               "%.17g|%.17g', center_u, width, height, sill_height) FROM windows ORDER BY "
               "element_id;");
    }
    append("SELECT 'm|' || singleton || '|' || format_tag FROM document_metadata;");
    return dump;
}

std::vector<std::string> DumpBimRaw(const std::filesystem::path& path, bool with_hosted) {
    SqliteConnection connection = OpenRaw(path);
    return DumpBim(connection.handle(), with_hosted);
}

// --- model / journal samples -------------------------------------------------

ElementId Id(std::uint8_t first, std::uint8_t last = 0x01) {
    ElementId id;
    id.bytes[0] = first;
    id.bytes[15] = last;
    return id;
}

std::string IdText(const ElementId& id) {
    return bim::model::ToString(id);
}

std::string Quoted(const ElementId& id) {
    return "'" + IdText(id) + "'";
}

Level MakeLevel(const ElementId& id, double elevation) {
    return Level{.id = id, .elevation = elevation};
}

StraightWall MakeWall(const ElementId& id, const ElementId& level_id) {
    return StraightWall{.id = id,
                        .level_id = level_id,
                        .start = Point2D{1.0, 2.0},
                        .end = Point2D{7.5, -3.25},
                        .thickness = 0.25,
                        .height = 3.0,
                        .base_offset = -0.125};
}

Door MakeDoor(const ElementId& id, const ElementId& host, double center_u = 2.0, double width = 0.9,
              double height = 2.1) {
    return Door{
        .id = id, .host_wall_id = host, .center_u = center_u, .width = width, .height = height};
}

Window MakeWindow(const ElementId& id, const ElementId& host, double center_u = 4.0,
                  double width = 1.2, double height = 1.0, double sill_height = 0.9) {
    return Window{.id = id,
                  .host_wall_id = host,
                  .center_u = center_u,
                  .width = width,
                  .height = height,
                  .sill_height = sill_height};
}

JournalTransaction MakeTransaction(std::string id, std::string kind,
                                   std::vector<std::byte> payload) {
    JournalTransaction transaction;
    transaction.id = std::move(id);
    transaction.records.push_back(JournalRecord{std::move(kind), std::move(payload)});
    return transaction;
}

std::vector<std::byte> Bytes(std::initializer_list<int> values) {
    std::vector<std::byte> bytes;
    for (const int value : values) {
        bytes.push_back(static_cast<std::byte>(value));
    }
    return bytes;
}

bool SameJournal(const std::vector<JournalTransaction>& a,
                 const std::vector<JournalTransaction>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id || a[i].records.size() != b[i].records.size()) {
            return false;
        }
        for (std::size_t r = 0; r < a[i].records.size(); ++r) {
            if (a[i].records[r].kind != b[i].records[r].kind ||
                a[i].records[r].payload != b[i].records[r].payload) {
                return false;
            }
        }
    }
    return true;
}

std::vector<JournalTransaction> SampleJournal() {
    std::vector<JournalTransaction> journal;
    journal.push_back(MakeTransaction("legacy-tx-1", "legacy.kind.a", Bytes({0x00, 0x01, 0xFF})));
    JournalTransaction two;
    two.id = "legacy-tx-2";
    two.records.push_back(JournalRecord{"legacy.kind.b", Bytes({})});
    two.records.push_back(JournalRecord{"legacy.kind.c", Bytes({0x7F, 0x80})});
    journal.push_back(std::move(two));
    return journal;
}

// Builds a schema-v1 database holding `journal`, exactly as P0-T004 wrote them.
void MakeV1Database(const std::filesystem::path& path,
                    const std::vector<JournalTransaction>& journal) {
    SqliteConnection connection;
    REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV1(path, connection).ok());
    for (const JournalTransaction& transaction : journal) {
        REQUIRE(bim::persistence::detail::AppendJournalTransaction(connection.handle(), transaction)
                    .ok());
    }
}

// Builds a populated schema-v2 database (two Levels, two walls and `journal`)
// through the frozen v2 surface and fixed SQL only, never through the v3 store.
// Wall 0x40 is hosted by Level 0x10 and wall 0x30 by Level 0x20.
void MakeV2Database(const std::filesystem::path& path,
                    const std::vector<JournalTransaction>& journal) {
    SqliteConnection connection;
    REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(path, connection).ok());
    sqlite3* db = connection.handle();
    const std::string level_a = Quoted(Id(0x10));
    const std::string level_b = Quoted(Id(0x20));
    const std::string wall_a = Quoted(Id(0x40));
    const std::string wall_b = Quoted(Id(0x30));
    const std::vector<std::string> statements = {
        "INSERT INTO elements (element_id, element_type) VALUES (" + level_a + ", 1);",
        "INSERT INTO elements (element_id, element_type) VALUES (" + level_b + ", 1);",
        "INSERT INTO elements (element_id, element_type) VALUES (" + wall_a + ", 2);",
        "INSERT INTO elements (element_id, element_type) VALUES (" + wall_b + ", 2);",
        "INSERT INTO levels (element_id, elevation) VALUES (" + level_a + ", 3.5);",
        "INSERT INTO levels (element_id, elevation) VALUES (" + level_b + ", 0.0);",
        "INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, end_y, "
        "thickness, base_offset, height) VALUES (" +
            wall_a + ", " + level_a + ", 1.0, 2.0, 7.5, -3.25, 0.25, -0.125, 3.0);",
        "INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, end_y, "
        "thickness, base_offset, height) VALUES (" +
            wall_b + ", " + level_b + ", 1.0, 2.0, 7.5, -3.25, 0.25, -0.125, 3.0);",
    };
    for (const std::string& sql : statements) {
        INFO(sql);
        REQUIRE(Exec(db, sql).ok());
    }
    for (const JournalTransaction& transaction : journal) {
        REQUIRE(bim::persistence::detail::AppendJournalTransaction(db, transaction).ok());
    }
    REQUIRE(bim::persistence::detail::ValidateSchemaV2(db).ok());
}

// The v2 content MakeV2Database writes, as a snapshot.
DocumentSnapshot V2Snapshot() {
    DocumentSnapshot snapshot;
    snapshot.levels = {MakeLevel(Id(0x10), 3.5), MakeLevel(Id(0x20), 0.0)};
    snapshot.straight_walls = {MakeWall(Id(0x30), Id(0x20)), MakeWall(Id(0x40), Id(0x10))};
    return snapshot;
}

// Two Levels, two walls, two Doors and two Windows in one global namespace,
// listed in deliberately non-ascending order.
DocumentSnapshot SampleSnapshot() {
    DocumentSnapshot snapshot;
    snapshot.levels = {MakeLevel(Id(0x20), 0.0), MakeLevel(Id(0x10), 3.5)};
    snapshot.straight_walls = {MakeWall(Id(0x40), Id(0x10)), MakeWall(Id(0x30), Id(0x20))};
    snapshot.doors = {MakeDoor(Id(0x50), Id(0x40), 2.0, 0.9, 2.1),
                      MakeDoor(Id(0x45), Id(0x30), -1.0, 0.8, 2.0)};
    snapshot.windows = {MakeWindow(Id(0x60), Id(0x40), 4.0, 1.2, 1.0, 0.9),
                        MakeWindow(Id(0x55), Id(0x30), 1.5, 0.6, 0.5, 1.1)};
    return snapshot;
}

DocumentSnapshot SortedSampleSnapshot() {
    DocumentSnapshot snapshot = SampleSnapshot();
    const auto by_id = [](const auto& a, const auto& b) { return a.id < b.id; };
    std::sort(snapshot.levels.begin(), snapshot.levels.end(), by_id);
    std::sort(snapshot.straight_walls.begin(), snapshot.straight_walls.end(), by_id);
    std::sort(snapshot.doors.begin(), snapshot.doors.end(), by_id);
    std::sort(snapshot.windows.begin(), snapshot.windows.end(), by_id);
    return snapshot;
}

bool SameSnapshot(const DocumentSnapshot& a, const DocumentSnapshot& b) {
    return a.levels == b.levels && a.straight_walls == b.straight_walls && a.doors == b.doors &&
           a.windows == b.windows;
}

// Saves SampleSnapshot() (no pending journal) to a fresh v3 database.
void MakeSampleV3Database(const std::filesystem::path& path) {
    REQUIRE(bim::persistence::SaveDocument(path, SampleSnapshot(), {}).ok());
}

// A snapshot value no valid load can produce, used to prove an output argument is
// left unchanged by a rejected load.
DocumentSnapshot Sentinel() {
    DocumentSnapshot snapshot;
    snapshot.levels = {MakeLevel(Id(0x99), 42.0)};
    return snapshot;
}

bool IsSentinel(const DocumentSnapshot& out) {
    return out.levels.size() == 1 && out.levels[0] == MakeLevel(Id(0x99), 42.0) &&
           out.straight_walls.empty() && out.doors.empty() && out.windows.empty();
}

void RequireLoadRejected(const std::filesystem::path& path) {
    DocumentSnapshot out = Sentinel();
    const bim::foundation::Status status = bim::persistence::LoadDocument(path, out);
    INFO(status.message());
    REQUIRE_FALSE(status.ok());
    REQUIRE(IsSentinel(out));
}

// The durable file at `path` is not a valid v3 document for any store call.
void RequireStoreRejects(const std::filesystem::path& path) {
    RequireLoadRejected(path);
    REQUIRE_FALSE(bim::persistence::SaveDocument(path, SampleSnapshot(), {}).ok());
}

} // namespace

// ----------------------------------------------------------------------------
// version authority and bootstrap
// ----------------------------------------------------------------------------

TEST_CASE("an empty database bootstraps directly and atomically to complete schema v3",
          "[p1_vs2_t004][schema_v3]") {
    const TempDatabasePath db_path;
    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), connection).ok());
        sqlite3* db = connection.handle();

        REQUIRE(bim::persistence::detail::kSchemaV3Version == 3);
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 3);
        REQUIRE(ScalarInt64(db, "PRAGMA foreign_keys;") == 1);
        REQUIRE(UserTables(db) == kV3Tables);
        REQUIRE(bim::persistence::detail::ValidateSchemaV3(db).ok());
        // The journal structure is unchanged and still valid on its own.
        REQUIRE(bim::persistence::detail::ValidateSchemaV1(db).ok());

        // Exactly one metadata row; it names the format, never a schema version.
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM document_metadata;") == 1);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM document_metadata WHERE singleton = 1 AND "
                                "format_tag = 'bim.document';") == 1);
        // A fresh document holds no BIM state and no journal.
        for (const char* table :
             {"elements", "levels", "straight_walls", "doors", "windows", "journal_transactions"}) {
            INFO(table);
            REQUIRE(ScalarInt64(db, (std::string("SELECT count(*) FROM ") + table + ";")) == 0);
        }
    }

    // It persists and reopens as a valid v3 database; reopening changes nothing.
    {
        SqliteConnection reopened;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), reopened).ok());
        REQUIRE(ScalarInt64(reopened.handle(), "PRAGMA user_version;") == 3);
        REQUIRE(UserTables(reopened.handle()) == kV3Tables);
    }
    DocumentSnapshot loaded = Sentinel();
    REQUIRE(bim::persistence::LoadDocument(db_path.path(), loaded).ok());
    REQUIRE(SameSnapshot(loaded, DocumentSnapshot{}));
}

TEST_CASE("a failed 0 -> 3 bootstrap leaves version 0 and no table: no intermediate is committed",
          "[p1_vs2_t004][schema_v3]") {
    const TempDatabasePath db_path;
    {
        SqliteConnection connection = OpenRaw(db_path.path());
        sqlite3* db = connection.handle();
        // A TEMP table that the schema-v3 element rebuild also needs makes the
        // bootstrap fail late: AFTER the journal tables and the v2 BIM tables were
        // created inside its transaction. TEMP objects are connection-local, so
        // nothing durable is squatted.
        REQUIRE(Exec(db, "CREATE TEMP TABLE v3_carry_levels (squatter INTEGER);").ok());
        REQUIRE_FALSE(bim::persistence::detail::BootstrapSchemaV3(db).ok());
        // The connection is back in autocommit and nothing durable remains.
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 0);
        REQUIRE(UserTables(db).empty());
    }
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 0);
    REQUIRE(UserTablesRaw(db_path.path()).empty());

    // A clean attempt then succeeds directly to version 3.
    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), connection).ok());
        REQUIRE(ScalarInt64(connection.handle(), "PRAGMA user_version;") == 3);
    }
}

TEST_CASE("version 0 with any pre-existing user table is rejected with zero mutation",
          "[p1_vs2_t004][schema_v3]") {
    const TempDatabasePath db_path;
    {
        SqliteConnection connection = OpenRaw(db_path.path());
        REQUIRE(Exec(connection.handle(), "CREATE TABLE stray (x INTEGER);").ok());
        REQUIRE(Exec(connection.handle(), "INSERT INTO stray (x) VALUES (7);").ok());
    }
    {
        SqliteConnection rejected;
        const bim::foundation::Status status =
            bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected);
        REQUIRE_FALSE(status.ok());
        REQUIRE_FALSE(rejected.is_open());
    }
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 0);
    REQUIRE(UserTablesRaw(db_path.path()) == std::vector<std::string>{"stray"});
    {
        SqliteConnection raw = OpenRaw(db_path.path());
        REQUIRE(ScalarInt64(raw.handle(), "SELECT x FROM stray;") == 7);
    }
    // The public store refuses it the same way, for load and for save.
    RequireStoreRejects(db_path.path());
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 0);
    REQUIRE(UserTablesRaw(db_path.path()) == std::vector<std::string>{"stray"});
}

TEST_CASE("newer and invalid versions are rejected fail-closed", "[p1_vs2_t004][schema_v3]") {
    const TempDatabasePath db_path;
    MakeSampleV3Database(db_path.path());
    const std::vector<std::string> dump = DumpBimRaw(db_path.path(), true);

    for (const char* set_version :
         {"PRAGMA user_version = 4;", "PRAGMA user_version = 99;", "PRAGMA user_version = -1;"}) {
        INFO(set_version);
        Tamper(db_path.path(), {set_version});
        const std::int64_t before = ReadUserVersionRaw(db_path.path());
        {
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected).ok());
            REQUIRE_FALSE(rejected.is_open());
        }
        RequireStoreRejects(db_path.path());
        // Rejection mutated nothing: same version, same tables, same content.
        REQUIRE(ReadUserVersionRaw(db_path.path()) == before);
        REQUIRE(UserTablesRaw(db_path.path()) == kV3Tables);
        REQUIRE(DumpBimRaw(db_path.path(), true) == dump);
    }
}

// ----------------------------------------------------------------------------
// migration
// ----------------------------------------------------------------------------

TEST_CASE("a valid schema v1 database migrates atomically to v3 and keeps every journal row",
          "[p1_vs2_t004][schema_v3][migration]") {
    const TempDatabasePath db_path;
    const std::vector<JournalTransaction> legacy = SampleJournal();
    MakeV1Database(db_path.path(), legacy);
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 1);
    REQUIRE(UserTablesRaw(db_path.path()) == kV1Tables);

    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), connection).ok());
        sqlite3* db = connection.handle();
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 3);
        REQUIRE(UserTables(db) == kV3Tables);
        REQUIRE(bim::persistence::detail::ValidateSchemaV3(db).ok());
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM document_metadata;") == 1);
        // A v1 database held no BIM state, so the migrated BIM state is empty:
        // nothing is inferred from the journal payloads.
        for (const char* table : {"elements", "levels", "straight_walls", "doors", "windows"}) {
            INFO(table);
            REQUIRE(ScalarInt64(db, (std::string("SELECT count(*) FROM ") + table + ";")) == 0);
        }
    }

    // Every committed journal row survived, in the same order and bytes.
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));

    DocumentSnapshot loaded = Sentinel();
    REQUIRE(bim::persistence::LoadDocument(db_path.path(), loaded).ok());
    REQUIRE(SameSnapshot(loaded, DocumentSnapshot{}));

    // A second open is a plain v3 open (no second migration).
    {
        SqliteConnection again;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), again).ok());
        REQUIRE(ScalarInt64(again.handle(), "PRAGMA user_version;") == 3);
    }
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
}

TEST_CASE("a valid schema v2 database migrates atomically to v3 keeping Levels, Walls and journal",
          "[p1_vs2_t004][schema_v3][migration]") {
    const TempDatabasePath db_path;
    const std::vector<JournalTransaction> legacy = SampleJournal();
    MakeV2Database(db_path.path(), legacy);
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 2);
    REQUIRE(UserTablesRaw(db_path.path()) == kV2Tables);
    const std::vector<std::string> v2_dump = DumpBimRaw(db_path.path(), false);
    REQUIRE(v2_dump.size() == 4 + 2 + 2 + 1);

    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), connection).ok());
        sqlite3* db = connection.handle();
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 3);
        REQUIRE(UserTables(db) == kV3Tables);
        REQUIRE(bim::persistence::detail::ValidateSchemaV3(db).ok());
        // Every element, Level and wall row survived exactly; no hosted row exists.
        REQUIRE(DumpBim(db, false) == v2_dump);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM doors;") == 0);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM windows;") == 0);
        // The migration left no TEMP carry table behind.
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM sqlite_temp_master;") == 0);
    }
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));

    DocumentSnapshot loaded = Sentinel();
    REQUIRE(bim::persistence::LoadDocument(db_path.path(), loaded).ok());
    REQUIRE(SameSnapshot(loaded, V2Snapshot()));

    // The migrated file now accepts hosted elements through the store, and the
    // legacy journal is still there afterwards.
    DocumentSnapshot extended = V2Snapshot();
    extended.doors = {MakeDoor(Id(0x50), Id(0x40))};
    extended.windows = {MakeWindow(Id(0x60), Id(0x40))};
    REQUIRE(bim::persistence::SaveDocument(db_path.path(), extended, {}).ok());
    DocumentSnapshot reloaded = Sentinel();
    REQUIRE(bim::persistence::LoadDocument(db_path.path(), reloaded).ok());
    REQUIRE(SameSnapshot(reloaded, extended));
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
}

TEST_CASE("a 1 -> 3 migration that fails part-way rolls back completely",
          "[p1_vs2_t004][schema_v3][migration]") {
    const TempDatabasePath db_path;
    const std::vector<JournalTransaction> legacy = SampleJournal();
    MakeV1Database(db_path.path(), legacy);

    SECTION("a durable table squatting a BIM table name") {
        // A pre-existing table named `levels` is invisible to the v1 validation,
        // but the migration creates document_metadata and elements BEFORE it
        // reaches `levels`, so that CREATE TABLE fails after earlier writes.
        Tamper(db_path.path(), {"CREATE TABLE levels (squatter INTEGER);"});
        const std::vector<std::string> before = UserTablesRaw(db_path.path());
        {
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected).ok());
            REQUIRE_FALSE(rejected.is_open());
        }
        REQUIRE(ReadUserVersionRaw(db_path.path()) == 1);
        REQUIRE(UserTablesRaw(db_path.path()) == before);
        REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));

        // Still a valid v1 database: removing the squatter lets the very same
        // migration succeed.
        Tamper(db_path.path(), {"DROP TABLE levels;"});
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), connection).ok());
        REQUIRE(ScalarInt64(connection.handle(), "PRAGMA user_version;") == 3);
        REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
    }

    SECTION("a late failure after every v2 BIM table was created") {
        SqliteConnection connection = OpenRaw(db_path.path());
        sqlite3* db = connection.handle();
        REQUIRE(Exec(db, "CREATE TEMP TABLE v3_carry_walls (squatter INTEGER);").ok());
        REQUIRE_FALSE(bim::persistence::detail::MigrateSchemaV1ToV3(db).ok());
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 1);
        REQUIRE(UserTables(db) == kV1Tables);
        REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
    }
}

TEST_CASE("a 2 -> 3 migration that fails part-way rolls back completely",
          "[p1_vs2_t004][schema_v3][migration]") {
    const TempDatabasePath db_path;
    const std::vector<JournalTransaction> legacy = SampleJournal();
    MakeV2Database(db_path.path(), legacy);

    // An orphan wall row (its Level is gone) can only exist in a damaged file. The
    // v2 structure is intact, so validation passes and the migration starts: it
    // copies, drops and re-creates the BIM tables, and then FAILS when the wall is
    // re-inserted under the foreign keys. Everything it did must be undone.
    Tamper(db_path.path(),
           {"INSERT INTO elements (element_id, element_type) VALUES (" + Quoted(Id(0x77)) + ", 2);",
            "INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, end_y, "
            "thickness, base_offset, height) VALUES (" +
                Quoted(Id(0x77)) + ", " + Quoted(Id(0x88)) + ", 0, 0, 1, 0, 0.2, 0, 3);"});
    const std::vector<std::string> dump = DumpBimRaw(db_path.path(), false);
    const std::vector<std::string> tables = UserTablesRaw(db_path.path());

    {
        SqliteConnection rejected;
        REQUIRE_FALSE(
            bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected).ok());
        REQUIRE_FALSE(rejected.is_open());
    }
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 2);
    REQUIRE(UserTablesRaw(db_path.path()) == tables);
    REQUIRE(tables == kV2Tables);
    REQUIRE(DumpBimRaw(db_path.path(), false) == dump);
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
    {
        SqliteConnection raw = OpenRaw(db_path.path());
        // The v2 table definitions are still the frozen v2 ones.
        REQUIRE(bim::persistence::detail::ValidateSchemaV2(raw.handle()).ok());
        REQUIRE(ScalarInt64(raw.handle(), "SELECT count(*) FROM sqlite_temp_master;") == 0);
    }

    // A late failure on a clean v2 file (TEMP squatter) rolls back just the same.
    Tamper(db_path.path(),
           {"DELETE FROM straight_walls WHERE element_id = " + Quoted(Id(0x77)) + ";",
            "DELETE FROM elements WHERE element_id = " + Quoted(Id(0x77)) + ";"});
    const std::vector<std::string> clean_dump = DumpBimRaw(db_path.path(), false);
    {
        SqliteConnection connection = OpenRaw(db_path.path());
        sqlite3* db = connection.handle();
        REQUIRE(Exec(db, "CREATE TEMP TABLE v3_carry_walls (squatter INTEGER);").ok());
        REQUIRE_FALSE(bim::persistence::detail::MigrateSchemaV2ToV3(db).ok());
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 2);
        REQUIRE(UserTables(db) == kV2Tables);
        REQUIRE(DumpBim(db, false) == clean_dump);
    }

    // With the damage removed the very same migration succeeds.
    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), connection).ok());
        REQUIRE(ScalarInt64(connection.handle(), "PRAGMA user_version;") == 3);
        REQUIRE(DumpBim(connection.handle(), false) == clean_dump);
    }
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
}

TEST_CASE("an invalid schema v1 or v2 database is not migrated",
          "[p1_vs2_t004][schema_v3][migration]") {
    SECTION("v1 with a missing journal table") {
        const TempDatabasePath db_path;
        MakeV1Database(db_path.path(), SampleJournal());
        Tamper(db_path.path(), {"DROP TABLE journal_entries;"});
        {
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected).ok());
        }
        REQUIRE(ReadUserVersionRaw(db_path.path()) == 1);
        REQUIRE(UserTablesRaw(db_path.path()) == std::vector<std::string>{"journal_transactions"});
    }
    SECTION("v2 with an extra user table") {
        const TempDatabasePath db_path;
        MakeV2Database(db_path.path(), SampleJournal());
        Tamper(db_path.path(), {"CREATE TABLE extra_table (x INTEGER);"});
        {
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected).ok());
        }
        REQUIRE(ReadUserVersionRaw(db_path.path()) == 2);
        REQUIRE(UserTablesRaw(db_path.path()).size() == kV2Tables.size() + 1);
    }
    SECTION("v2 with an altered levels table") {
        const TempDatabasePath db_path;
        MakeV2Database(db_path.path(), {});
        Tamper(db_path.path(), {"DROP TABLE straight_walls;", "DROP TABLE levels;",
                                "CREATE TABLE levels (element_id TEXT PRIMARY KEY NOT NULL, "
                                "FOREIGN KEY (element_id) REFERENCES elements(element_id) ON "
                                "DELETE CASCADE);"});
        {
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected).ok());
        }
        REQUIRE(ReadUserVersionRaw(db_path.path()) == 2);
    }
}

// ----------------------------------------------------------------------------
// complete v3 validation
// ----------------------------------------------------------------------------

TEST_CASE("schema v3 validation rejects an altered, extended or incomplete schema",
          "[p1_vs2_t004][schema_v3]") {
    struct Tamperer {
        const char* name;
        std::vector<std::string> statements;
    };
    const std::vector<Tamperer> cases = {
        {"extra user table", {"CREATE TABLE extra_table (x INTEGER);"}},
        {"a trigger", {"CREATE TRIGGER t_after AFTER INSERT ON doors BEGIN SELECT 1; END;"}},
        {"a view", {"CREATE VIEW v_doors AS SELECT * FROM doors;"}},
        {"metadata row removed", {"DELETE FROM document_metadata;"}},
        {"metadata tag changed", {"UPDATE document_metadata SET format_tag = 'something.else';"}},
        {"elements keeps the narrower v2 element_type check",
         {"DROP TABLE elements;",
          "CREATE TABLE elements (element_id TEXT PRIMARY KEY NOT NULL, element_type INTEGER NOT "
          "NULL CHECK (element_type IN (1, 2)));"}},
        {"elements without any element_type check",
         {"DROP TABLE elements;",
          "CREATE TABLE elements (element_id TEXT PRIMARY KEY NOT NULL, element_type INTEGER NOT "
          "NULL);"}},
        {"elements admits a fifth code",
         {"DROP TABLE elements;",
          "CREATE TABLE elements (element_id TEXT PRIMARY KEY NOT NULL, element_type INTEGER NOT "
          "NULL CHECK (element_type IN (1, 2, 3, 4, 5)));"}},
        {"doors host foreign key cascades instead of restricting",
         {"DROP TABLE doors;",
          "CREATE TABLE doors (element_id TEXT PRIMARY KEY NOT NULL, host_wall_id TEXT NOT NULL, "
          "center_u REAL NOT NULL, width REAL NOT NULL, height REAL NOT NULL, FOREIGN KEY "
          "(element_id) REFERENCES elements(element_id) ON DELETE CASCADE, FOREIGN KEY "
          "(host_wall_id) REFERENCES straight_walls(element_id) ON DELETE CASCADE);"}},
        {"doors host foreign key points at levels",
         {"DROP TABLE doors;",
          "CREATE TABLE doors (element_id TEXT PRIMARY KEY NOT NULL, host_wall_id TEXT NOT NULL, "
          "center_u REAL NOT NULL, width REAL NOT NULL, height REAL NOT NULL, FOREIGN KEY "
          "(element_id) REFERENCES elements(element_id) ON DELETE CASCADE, FOREIGN KEY "
          "(host_wall_id) REFERENCES levels(element_id) ON DELETE RESTRICT);"}},
        {"doors without a host foreign key",
         {"DROP TABLE doors;",
          "CREATE TABLE doors (element_id TEXT PRIMARY KEY NOT NULL, host_wall_id TEXT NOT NULL, "
          "center_u REAL NOT NULL, width REAL NOT NULL, height REAL NOT NULL, FOREIGN KEY "
          "(element_id) REFERENCES elements(element_id) ON DELETE CASCADE);"}},
        {"doors column removed",
         {"DROP TABLE doors;",
          "CREATE TABLE doors (element_id TEXT PRIMARY KEY NOT NULL, host_wall_id TEXT NOT NULL, "
          "center_u REAL NOT NULL, width REAL NOT NULL, FOREIGN KEY (element_id) REFERENCES "
          "elements(element_id) ON DELETE CASCADE, FOREIGN KEY (host_wall_id) REFERENCES "
          "straight_walls(element_id) ON DELETE RESTRICT);"}},
        {"windows without sill_height",
         {"DROP TABLE windows;",
          "CREATE TABLE windows (element_id TEXT PRIMARY KEY NOT NULL, host_wall_id TEXT NOT NULL, "
          "center_u REAL NOT NULL, width REAL NOT NULL, height REAL NOT NULL, FOREIGN KEY "
          "(element_id) REFERENCES elements(element_id) ON DELETE CASCADE, FOREIGN KEY "
          "(host_wall_id) REFERENCES straight_walls(element_id) ON DELETE RESTRICT);"}},
        {"windows column type changed",
         {"DROP TABLE windows;",
          "CREATE TABLE windows (element_id TEXT PRIMARY KEY NOT NULL, host_wall_id TEXT NOT NULL, "
          "center_u REAL NOT NULL, width REAL NOT NULL, height REAL NOT NULL, sill_height TEXT NOT "
          "NULL, FOREIGN KEY (element_id) REFERENCES elements(element_id) ON DELETE CASCADE, "
          "FOREIGN KEY (host_wall_id) REFERENCES straight_walls(element_id) ON DELETE "
          "RESTRICT);"}},
        {"levels column removed",
         {"DROP TABLE doors;", "DROP TABLE windows;", "DROP TABLE straight_walls;",
          "DROP TABLE levels;",
          "CREATE TABLE levels (element_id TEXT PRIMARY KEY NOT NULL, FOREIGN KEY (element_id) "
          "REFERENCES elements(element_id) ON DELETE CASCADE);"}},
        {"journal table removed", {"DROP TABLE journal_entries;"}},
        {"doors table missing", {"DROP TABLE doors;"}},
        {"windows table missing", {"DROP TABLE windows;"}},
        {"straight_walls table missing",
         {"DROP TABLE doors;", "DROP TABLE windows;", "DROP TABLE straight_walls;"}},
    };
    for (const Tamperer& tamperer : cases) {
        DYNAMIC_SECTION(tamperer.name) {
            const TempDatabasePath db_path;
            MakeSampleV3Database(db_path.path());
            Tamper(db_path.path(), tamperer.statements);
            const std::int64_t version = ReadUserVersionRaw(db_path.path());
            const std::vector<std::string> tables = UserTablesRaw(db_path.path());
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), rejected).ok());
            REQUIRE_FALSE(rejected.is_open());
            RequireStoreRejects(db_path.path());
            // Rejection is fail-closed: nothing was migrated, repaired or written.
            REQUIRE(ReadUserVersionRaw(db_path.path()) == version);
            REQUIRE(UserTablesRaw(db_path.path()) == tables);
        }
    }
}

TEST_CASE("the schema enforces the four element codes, the namespace and host integrity",
          "[p1_vs2_t004][schema_v3]") {
    const TempDatabasePath db_path;
    SqliteConnection connection;
    REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV3(db_path.path(), connection).ok());
    sqlite3* db = connection.handle();

    const std::string level = Quoted(Id(0x10));
    const std::string wall = Quoted(Id(0x30));
    const std::string door = Quoted(Id(0x50));
    const std::string window = Quoted(Id(0x60));
    const auto exec_ok = [db](const std::string& sql) {
        INFO(sql);
        REQUIRE(Exec(db, sql).ok());
    };
    const auto exec_rejected = [db](const std::string& sql) {
        INFO(sql);
        REQUIRE_FALSE(Exec(db, sql).ok());
    };

    // element_type admits exactly the codes 1 to 4.
    REQUIRE(bim::persistence::detail::kElementTypeLevel == 1);
    REQUIRE(bim::persistence::detail::kElementTypeStraightWall == 2);
    REQUIRE(bim::persistence::detail::kElementTypeDoor == 3);
    REQUIRE(bim::persistence::detail::kElementTypeWindow == 4);
    for (const int code : {0, 5, 6, -1}) {
        exec_rejected("INSERT INTO elements (element_id, element_type) VALUES ("
                      "'11111111-1111-1111-1111-111111111111', " +
                      std::to_string(code) + ");");
    }
    for (const int code : {1, 2, 3, 4}) {
        exec_ok("INSERT INTO elements (element_id, element_type) VALUES ('1111111" +
                std::to_string(code) + "-1111-1111-1111-111111111111', " + std::to_string(code) +
                ");");
    }
    exec_ok("DELETE FROM elements;");

    // A kind row needs its elements row.
    exec_rejected("INSERT INTO doors (element_id, host_wall_id, center_u, width, height) VALUES "
                  "('22222222-2222-2222-2222-222222222222', " +
                  wall + ", 1.0, 0.9, 2.1);");
    // One global namespace: an id appears once in elements, whatever its kind.
    exec_ok("INSERT INTO elements (element_id, element_type) VALUES (" + door + ", 3);");
    exec_rejected("INSERT INTO elements (element_id, element_type) VALUES (" + door + ", 4);");
    exec_rejected("INSERT INTO elements (element_id, element_type) VALUES (" + door + ", 1);");
    exec_ok("DELETE FROM elements;");

    // Build Level -> wall, then hosted rows.
    exec_ok("INSERT INTO elements (element_id, element_type) VALUES (" + level + ", 1);");
    exec_ok("INSERT INTO elements (element_id, element_type) VALUES (" + wall + ", 2);");
    exec_ok("INSERT INTO elements (element_id, element_type) VALUES (" + door + ", 3);");
    exec_ok("INSERT INTO elements (element_id, element_type) VALUES (" + window + ", 4);");
    exec_ok("INSERT INTO levels (element_id, elevation) VALUES (" + level + ", 0.0);");
    exec_ok("INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, end_y, "
            "thickness, base_offset, height) VALUES (" +
            wall + ", " + level + ", 0, 0, 10, 0, 0.2, 0, 3);");

    // A Door / Window host must be a StraightWall row: a Level, an unknown id and
    // the opening itself are all refused by the host foreign key.
    exec_rejected("INSERT INTO doors (element_id, host_wall_id, center_u, width, height) VALUES (" +
                  door + ", " + level + ", 1.0, 0.9, 2.1);");
    exec_rejected("INSERT INTO doors (element_id, host_wall_id, center_u, width, height) VALUES (" +
                  door + ", " + Quoted(Id(0x77)) + ", 1.0, 0.9, 2.1);");
    exec_rejected("INSERT INTO windows (element_id, host_wall_id, center_u, width, height, "
                  "sill_height) VALUES (" +
                  window + ", " + level + ", 1.0, 1.2, 1.0, 0.9);");
    exec_rejected("INSERT INTO windows (element_id, host_wall_id, center_u, width, height, "
                  "sill_height) VALUES (" +
                  window + ", " + window + ", 1.0, 1.2, 1.0, 0.9);");
    exec_ok("INSERT INTO doors (element_id, host_wall_id, center_u, width, height) VALUES (" +
            door + ", " + wall + ", 1.0, 0.9, 2.1);");
    exec_ok("INSERT INTO windows (element_id, host_wall_id, center_u, width, height, sill_height) "
            "VALUES (" +
            window + ", " + wall + ", 5.0, 1.2, 1.0, 0.9);");

    // ON DELETE RESTRICT: a wall that still hosts an opening cannot be deleted,
    // nor can a Level that still hosts the wall.
    exec_rejected("DELETE FROM straight_walls;");
    exec_rejected("DELETE FROM levels;");
    REQUIRE(ScalarInt64(db, "SELECT count(*) FROM straight_walls;") == 1);
    // Deleting a Door row alone is allowed; the wall stays restricted by the Window.
    exec_ok("DELETE FROM doors;");
    exec_rejected("DELETE FROM straight_walls;");
    exec_ok("DELETE FROM windows;");
    // ON DELETE CASCADE: removing an elements row removes its kind row.
    exec_ok("INSERT INTO doors (element_id, host_wall_id, center_u, width, height) VALUES (" +
            door + ", " + wall + ", 1.0, 0.9, 2.1);");
    exec_ok("DELETE FROM elements WHERE element_id = " + door + ";");
    REQUIRE(ScalarInt64(db, "SELECT count(*) FROM doors;") == 0);
    exec_ok("DELETE FROM straight_walls;");
    exec_ok("DELETE FROM levels;");
    exec_ok("DELETE FROM elements;");
    REQUIRE(ScalarInt64(db, "SELECT count(*) FROM elements;") == 0);

    // The metadata table still holds only the singleton.
    exec_rejected("INSERT INTO document_metadata (singleton, format_tag) VALUES (2, 'x');");
    exec_rejected("INSERT INTO document_metadata (singleton, format_tag) VALUES (1, 'x');");
}

// ----------------------------------------------------------------------------
// document store: save and load of the four kinds
// ----------------------------------------------------------------------------

TEST_CASE("a saved snapshot loads back exactly, in ElementId order, with canonical lowercase ids",
          "[p1_vs2_t004][schema_v3][store]") {
    const TempDatabasePath db_path;
    MakeSampleV3Database(db_path.path());
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 3);

    // The durable ids are the 36-character canonical lowercase text.
    {
        SqliteConnection raw = OpenRaw(db_path.path());
        REQUIRE(ScalarInt64(raw.handle(), "SELECT count(*) FROM elements;") == 8);
        REQUIRE(ScalarInt64(raw.handle(),
                            "SELECT count(*) FROM elements WHERE length(element_id) = 36 AND "
                            "element_id = lower(element_id);") == 8);
        REQUIRE(ScalarInt64(raw.handle(),
                            "SELECT count(*) FROM elements WHERE element_type = 3;") == 2);
        REQUIRE(ScalarInt64(raw.handle(),
                            "SELECT count(*) FROM elements WHERE element_type = 4;") == 2);
        // The host is persisted as the host StraightWall's ElementId text.
        REQUIRE(ScalarInt64(raw.handle(),
                            "SELECT count(*) FROM doors WHERE host_wall_id IN (SELECT element_id "
                            "FROM straight_walls);") == 2);
        REQUIRE(ScalarInt64(raw.handle(),
                            "SELECT count(*) FROM windows WHERE host_wall_id IN (SELECT "
                            "element_id FROM straight_walls);") == 2);
    }

    DocumentSnapshot loaded;
    REQUIRE(bim::persistence::LoadDocument(db_path.path(), loaded).ok());
    REQUIRE(SameSnapshot(loaded, SortedSampleSnapshot()));
    // Doors: host_wall_id, center_u, width, height; Windows add sill_height.
    REQUIRE(loaded.doors.size() == 2);
    REQUIRE(loaded.doors[0] == MakeDoor(Id(0x45), Id(0x30), -1.0, 0.8, 2.0));
    REQUIRE(loaded.doors[1] == MakeDoor(Id(0x50), Id(0x40), 2.0, 0.9, 2.1));
    REQUIRE(loaded.windows.size() == 2);
    REQUIRE(loaded.windows[0] == MakeWindow(Id(0x55), Id(0x30), 1.5, 0.6, 0.5, 1.1));
    REQUIRE(loaded.windows[1] == MakeWindow(Id(0x60), Id(0x40), 4.0, 1.2, 1.0, 0.9));
}

TEST_CASE("each kind is written in ElementId order regardless of insertion order",
          "[p1_vs2_t004][schema_v3][store]") {
    const TempDatabasePath shuffled_path;
    const TempDatabasePath sorted_path;
    REQUIRE(bim::persistence::SaveDocument(shuffled_path.path(), SampleSnapshot(), {}).ok());
    REQUIRE(bim::persistence::SaveDocument(sorted_path.path(), SortedSampleSnapshot(), {}).ok());

    // Same content and the same physical (rowid) order of every table; each kind
    // table is in ElementId order (the shared elements table lists the kinds one
    // after the other, each in ElementId order).
    REQUIRE(Rows(OpenRaw(shuffled_path.path()).handle(),
                 "SELECT element_id FROM elements ORDER BY rowid;") ==
            Rows(OpenRaw(sorted_path.path()).handle(),
                 "SELECT element_id FROM elements ORDER BY rowid;"));
    for (const char* sql : {"SELECT element_id FROM levels ORDER BY rowid;",
                            "SELECT element_id FROM straight_walls ORDER BY rowid;",
                            "SELECT element_id FROM doors ORDER BY rowid;",
                            "SELECT element_id FROM windows ORDER BY rowid;"}) {
        INFO(sql);
        SqliteConnection a = OpenRaw(shuffled_path.path());
        SqliteConnection b = OpenRaw(sorted_path.path());
        const std::vector<std::string> rows_a = Rows(a.handle(), sql);
        REQUIRE(rows_a == Rows(b.handle(), sql));
        REQUIRE(std::is_sorted(rows_a.begin(), rows_a.end()));
    }
    REQUIRE(DumpBimRaw(shuffled_path.path(), true) == DumpBimRaw(sorted_path.path(), true));
}

TEST_CASE("saving replaces the durable snapshot, including hosted rows, and keeps the journal",
          "[p1_vs2_t004][schema_v3][store]") {
    const TempDatabasePath db_path;
    const std::vector<JournalTransaction> first = {
        MakeTransaction("tx-1", "bim.document.add_door.v1", Bytes({0x01}))};
    const std::vector<JournalTransaction> second = {
        MakeTransaction("tx-2", "bim.document.delete_element.v1", Bytes({0x02}))};
    REQUIRE(bim::persistence::SaveDocument(db_path.path(), SampleSnapshot(), first).ok());

    DocumentSnapshot smaller = V2Snapshot();
    smaller.doors = {MakeDoor(Id(0x50), Id(0x40), 3.0, 1.0, 2.2)};
    REQUIRE(bim::persistence::SaveDocument(db_path.path(), smaller, second).ok());

    DocumentSnapshot loaded;
    REQUIRE(bim::persistence::LoadDocument(db_path.path(), loaded).ok());
    REQUIRE(SameSnapshot(loaded, smaller));
    REQUIRE(loaded.windows.empty());
    std::vector<JournalTransaction> all = first;
    all.push_back(second.front());
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), all));

    // An empty snapshot clears every kind and still keeps the journal.
    REQUIRE(bim::persistence::SaveDocument(db_path.path(), DocumentSnapshot{}, {}).ok());
    DocumentSnapshot empty = Sentinel();
    REQUIRE(bim::persistence::LoadDocument(db_path.path(), empty).ok());
    REQUIRE(SameSnapshot(empty, DocumentSnapshot{}));
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), all));
}

TEST_CASE("save rejects an invalid snapshot before it creates or touches anything",
          "[p1_vs2_t004][schema_v3][store]") {
    struct Case {
        const char* name;
        DocumentSnapshot snapshot;
    };
    std::vector<Case> cases;
    const auto add = [&cases](const char* name, auto mutate) {
        DocumentSnapshot snapshot = SampleSnapshot();
        mutate(snapshot);
        cases.push_back({name, std::move(snapshot)});
    };
    add("Door with a zero width", [](DocumentSnapshot& s) { s.doors[0].width = 0.0; });
    add("Door with a negative height", [](DocumentSnapshot& s) { s.doors[0].height = -1.0; });
    add("Door with a non-finite center_u",
        [](DocumentSnapshot& s) { s.doors[0].center_u = std::numeric_limits<double>::infinity(); });
    add("Door whose id is all-zero", [](DocumentSnapshot& s) { s.doors[0].id = ElementId{}; });
    add("Door that names itself as its host",
        [](DocumentSnapshot& s) { s.doors[0].host_wall_id = s.doors[0].id; });
    add("Window with a zero sill height",
        [](DocumentSnapshot& s) { s.windows[0].sill_height = 0.0; });
    add("Window with a negative width", [](DocumentSnapshot& s) { s.windows[0].width = -0.5; });
    add("Window whose host id is all-zero",
        [](DocumentSnapshot& s) { s.windows[0].host_wall_id = ElementId{}; });
    add("Door hosted by a wall that is not in the snapshot",
        [](DocumentSnapshot& s) { s.doors[0].host_wall_id = Id(0x77); });
    add("Window hosted by a wall that is not in the snapshot",
        [](DocumentSnapshot& s) { s.windows[0].host_wall_id = Id(0x77); });
    add("Door hosted by a Level", [](DocumentSnapshot& s) { s.doors[0].host_wall_id = Id(0x10); });
    add("Window hosted by a Level",
        [](DocumentSnapshot& s) { s.windows[0].host_wall_id = Id(0x20); });
    add("Door hosted by a Window",
        [](DocumentSnapshot& s) { s.doors[0].host_wall_id = s.windows[0].id; });
    add("Door that duplicates a Level id", [](DocumentSnapshot& s) { s.doors[0].id = Id(0x10); });
    add("Window that duplicates a wall id",
        [](DocumentSnapshot& s) { s.windows[0].id = Id(0x30); });
    add("Window that duplicates a Door id",
        [](DocumentSnapshot& s) { s.windows[0].id = s.doors[0].id; });
    add("two Doors with one id", [](DocumentSnapshot& s) { s.doors[1].id = s.doors[0].id; });
    add("wall that duplicates a Level id",
        [](DocumentSnapshot& s) { s.straight_walls[0].id = Id(0x10); });
    add("wall hosted by a Level that is not in the snapshot",
        [](DocumentSnapshot& s) { s.straight_walls[0].level_id = Id(0x77); });

    for (const Case& test_case : cases) {
        DYNAMIC_SECTION(test_case.name) {
            // A fresh path: nothing is created.
            const TempDatabasePath fresh;
            REQUIRE_FALSE(
                bim::persistence::SaveDocument(fresh.path(), test_case.snapshot, {}).ok());
            REQUIRE_FALSE(std::filesystem::exists(fresh.path()));

            // An existing database keeps exactly its previous durable state.
            const TempDatabasePath existing;
            MakeSampleV3Database(existing.path());
            const std::vector<std::string> dump = DumpBimRaw(existing.path(), true);
            REQUIRE_FALSE(
                bim::persistence::SaveDocument(existing.path(), test_case.snapshot, {}).ok());
            REQUIRE(DumpBimRaw(existing.path(), true) == dump);
        }
    }
}

// ----------------------------------------------------------------------------
// document store: validation of durable content on load
// ----------------------------------------------------------------------------

TEST_CASE("load rejects non-canonical, malformed and all-zero persisted ElementIds",
          "[p1_vs2_t004][schema_v3][validation]") {
    const std::string level = IdText(Id(0x10));
    const std::string door = IdText(Id(0x50));
    const std::string wall = IdText(Id(0x40));
    // Upper-case hex digits: a valid id that would re-serialize to different
    // (lower-case) text, so it is non-canonical and must be rejected, not normalized.
    const std::string upper = "AB000010-0000-0000-0000-0000000000CD";
    REQUIRE(upper != level);

    struct Case {
        const char* name;
        std::string replacement;
    };
    const std::vector<Case> cases = {
        {"upper-case hex digits", upper},
        {"all-zero identity", "00000000-0000-0000-0000-000000000000"},
        {"too short", "00000010-0000-0000-0000-00000000001"},
        {"missing hyphens", "00000010000000000000000000000001"},
        {"non-hex character", "0000001g-0000-0000-0000-000000000001"},
        {"surrounding whitespace", " " + level},
        {"empty text", ""},
    };
    for (const Case& test_case : cases) {
        const std::string quoted = "'" + test_case.replacement + "'";
        DYNAMIC_SECTION(std::string("Level id: ") + test_case.name) {
            const TempDatabasePath db_path;
            MakeSampleV3Database(db_path.path());
            // Rewrite the same id consistently in every table that holds it, so the
            // ONLY defect is the id text itself.
            const std::string old_id = "'" + level + "'";
            Tamper(db_path.path(), {"UPDATE elements SET element_id = " + quoted +
                                        " WHERE element_id = " + old_id + ";",
                                    "UPDATE levels SET element_id = " + quoted +
                                        " WHERE element_id = " + old_id + ";",
                                    "UPDATE straight_walls SET level_id = " + quoted +
                                        " WHERE level_id = " + old_id + ";"});
            RequireLoadRejected(db_path.path());
        }
        DYNAMIC_SECTION(std::string("Door id: ") + test_case.name) {
            const TempDatabasePath db_path;
            MakeSampleV3Database(db_path.path());
            const std::string old_id = "'" + door + "'";
            Tamper(db_path.path(), {"UPDATE elements SET element_id = " + quoted +
                                        " WHERE element_id = " + old_id + ";",
                                    "UPDATE doors SET element_id = " + quoted +
                                        " WHERE element_id = " + old_id + ";"});
            RequireLoadRejected(db_path.path());
        }
        DYNAMIC_SECTION(std::string("Window host_wall_id: ") + test_case.name) {
            const TempDatabasePath db_path;
            MakeSampleV3Database(db_path.path());
            const std::string old_id = "'" + wall + "'";
            Tamper(db_path.path(), {"UPDATE windows SET host_wall_id = " + quoted +
                                    " WHERE host_wall_id = " + old_id + ";"});
            RequireLoadRejected(db_path.path());
        }
    }
}

TEST_CASE("load rejects inconsistent kind records, orphans, missing hosts and invalid values",
          "[p1_vs2_t004][schema_v3][validation]") {
    const std::string level_a = Quoted(Id(0x10)); // hosts wall 0x40
    const std::string level_b = Quoted(Id(0x20)); // hosts wall 0x30
    const std::string wall_a = Quoted(Id(0x40));
    const std::string door_a = Quoted(Id(0x50));   // hosted by wall 0x40
    const std::string window_a = Quoted(Id(0x60)); // hosted by wall 0x40
    const std::string new_id = Quoted(Id(0x88));

    struct Case {
        const char* name;
        std::vector<std::string> statements;
    };
    const std::vector<Case> cases = {
        {"element type disagrees with the kind table (Level stored as wall)",
         {"UPDATE elements SET element_type = 2 WHERE element_id = " + level_a + ";"}},
        {"element type disagrees with the kind table (wall stored as Level)",
         {"UPDATE elements SET element_type = 1 WHERE element_id = " + wall_a + ";"}},
        {"element type disagrees with the kind table (Door stored as Level)",
         {"UPDATE elements SET element_type = 1 WHERE element_id = " + door_a + ";"}},
        {"element type disagrees with the kind table (Door stored as Window)",
         {"UPDATE elements SET element_type = 4 WHERE element_id = " + door_a + ";"}},
        {"element type disagrees with the kind table (Window stored as Door)",
         {"UPDATE elements SET element_type = 3 WHERE element_id = " + window_a + ";"}},
        {"element type disagrees with the kind table (Window stored as wall)",
         {"UPDATE elements SET element_type = 2 WHERE element_id = " + window_a + ";"}},
        {"orphan element record",
         {"INSERT INTO elements (element_id, element_type) VALUES (" + new_id + ", 1);"}},
        {"orphan Door element record",
         {"INSERT INTO elements (element_id, element_type) VALUES (" + new_id + ", 3);"}},
        {"orphan Window element record",
         {"INSERT INTO elements (element_id, element_type) VALUES (" + new_id + ", 4);"}},
        {"kind row without an element record",
         {"DELETE FROM elements WHERE element_id = " + wall_a + ";"}},
        {"Door row without an element record",
         {"DELETE FROM elements WHERE element_id = " + door_a + ";"}},
        {"Window row without an element record",
         {"DELETE FROM elements WHERE element_id = " + window_a + ";"}},
        {"wall whose hosting Level is gone",
         {"DELETE FROM straight_walls WHERE element_id = " + wall_a + ";",
          "INSERT INTO elements (element_id, element_type) VALUES (" + new_id + ", 2);",
          "INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, end_y, "
          "thickness, base_offset, height) VALUES (" +
              new_id + ", '" + IdText(Id(0x77)) + "', 0, 0, 1, 0, 0.2, 0, 3);"}},
        {"Door whose host wall does not exist",
         {"UPDATE doors SET host_wall_id = '" + IdText(Id(0x77)) +
          "' WHERE element_id = " + door_a + ";"}},
        {"Window whose host wall does not exist",
         {"UPDATE windows SET host_wall_id = '" + IdText(Id(0x77)) +
          "' WHERE element_id = " + window_a + ";"}},
        {"Door hosted by a Level",
         {"UPDATE doors SET host_wall_id = " + level_a + " WHERE element_id = " + door_a + ";"}},
        {"Window hosted by a Door",
         {"UPDATE windows SET host_wall_id = " + door_a + " WHERE element_id = " + window_a + ";"}},
        {"Level that is also a wall id (cross-kind duplicate)",
         {"INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, end_y, "
          "thickness, base_offset, height) VALUES (" +
          level_a + ", " + level_b + ", 0, 0, 1, 0, 0.2, 0, 3);"}},
        {"wall that is also a Door id (cross-kind duplicate)",
         {"INSERT INTO doors (element_id, host_wall_id, center_u, width, height) VALUES (" +
          wall_a + ", " + wall_a + ", 1.0, 0.9, 2.1);"}},
        {"Door that is also a Window id (cross-kind duplicate)",
         {"INSERT INTO windows (element_id, host_wall_id, center_u, width, height, sill_height) "
          "VALUES (" +
          door_a + ", " + wall_a + ", 1.0, 0.9, 2.1, 0.5);"}},
        {"non-positive thickness",
         {"UPDATE straight_walls SET thickness = 0.0 WHERE element_id = " + wall_a + ";"}},
        {"coincident endpoints",
         {"UPDATE straight_walls SET end_x = start_x, end_y = start_y WHERE element_id = " +
          wall_a + ";"}},
        {"non-finite coordinate (infinity)",
         {"UPDATE straight_walls SET start_x = 9e999 WHERE element_id = " + wall_a + ";"}},
        {"non-finite Level elevation (infinity)",
         {"UPDATE levels SET elevation = 9e999 WHERE element_id = " + level_a + ";"}},
        {"wall that names itself as its host",
         {"UPDATE straight_walls SET level_id = element_id WHERE element_id = " + wall_a + ";"}},
        {"Door with a zero width",
         {"UPDATE doors SET width = 0.0 WHERE element_id = " + door_a + ";"}},
        {"Door with a negative height",
         {"UPDATE doors SET height = -2.0 WHERE element_id = " + door_a + ";"}},
        {"Door with a non-finite center_u (infinity)",
         {"UPDATE doors SET center_u = 9e999 WHERE element_id = " + door_a + ";"}},
        {"Door that names itself as its host",
         {"UPDATE doors SET host_wall_id = element_id WHERE element_id = " + door_a + ";"}},
        {"Window with a zero width",
         {"UPDATE windows SET width = 0.0 WHERE element_id = " + window_a + ";"}},
        {"Window with a zero sill height",
         {"UPDATE windows SET sill_height = 0.0 WHERE element_id = " + window_a + ";"}},
        {"Window with a non-finite sill height (infinity)",
         {"UPDATE windows SET sill_height = 9e999 WHERE element_id = " + window_a + ";"}},
        {"text stored where a REAL is expected (Level)",
         {"UPDATE levels SET elevation = 'not a number' WHERE element_id = " + level_a + ";"}},
        {"text stored where a REAL is expected (wall)",
         {"UPDATE straight_walls SET height = 'tall' WHERE element_id = " + wall_a + ";"}},
        {"text stored where a REAL is expected (Door)",
         {"UPDATE doors SET width = 'wide' WHERE element_id = " + door_a + ";"}},
        {"text stored where a REAL is expected (Window)",
         {"UPDATE windows SET sill_height = 'low' WHERE element_id = " + window_a + ";"}},
        {"integer stored where text is expected (wall)",
         {"UPDATE straight_walls SET level_id = 5 WHERE element_id = " + wall_a + ";"}},
        {"integer stored where text is expected (Door host)",
         {"UPDATE doors SET host_wall_id = 5 WHERE element_id = " + door_a + ";"}},
        {"integer stored where text is expected (Window host)",
         {"UPDATE windows SET host_wall_id = 5 WHERE element_id = " + window_a + ";"}},
        {"journal transaction without any entry (malformed journal state)",
         {"INSERT INTO journal_transactions (transaction_id) VALUES ('entryless');"}},
    };
    for (const Case& test_case : cases) {
        DYNAMIC_SECTION(test_case.name) {
            const TempDatabasePath db_path;
            MakeSampleV3Database(db_path.path());
            Tamper(db_path.path(), test_case.statements);
            RequireLoadRejected(db_path.path());
        }
    }
}

TEST_CASE("load reports a missing or non-database file without creating or altering anything",
          "[p1_vs2_t004][schema_v3][validation]") {
    const TempDatabasePath db_path;
    {
        DocumentSnapshot out = Sentinel();
        REQUIRE_FALSE(bim::persistence::LoadDocument(db_path.path(), out).ok());
        REQUIRE(IsSentinel(out));
        // A load never creates the file.
        REQUIRE_FALSE(std::filesystem::exists(db_path.path()));
    }
    {
        // A directory is not a database either.
        DocumentSnapshot out = Sentinel();
        REQUIRE_FALSE(
            bim::persistence::LoadDocument(std::filesystem::temp_directory_path(), out).ok());
        REQUIRE(IsSentinel(out));
    }
    {
        // Arbitrary bytes are not a database; the file is left byte-identical.
        const std::string garbage = "this is definitely not an SQLite database file\n";
        {
            std::ofstream file(db_path.path(), std::ios::binary);
            file << garbage;
        }
        RequireLoadRejected(db_path.path());
        std::ifstream reread(db_path.path(), std::ios::binary);
        std::ostringstream content;
        content << reread.rdbuf();
        REQUIRE(content.str() == garbage);
    }
}
