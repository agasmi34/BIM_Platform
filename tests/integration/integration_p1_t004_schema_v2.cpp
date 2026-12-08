// P1-T004 Persistence Schema v2 - schema authority, bootstrap, migration and
// durable-validation proof (Architecture Gate BIM-AG-P1-T004 sections 3-8 and
// 14; Implementation Brief BIM-IB-P1-T004 sections 7-9 and 12).
//
// P1-VS2-T004 reconciliation: the public document store now speaks schema v3, so
// this file no longer drives the store. It proves the FROZEN schema-v2 behavior
// directly through the private v2 surface (OpenOrCreateSchemaV2,
// ValidateSchemaV2, CreateSchemaV2BimTables) and builds every v2 database with
// that surface plus fixed SQL, independently of the v3 store. The store-level
// save / load validation proofs that used to live here moved, extended to Doors
// and Windows, to integration_p1_vs2_t004_schema_v3.cpp.
//
// Reaches the private bim::persistence::detail surfaces (schema v1 / v2,
// journal store, SqliteStatement) through file-relative quoted includes into
// src/persistence/src/detail/, exactly as the P0-T004 schema-v1 and journal
// tests do: no public persistence header exposes any of that.
#include "../../src/persistence/src/detail/journal_store.hpp"
#include "../../src/persistence/src/detail/schema_v1.hpp"
#include "../../src/persistence/src/detail/schema_v2.hpp"
#include "../../src/persistence/src/detail/sqlite_connection.hpp"
#include "../../src/persistence/src/detail/sqlite_statement.hpp"

#include "bim/foundation/status.hpp"
#include "bim/model/element_id.hpp"
#include "bim/transactions/journal.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using bim::model::ElementId;
using bim::persistence::detail::SqliteConnection;
using bim::persistence::detail::SqliteStatement;
using bim::transactions::JournalRecord;
using bim::transactions::JournalTransaction;

// RAII owner of a unique, OS-temp-dir-based (never source-tree) database path.
// Removes the file and its -wal / -shm sidecars before use and in the
// destructor, so cleanup runs even when a REQUIRE throws mid-test.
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
        name << "bim_p1_t004_schema_v2_" << now_ticks << "_" << unique << ".db";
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

std::vector<std::string> UserTables(sqlite3* db) {
    SqliteStatement statement;
    REQUIRE(SqliteStatement::Prepare(db,
                                     "SELECT name FROM sqlite_master WHERE type='table' AND "
                                     "substr(name,1,7) <> 'sqlite_' ORDER BY name ASC;",
                                     statement)
                .ok());
    std::vector<std::string> names;
    for (;;) {
        bool has_row = false;
        REQUIRE(statement.Step(has_row).ok());
        if (!has_row) {
            break;
        }
        names.push_back(statement.ColumnText(0));
    }
    return names;
}

const std::vector<std::string> kV1Tables = {"journal_entries", "journal_transactions"};
const std::vector<std::string> kV2Tables = {"document_metadata",    "elements", "journal_entries",
                                            "journal_transactions", "levels",   "straight_walls"};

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
void Tamper(const std::filesystem::path& path, const std::vector<std::string_view>& statements) {
    SqliteConnection connection = OpenRaw(path);
    REQUIRE(Exec(connection.handle(), "PRAGMA foreign_keys = OFF;").ok());
    for (const std::string_view sql : statements) {
        INFO(std::string(sql));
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

// Writes the sample BIM content (two Levels, two walls) with fixed SQL, so the
// frozen v2 validator and the v2 constraint set are exercised on a populated
// database without any dependency on the v3 document store. Wall 0x40 is hosted by
// Level 0x10 and wall 0x30 by Level 0x20.
void InsertV2Sample(sqlite3* db) {
    const std::string level_a = "'" + IdText(Id(0x10)) + "'";
    const std::string level_b = "'" + IdText(Id(0x20)) + "'";
    const std::string wall_a = "'" + IdText(Id(0x40)) + "'";
    const std::string wall_b = "'" + IdText(Id(0x30)) + "'";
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
}

// Builds a populated schema-v2 database through the v2 surface only.
void MakeSampleV2Database(const std::filesystem::path& path) {
    SqliteConnection connection;
    REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(path, connection).ok());
    InsertV2Sample(connection.handle());
    REQUIRE(bim::persistence::detail::ValidateSchemaV2(connection.handle()).ok());
}

} // namespace

// ----------------------------------------------------------------------------
// version authority and bootstrap
// ----------------------------------------------------------------------------

TEST_CASE("an empty database bootstraps directly and atomically to complete schema v2",
          "[p1_t004][schema_v2]") {
    const TempDatabasePath db_path;
    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), connection).ok());
        sqlite3* db = connection.handle();

        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 2);
        REQUIRE(ScalarInt64(db, "PRAGMA foreign_keys;") == 1);
        REQUIRE(UserTables(db) == kV2Tables);
        REQUIRE(bim::persistence::detail::ValidateSchemaV2(db).ok());
        // The journal-v1 structure is part of v2 and is still valid on its own.
        REQUIRE(bim::persistence::detail::ValidateSchemaV1(db).ok());

        // Exactly one metadata row; it names the format, never a schema version.
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM document_metadata;") == 1);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM document_metadata WHERE singleton = 1 AND "
                                "format_tag = 'bim.document';") == 1);
        // A fresh document holds no BIM state and no journal.
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM elements;") == 0);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM levels;") == 0);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM straight_walls;") == 0);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM journal_transactions;") == 0);
    }

    // It persists and reopens as a valid v2 database; reopening changes nothing.
    {
        SqliteConnection reopened;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), reopened).ok());
        REQUIRE(ScalarInt64(reopened.handle(), "PRAGMA user_version;") == 2);
        REQUIRE(UserTables(reopened.handle()) == kV2Tables);
        REQUIRE(bim::persistence::detail::ValidateSchemaV2(reopened.handle()).ok());
    }
}

TEST_CASE("the transaction-neutral v2 BIM helper builds v2 only inside the caller's transaction",
          "[p1_t004][schema_v2]") {
    const TempDatabasePath db_path;

    // Rolled back by the caller: the helper never committed anything itself.
    {
        SqliteConnection connection = OpenRaw(db_path.path());
        sqlite3* db = connection.handle();
        REQUIRE(Exec(db, "BEGIN IMMEDIATE;").ok());
        REQUIRE(bim::persistence::detail::CreateSchemaV1Tables(db).ok());
        REQUIRE(bim::persistence::detail::CreateSchemaV2BimTables(db).ok());
        REQUIRE(UserTables(db) == kV2Tables);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM document_metadata;") == 1);
        REQUIRE(Exec(db, "ROLLBACK;").ok());
        REQUIRE(UserTables(db).empty());
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 0);
    }

    // Committed by the caller with the version bump: a complete, valid v2 file.
    {
        SqliteConnection connection = OpenRaw(db_path.path());
        sqlite3* db = connection.handle();
        REQUIRE(Exec(db, "BEGIN IMMEDIATE;").ok());
        REQUIRE(bim::persistence::detail::CreateSchemaV1Tables(db).ok());
        REQUIRE(bim::persistence::detail::CreateSchemaV2BimTables(db).ok());
        // The helper sets no version of its own.
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 0);
        REQUIRE(Exec(db, "PRAGMA user_version = 2;").ok());
        REQUIRE(Exec(db, "COMMIT;").ok());
    }
    {
        SqliteConnection reopened;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), reopened).ok());
        REQUIRE(bim::persistence::detail::ValidateSchemaV2(reopened.handle()).ok());
        REQUIRE(UserTables(reopened.handle()) == kV2Tables);
    }
}

TEST_CASE("version 0 with any pre-existing user table is rejected with zero mutation",
          "[p1_t004][schema_v2]") {
    const TempDatabasePath db_path;
    {
        SqliteConnection connection = OpenRaw(db_path.path());
        REQUIRE(Exec(connection.handle(), "CREATE TABLE stray (x INTEGER);").ok());
        REQUIRE(Exec(connection.handle(), "INSERT INTO stray (x) VALUES (7);").ok());
    }
    {
        SqliteConnection rejected;
        const bim::foundation::Status status =
            bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), rejected);
        REQUIRE_FALSE(status.ok());
        REQUIRE_FALSE(rejected.is_open());
    }
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 0);
    REQUIRE(UserTablesRaw(db_path.path()) == std::vector<std::string>{"stray"});
    {
        SqliteConnection raw = OpenRaw(db_path.path());
        REQUIRE(ScalarInt64(raw.handle(), "SELECT x FROM stray;") == 7);
    }
    // The refusal is repeatable: a second attempt mutates nothing either.
    {
        SqliteConnection rejected;
        REQUIRE_FALSE(
            bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), rejected).ok());
    }
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 0);
    REQUIRE(UserTablesRaw(db_path.path()) == std::vector<std::string>{"stray"});
}

TEST_CASE("newer and invalid versions are rejected fail-closed", "[p1_t004][schema_v2]") {
    const TempDatabasePath db_path;
    MakeSampleV2Database(db_path.path());

    for (const std::string_view set_version : {std::string_view("PRAGMA user_version = 3;"),
                                               std::string_view("PRAGMA user_version = 99;"),
                                               std::string_view("PRAGMA user_version = -1;")}) {
        Tamper(db_path.path(), {set_version});
        const std::int64_t before = ReadUserVersionRaw(db_path.path());
        {
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), rejected).ok());
            REQUIRE_FALSE(rejected.is_open());
        }
        // Rejection mutated nothing: same version, same tables.
        REQUIRE(ReadUserVersionRaw(db_path.path()) == before);
        REQUIRE(UserTablesRaw(db_path.path()) == kV2Tables);
    }
}

// ----------------------------------------------------------------------------
// migration
// ----------------------------------------------------------------------------

TEST_CASE("a valid schema v1 database migrates atomically to v2 and keeps every journal row",
          "[p1_t004][schema_v2][migration]") {
    const TempDatabasePath db_path;
    const std::vector<JournalTransaction> legacy = SampleJournal();
    MakeV1Database(db_path.path(), legacy);
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 1);
    REQUIRE(UserTablesRaw(db_path.path()) == kV1Tables);

    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), connection).ok());
        sqlite3* db = connection.handle();
        REQUIRE(ScalarInt64(db, "PRAGMA user_version;") == 2);
        REQUIRE(UserTables(db) == kV2Tables);
        REQUIRE(bim::persistence::detail::ValidateSchemaV2(db).ok());
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM document_metadata;") == 1);
        // A v1 database held no BIM state, so the migrated BIM state is empty:
        // nothing is inferred from the journal payloads.
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM elements;") == 0);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM levels;") == 0);
        REQUIRE(ScalarInt64(db, "SELECT count(*) FROM straight_walls;") == 0);
    }

    // Every committed journal row survived, in the same order and bytes.
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));

    // A second open is a plain v2 open (no second migration).
    {
        SqliteConnection again;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), again).ok());
        REQUIRE(ScalarInt64(again.handle(), "PRAGMA user_version;") == 2);
    }
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
}

TEST_CASE("a migration that fails part-way rolls back completely and preserves v1 and its journal",
          "[p1_t004][schema_v2][migration]") {
    const TempDatabasePath db_path;
    const std::vector<JournalTransaction> legacy = SampleJournal();
    MakeV1Database(db_path.path(), legacy);

    // A pre-existing table named `levels` is invisible to the v1 validation, but
    // the migration creates document_metadata and elements BEFORE it reaches
    // `levels`, so the CREATE TABLE of `levels` fails after earlier writes.
    Tamper(db_path.path(), {"CREATE TABLE levels (squatter INTEGER);"});
    const std::vector<std::string> before = UserTablesRaw(db_path.path());

    {
        SqliteConnection rejected;
        REQUIRE_FALSE(
            bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), rejected).ok());
        REQUIRE_FALSE(rejected.is_open());
    }

    // Everything the failed attempt wrote was rolled back.
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 1);
    REQUIRE(UserTablesRaw(db_path.path()) == before);
    {
        SqliteConnection raw = OpenRaw(db_path.path());
        REQUIRE(ScalarInt64(raw.handle(), "SELECT count(*) FROM sqlite_master WHERE "
                                          "name IN ('document_metadata','elements');") == 0);
    }
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));

    // The database is still a valid v1 database: removing the squatter lets the
    // very same migration succeed.
    Tamper(db_path.path(), {"DROP TABLE levels;"});
    {
        SqliteConnection connection;
        REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), connection).ok());
        REQUIRE(ScalarInt64(connection.handle(), "PRAGMA user_version;") == 2);
    }
    REQUIRE(SameJournal(ReadJournalRaw(db_path.path()), legacy));
}

TEST_CASE("an invalid schema v1 database is not migrated", "[p1_t004][schema_v2][migration]") {
    const TempDatabasePath db_path;
    MakeV1Database(db_path.path(), SampleJournal());
    // Break the frozen v1 structure while keeping user_version = 1.
    Tamper(db_path.path(), {"DROP TABLE journal_entries;"});
    {
        SqliteConnection rejected;
        REQUIRE_FALSE(
            bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), rejected).ok());
    }
    REQUIRE(ReadUserVersionRaw(db_path.path()) == 1);
    REQUIRE(UserTablesRaw(db_path.path()) == std::vector<std::string>{"journal_transactions"});
}

// ----------------------------------------------------------------------------
// complete v2 validation
// ----------------------------------------------------------------------------

TEST_CASE("schema v2 validation rejects an altered, extended or incomplete schema",
          "[p1_t004][schema_v2]") {
    struct Tamperer {
        const char* name;
        std::vector<std::string_view> statements;
    };
    const std::array<Tamperer, 9> cases = {{
        {"extra user table", {"CREATE TABLE extra_table (x INTEGER);"}},
        {"a trigger", {"CREATE TRIGGER t_after AFTER INSERT ON elements BEGIN SELECT 1; END;"}},
        {"a view", {"CREATE VIEW v_levels AS SELECT * FROM levels;"}},
        {"metadata row removed", {"DELETE FROM document_metadata;"}},
        {"metadata tag changed", {"UPDATE document_metadata SET format_tag = 'something.else';"}},
        {"elements re-created differently",
         {"DROP TABLE straight_walls;", "DROP TABLE levels;", "DROP TABLE elements;",
          "CREATE TABLE elements (element_id TEXT PRIMARY KEY NOT NULL, element_type INTEGER NOT "
          "NULL);",
          "CREATE TABLE levels (element_id TEXT PRIMARY KEY NOT NULL, elevation REAL NOT NULL, "
          "FOREIGN KEY (element_id) REFERENCES elements(element_id) ON DELETE CASCADE);",
          "CREATE TABLE straight_walls (element_id TEXT PRIMARY KEY NOT NULL, level_id TEXT NOT "
          "NULL, start_x REAL NOT NULL, start_y REAL NOT NULL, end_x REAL NOT NULL, end_y REAL "
          "NOT NULL, thickness REAL NOT NULL, base_offset REAL NOT NULL, height REAL NOT NULL, "
          "FOREIGN KEY (element_id) REFERENCES elements(element_id) ON DELETE CASCADE, FOREIGN "
          "KEY (level_id) REFERENCES levels(element_id) ON DELETE RESTRICT);"}},
        {"levels column removed",
         {"DROP TABLE straight_walls;", "DROP TABLE levels;",
          "CREATE TABLE levels (element_id TEXT PRIMARY KEY NOT NULL, FOREIGN KEY (element_id) "
          "REFERENCES elements(element_id) ON DELETE CASCADE);"}},
        {"journal table removed", {"DROP TABLE journal_entries;"}},
        {"a required table missing", {"DROP TABLE straight_walls;"}},
    }};
    for (const Tamperer& tamperer : cases) {
        DYNAMIC_SECTION(tamperer.name) {
            const TempDatabasePath db_path;
            MakeSampleV2Database(db_path.path());
            Tamper(db_path.path(), tamperer.statements);
            SqliteConnection rejected;
            REQUIRE_FALSE(
                bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), rejected).ok());
            REQUIRE_FALSE(rejected.is_open());
        }
    }
}

TEST_CASE("the schema enforces the element namespace, kinds and referential integrity",
          "[p1_t004][schema_v2]") {
    const TempDatabasePath db_path;
    SqliteConnection connection;
    REQUIRE(bim::persistence::detail::OpenOrCreateSchemaV2(db_path.path(), connection).ok());
    sqlite3* db = connection.handle();

    const std::string level_id = IdText(Id(0x10));
    const std::string wall_id = IdText(Id(0x30));

    // element_type is restricted to 1 (Level) and 2 (StraightWall).
    REQUIRE_FALSE(Exec(db, "INSERT INTO elements (element_id, element_type) VALUES "
                           "('11111111-1111-1111-1111-111111111111', 3);")
                      .ok());
    REQUIRE_FALSE(Exec(db, "INSERT INTO elements (element_id, element_type) VALUES "
                           "('11111111-1111-1111-1111-111111111111', 0);")
                      .ok());
    // A kind row needs its elements row (foreign key to the shared namespace).
    REQUIRE_FALSE(Exec(db, "INSERT INTO levels (element_id, elevation) VALUES "
                           "('22222222-2222-2222-2222-222222222222', 1.0);")
                      .ok());
    // One global namespace: an id appears once in elements.
    REQUIRE(Exec(db, "INSERT INTO elements (element_id, element_type) VALUES "
                     "('33333333-3333-3333-3333-333333333333', 1);")
                .ok());
    REQUIRE_FALSE(Exec(db, "INSERT INTO elements (element_id, element_type) VALUES "
                           "('33333333-3333-3333-3333-333333333333', 2);")
                      .ok());
    REQUIRE(Exec(db, "DELETE FROM elements;").ok());

    // A wall cannot reference a Level that does not exist.
    {
        SqliteStatement element;
        REQUIRE(SqliteStatement::Prepare(
                    db, "INSERT INTO elements (element_id, element_type) VALUES (?1, ?2);", element)
                    .ok());
        bool has_row = false;
        REQUIRE(element.BindText(1, level_id).ok());
        REQUIRE(element.BindInt64(2, 1).ok());
        REQUIRE(element.Step(has_row).ok());
        REQUIRE(element.Reset().ok());
        REQUIRE(element.BindText(1, wall_id).ok());
        REQUIRE(element.BindInt64(2, 2).ok());
        REQUIRE(element.Step(has_row).ok());
    }
    {
        SqliteStatement wall;
        REQUIRE(SqliteStatement::Prepare(
                    db,
                    "INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, "
                    "end_y, thickness, base_offset, height) VALUES (?1, ?2, 0, 0, 1, 0, 0.2, 0, "
                    "3);",
                    wall)
                    .ok());
        bool has_row = false;
        REQUIRE(wall.BindText(1, wall_id).ok());
        REQUIRE(wall.BindText(2, level_id).ok());
        // The host Level row has not been inserted yet.
        REQUIRE_FALSE(wall.Step(has_row).ok());
    }
    {
        SqliteStatement level;
        REQUIRE(SqliteStatement::Prepare(
                    db, "INSERT INTO levels (element_id, elevation) VALUES (?1, ?2);", level)
                    .ok());
        bool has_row = false;
        REQUIRE(level.BindText(1, level_id).ok());
        REQUIRE(level.BindDouble(2, 2.5).ok());
        REQUIRE(level.Step(has_row).ok());
    }
    {
        SqliteStatement wall;
        REQUIRE(SqliteStatement::Prepare(
                    db,
                    "INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, "
                    "end_y, thickness, base_offset, height) VALUES (?1, ?2, 0, 0, 1, 0, 0.2, 0, "
                    "3);",
                    wall)
                    .ok());
        bool has_row = false;
        REQUIRE(wall.BindText(1, wall_id).ok());
        REQUIRE(wall.BindText(2, level_id).ok());
        REQUIRE(wall.Step(has_row).ok());
    }

    // ON DELETE RESTRICT: a Level that still hosts a wall cannot be deleted.
    REQUIRE_FALSE(Exec(db, "DELETE FROM levels;").ok());
    REQUIRE(ScalarInt64(db, "SELECT count(*) FROM levels;") == 1);
    // Deleting the wall first makes the Level deletable.
    REQUIRE(Exec(db, "DELETE FROM straight_walls;").ok());
    REQUIRE(Exec(db, "DELETE FROM levels;").ok());
    // ON DELETE CASCADE: removing an elements row removes its kind row.
    REQUIRE(Exec(db, "DELETE FROM elements;").ok());
    REQUIRE(ScalarInt64(db, "SELECT count(*) FROM elements;") == 0);

    // The metadata table holds only the singleton.
    REQUIRE_FALSE(
        Exec(db, "INSERT INTO document_metadata (singleton, format_tag) VALUES (2, 'x');").ok());
    REQUIRE_FALSE(
        Exec(db, "INSERT INTO document_metadata (singleton, format_tag) VALUES (1, 'x');").ok());
}

// ----------------------------------------------------------------------------
// SQLite statement numeric primitives
// ----------------------------------------------------------------------------

TEST_CASE("BindDouble and ColumnDouble round-trip IEEE doubles and keep NaN out",
          "[p1_t004][schema_v2][statement]") {
    SqliteConnection connection;
    REQUIRE(SqliteConnection::OpenInMemory(connection).ok());
    sqlite3* db = connection.handle();
    REQUIRE(Exec(db, "CREATE TABLE samples (idx INTEGER NOT NULL, v REAL NOT NULL);").ok());

    const std::vector<double> samples = {0.1,
                                         1.0 / 3.0,
                                         3.0,
                                         -7.0,
                                         123456.789012345,
                                         1.0e-300,
                                         std::numeric_limits<double>::denorm_min(),
                                         std::numeric_limits<double>::min(),
                                         std::numeric_limits<double>::max(),
                                         std::numeric_limits<double>::lowest(),
                                         std::numeric_limits<double>::epsilon()};
    {
        SqliteStatement insert;
        REQUIRE(
            SqliteStatement::Prepare(db, "INSERT INTO samples (idx, v) VALUES (?1, ?2);", insert)
                .ok());
        for (std::size_t i = 0; i < samples.size(); ++i) {
            bool has_row = false;
            REQUIRE(insert.BindInt64(1, static_cast<std::int64_t>(i)).ok());
            REQUIRE(insert.BindDouble(2, samples[i]).ok());
            REQUIRE(insert.Step(has_row).ok());
            REQUIRE(insert.Reset().ok());
        }
    }
    {
        SqliteStatement select;
        REQUIRE(SqliteStatement::Prepare(db, "SELECT idx, v FROM samples ORDER BY idx ASC;", select)
                    .ok());
        for (std::size_t i = 0; i < samples.size(); ++i) {
            bool has_row = false;
            REQUIRE(select.Step(has_row).ok());
            REQUIRE(has_row);
            const double read = select.ColumnDouble(1);
            // Bit-exact, not merely approximately equal.
            REQUIRE(std::memcmp(&read, &samples[i], sizeof(double)) == 0);
        }
    }
    // A NaN is stored as NULL by SQLite and therefore violates NOT NULL: a NaN
    // can never be persisted silently.
    {
        SqliteStatement insert;
        REQUIRE(
            SqliteStatement::Prepare(db, "INSERT INTO samples (idx, v) VALUES (99, ?1);", insert)
                .ok());
        REQUIRE(insert.BindDouble(1, std::numeric_limits<double>::quiet_NaN()).ok());
        bool has_row = false;
        REQUIRE_FALSE(insert.Step(has_row).ok());
    }
    // The pre-existing text / blob / int64 primitives are unchanged.
    {
        SqliteStatement statement;
        REQUIRE(SqliteStatement::Prepare(db, "SELECT ?1, ?2, ?3;", statement).ok());
        REQUIRE(statement.BindText(1, "text value").ok());
        REQUIRE(statement.BindBlob(2, Bytes({0x00, 0xFF, 0x10})).ok());
        REQUIRE(statement.BindInt64(3, -1234567890123LL).ok());
        bool has_row = false;
        REQUIRE(statement.Step(has_row).ok());
        REQUIRE(has_row);
        REQUIRE(statement.ColumnText(0) == "text value");
        REQUIRE(statement.ColumnBlob(1) == Bytes({0x00, 0xFF, 0x10}));
        REQUIRE(statement.ColumnInt64(2) == -1234567890123LL);
    }
}
