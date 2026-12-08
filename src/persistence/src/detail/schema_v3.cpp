#include "schema_v3.hpp"

#include "schema_v1.hpp"
#include "schema_v2.hpp"
#include "sqlite_statement.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bim::persistence::detail {

namespace {

// Fixed, first-party-authored DDL for the frozen schema-v3 BIM tables
// (document_metadata, levels and straight_walls are the schema-v2 constants,
// shared from schema_v2.hpp). Never built from caller-controlled input. The
// constants carry no trailing semicolon because SQLite records a table's CREATE
// text without one; ValidateSchemaV3 compares the recorded text against these
// constants after whitespace removal and upper-casing, so a table that was
// altered, re-created differently or hand-written to look similar is rejected
// rather than trusted.
constexpr std::string_view kCreateElements =
    "CREATE TABLE elements ("
    "element_id TEXT PRIMARY KEY NOT NULL, "
    "element_type INTEGER NOT NULL CHECK (element_type IN (1, 2, 3, 4))"
    ")";

constexpr std::string_view kCreateDoors =
    "CREATE TABLE doors ("
    "element_id TEXT PRIMARY KEY NOT NULL, "
    "host_wall_id TEXT NOT NULL, "
    "center_u REAL NOT NULL, "
    "width REAL NOT NULL, "
    "height REAL NOT NULL, "
    "FOREIGN KEY (element_id) REFERENCES elements(element_id) ON DELETE CASCADE, "
    "FOREIGN KEY (host_wall_id) REFERENCES straight_walls(element_id) ON DELETE RESTRICT"
    ")";

constexpr std::string_view kCreateWindows =
    "CREATE TABLE windows ("
    "element_id TEXT PRIMARY KEY NOT NULL, "
    "host_wall_id TEXT NOT NULL, "
    "center_u REAL NOT NULL, "
    "width REAL NOT NULL, "
    "height REAL NOT NULL, "
    "sill_height REAL NOT NULL, "
    "FOREIGN KEY (element_id) REFERENCES elements(element_id) ON DELETE CASCADE, "
    "FOREIGN KEY (host_wall_id) REFERENCES straight_walls(element_id) ON DELETE RESTRICT"
    ")";

struct ExpectedTable {
    std::string_view name;
    std::string_view create_sql;
};

// The six BIM tables, in creation order (parents before children).
constexpr std::array<ExpectedTable, 6> kBimTables = {{
    {"document_metadata", kSchemaV2CreateDocumentMetadata},
    {"elements", kCreateElements},
    {"levels", kSchemaV2CreateLevels},
    {"straight_walls", kSchemaV2CreateStraightWalls},
    {"doors", kCreateDoors},
    {"windows", kCreateWindows},
}};

// Every user table schema v3 may contain, in ascending name order (the order
// the sqlite_master query below returns them in).
constexpr std::array<std::string_view, 8> kExpectedUserTables = {
    "document_metadata",    "doors",  "elements",       "journal_entries",
    "journal_transactions", "levels", "straight_walls", "windows",
};

// Strips every whitespace character and upper-cases the rest, so the stored
// CREATE text and the expected DDL compare independently of layout and case.
std::string NormalizeSql(std::string_view sql) {
    std::string normalized;
    normalized.reserve(sql.size());
    for (const unsigned char c : sql) {
        if (std::isspace(c) != 0) {
            continue;
        }
        normalized.push_back(static_cast<char>(std::toupper(c)));
    }
    return normalized;
}

// Executes a fixed, first-party-authored statement that returns no row (DDL,
// BEGIN/COMMIT/ROLLBACK, a setter pragma, a fixed INSERT ... SELECT). `sql` must
// never be built from caller-controlled input. Each schema file keeps its own
// private copy of this helper, exactly as schema_v1.cpp, schema_v2.cpp and
// journal_store.cpp do.
[[nodiscard]] bim::foundation::Status ExecuteFixedStatement(sqlite3* db, std::string_view sql) {
    SqliteStatement statement;
    bim::foundation::Status status = SqliteStatement::Prepare(db, sql, statement);
    if (!status.ok()) {
        return status;
    }
    bool has_row = false;
    return statement.Step(has_row);
}

[[nodiscard]] bim::foundation::Status ReadSingleInt64(sqlite3* db, std::string_view sql,
                                                      std::int64_t& out_value) {
    SqliteStatement statement;
    bim::foundation::Status status = SqliteStatement::Prepare(db, sql, statement);
    if (!status.ok()) {
        return status;
    }
    bool has_row = false;
    status = statement.Step(has_row);
    if (!status.ok()) {
        return status;
    }
    if (!has_row) {
        return bim::foundation::Status::Error("schema v3: a fixed scalar query returned no row");
    }
    out_value = statement.ColumnInt64(0);
    return bim::foundation::Status::Ok();
}

[[nodiscard]] bim::foundation::Status FetchTableSql(sqlite3* db, std::string_view table,
                                                    bool& out_found, std::string& out_sql) {
    SqliteStatement statement;
    bim::foundation::Status status = SqliteStatement::Prepare(
        db, "SELECT sql FROM sqlite_master WHERE type='table' AND name = ?1;", statement);
    if (!status.ok()) {
        return status;
    }
    status = statement.BindText(1, table);
    if (!status.ok()) {
        return status;
    }
    bool has_row = false;
    status = statement.Step(has_row);
    if (!status.ok()) {
        return status;
    }
    out_found = has_row;
    if (has_row) {
        out_sql = statement.ColumnText(0);
    }
    return bim::foundation::Status::Ok();
}

[[nodiscard]] bim::foundation::Status ValidateBimTableDefinitions(sqlite3* db) {
    for (const ExpectedTable& expected : kBimTables) {
        bool found = false;
        std::string recorded_sql;
        bim::foundation::Status status = FetchTableSql(db, expected.name, found, recorded_sql);
        if (!status.ok()) {
            return status;
        }
        if (!found) {
            return bim::foundation::Status::Error("schema v3: required table \"" +
                                                  std::string(expected.name) + "\" is missing");
        }
        if (NormalizeSql(recorded_sql) != NormalizeSql(expected.create_sql)) {
            return bim::foundation::Status::Error("schema v3: table \"" +
                                                  std::string(expected.name) +
                                                  "\" does not match its frozen definition");
        }
    }
    return bim::foundation::Status::Ok();
}

[[nodiscard]] bim::foundation::Status ValidateNoUnexpectedObjects(sqlite3* db) {
    SqliteStatement statement;
    bim::foundation::Status status = SqliteStatement::Prepare(
        db,
        "SELECT name FROM sqlite_master WHERE type='table' AND substr(name,1,7) <> 'sqlite_' "
        "ORDER BY name ASC;",
        statement);
    if (!status.ok()) {
        return status;
    }
    std::vector<std::string> names;
    for (;;) {
        bool has_row = false;
        status = statement.Step(has_row);
        if (!status.ok()) {
            return status;
        }
        if (!has_row) {
            break;
        }
        names.push_back(statement.ColumnText(0));
    }
    const bool same_set = names.size() == kExpectedUserTables.size() &&
                          std::equal(names.begin(), names.end(), kExpectedUserTables.begin());
    if (!same_set) {
        return bim::foundation::Status::Error(
            "schema v3: the set of user tables is not exactly the frozen schema-v3 set");
    }

    // A view or trigger could silently redirect or alter what the store reads
    // and writes; schema v3 defines neither, so either one is rejected.
    std::int64_t extra_objects = 0;
    status = ReadSingleInt64(
        db, "SELECT count(*) FROM sqlite_master WHERE type IN ('view','trigger');", extra_objects);
    if (!status.ok()) {
        return status;
    }
    if (extra_objects != 0) {
        return bim::foundation::Status::Error(
            "schema v3: the database contains a view or trigger that schema v3 does not define");
    }
    return bim::foundation::Status::Ok();
}

[[nodiscard]] bim::foundation::Status ValidateMetadata(sqlite3* db) {
    SqliteStatement statement;
    bim::foundation::Status status = SqliteStatement::Prepare(
        db, "SELECT singleton, format_tag, typeof(format_tag) FROM document_metadata;", statement);
    if (!status.ok()) {
        return status;
    }
    std::int64_t rows = 0;
    bool well_formed = false;
    for (;;) {
        bool has_row = false;
        status = statement.Step(has_row);
        if (!status.ok()) {
            return status;
        }
        if (!has_row) {
            break;
        }
        ++rows;
        well_formed = statement.ColumnInt64(0) == 1 && statement.ColumnText(2) == "text" &&
                      statement.ColumnText(1) == kDocumentFormatTag;
    }
    if (rows != 1 || !well_formed) {
        return bim::foundation::Status::Error(
            "schema v3: document_metadata must hold exactly one well-formed row");
    }
    return bim::foundation::Status::Ok();
}

// Turns a database that holds the complete schema-v2 BIM tables (inside an open
// transaction) into one that holds the schema-v3 BIM tables. Every element,
// Level and StraightWall row is carried over unchanged, in element_id order.
//
// The v2 elements CHECK only admits codes 1 and 2, so the table must be
// rebuilt. levels and straight_walls reference elements, and dropping a parent
// table with foreign keys enabled implicitly deletes (and therefore cascades
// through) its rows, so the rows are first copied into TEMP tables and the
// children are dropped before their parents. The recreated levels and
// straight_walls use the very same frozen DDL text. TEMP tables never appear in
// sqlite_master and are dropped before the delta ends. The caller owns
// BEGIN/COMMIT/ROLLBACK and the user_version bump.
[[nodiscard]] bim::foundation::Status ApplyV3Delta(sqlite3* db) {
    static constexpr std::array<std::string_view, 3> kSnapshotAndDrop = {
        "CREATE TEMP TABLE v3_carry_elements AS SELECT element_id, element_type FROM elements;",
        "CREATE TEMP TABLE v3_carry_levels AS SELECT element_id, elevation FROM levels;",
        "CREATE TEMP TABLE v3_carry_walls AS SELECT element_id, level_id, start_x, start_y, "
        "end_x, end_y, thickness, base_offset, height FROM straight_walls;",
    };
    for (const std::string_view sql : kSnapshotAndDrop) {
        const bim::foundation::Status status = ExecuteFixedStatement(db, sql);
        if (!status.ok()) {
            return status;
        }
    }

    // Children before parents.
    static constexpr std::array<std::string_view, 3> kDrops = {
        "DROP TABLE straight_walls;",
        "DROP TABLE levels;",
        "DROP TABLE elements;",
    };
    for (const std::string_view sql : kDrops) {
        const bim::foundation::Status status = ExecuteFixedStatement(db, sql);
        if (!status.ok()) {
            return status;
        }
    }

    // Parents before children. kBimTables[0] (document_metadata) is untouched.
    for (std::size_t i = 1; i < kBimTables.size(); ++i) {
        const bim::foundation::Status status = ExecuteFixedStatement(db, kBimTables[i].create_sql);
        if (!status.ok()) {
            return status;
        }
    }

    static constexpr std::array<std::string_view, 6> kRestore = {
        "INSERT INTO elements (element_id, element_type) "
        "SELECT element_id, element_type FROM v3_carry_elements ORDER BY element_id;",
        "INSERT INTO levels (element_id, elevation) "
        "SELECT element_id, elevation FROM v3_carry_levels ORDER BY element_id;",
        "INSERT INTO straight_walls (element_id, level_id, start_x, start_y, end_x, end_y, "
        "thickness, base_offset, height) "
        "SELECT element_id, level_id, start_x, start_y, end_x, end_y, thickness, base_offset, "
        "height FROM v3_carry_walls ORDER BY element_id;",
        "DROP TABLE temp.v3_carry_walls;",
        "DROP TABLE temp.v3_carry_levels;",
        "DROP TABLE temp.v3_carry_elements;",
    };
    for (const std::string_view sql : kRestore) {
        const bim::foundation::Status status = ExecuteFixedStatement(db, sql);
        if (!status.ok()) {
            return status;
        }
    }
    return bim::foundation::Status::Ok();
}

// Validates the complete schema-v3 result and only then sets user_version = 3.
// The caller owns BEGIN/COMMIT/ROLLBACK.
[[nodiscard]] bim::foundation::Status FinishSchemaV3InTransaction(sqlite3* db) {
    bim::foundation::Status status = ValidateSchemaV3(db);
    if (status.ok()) {
        status = ExecuteFixedStatement(db, "PRAGMA user_version = 3;");
    }
    return status;
}

// Runs `body` inside one BEGIN IMMEDIATE transaction: COMMIT on success, a
// ROLLBACK that preserves the original failure on any failure. The body issues
// no transaction control of its own.
template <typename Body>
[[nodiscard]] bim::foundation::Status RunInImmediateTransaction(sqlite3* db, Body&& body) {
    bim::foundation::Status status = ExecuteFixedStatement(db, "BEGIN IMMEDIATE;");
    if (!status.ok()) {
        return status;
    }
    status = body();
    if (!status.ok()) {
        // The original failure is what the caller needs to see, regardless of
        // whether the rollback itself succeeds.
        (void)ExecuteFixedStatement(db, "ROLLBACK;");
        return status;
    }
    status = ExecuteFixedStatement(db, "COMMIT;");
    if (!status.ok()) {
        (void)ExecuteFixedStatement(db, "ROLLBACK;");
    }
    return status;
}

} // namespace

bim::foundation::Status ValidateSchemaV3(sqlite3* db) {
    bim::foundation::Status status = ValidateSchemaV1(db);
    if (!status.ok()) {
        return status;
    }
    status = ValidateNoUnexpectedObjects(db);
    if (!status.ok()) {
        return status;
    }
    status = ValidateBimTableDefinitions(db);
    if (!status.ok()) {
        return status;
    }
    return ValidateMetadata(db);
}

bim::foundation::Status BootstrapSchemaV3(sqlite3* db) {
    return RunInImmediateTransaction(db, [db]() -> bim::foundation::Status {
        std::int64_t version = -1;
        bim::foundation::Status status = ReadUserVersion(db, version);
        if (!status.ok()) {
            return status;
        }
        bool has_user_tables = false;
        status = HasPreExistingUserTables(db, has_user_tables);
        if (!status.ok()) {
            return status;
        }
        if (version != 0 || has_user_tables) {
            return bim::foundation::Status::Error(
                "schema v3: bootstrap requires user_version 0 and no pre-existing user table");
        }
        status = CreateSchemaV1Tables(db);
        if (!status.ok()) {
            return status;
        }
        status = CreateSchemaV2BimTables(db);
        if (!status.ok()) {
            return status;
        }
        status = ApplyV3Delta(db);
        if (!status.ok()) {
            return status;
        }
        return FinishSchemaV3InTransaction(db);
    });
}

bim::foundation::Status MigrateSchemaV1ToV3(sqlite3* db) {
    return RunInImmediateTransaction(db, [db]() -> bim::foundation::Status {
        std::int64_t version = -1;
        bim::foundation::Status status = ReadUserVersion(db, version);
        if (!status.ok()) {
            return status;
        }
        if (version != kSchemaV1Version) {
            return bim::foundation::Status::Error(
                "schema v3: 1 -> 3 migration requires user_version 1, found " +
                std::to_string(version));
        }
        status = ValidateSchemaV1(db);
        if (!status.ok()) {
            return status;
        }
        status = CreateSchemaV2BimTables(db);
        if (!status.ok()) {
            return status;
        }
        status = ApplyV3Delta(db);
        if (!status.ok()) {
            return status;
        }
        return FinishSchemaV3InTransaction(db);
    });
}

bim::foundation::Status MigrateSchemaV2ToV3(sqlite3* db) {
    return RunInImmediateTransaction(db, [db]() -> bim::foundation::Status {
        std::int64_t version = -1;
        bim::foundation::Status status = ReadUserVersion(db, version);
        if (!status.ok()) {
            return status;
        }
        if (version != kSchemaV2Version) {
            return bim::foundation::Status::Error(
                "schema v3: 2 -> 3 migration requires user_version 2, found " +
                std::to_string(version));
        }
        status = ValidateSchemaV2(db);
        if (!status.ok()) {
            return status;
        }
        status = ApplyV3Delta(db);
        if (!status.ok()) {
            return status;
        }
        return FinishSchemaV3InTransaction(db);
    });
}

bim::foundation::Status OpenOrCreateSchemaV3(const std::filesystem::path& path,
                                             SqliteConnection& out) {
    SqliteConnection connection;
    bim::foundation::Status status = SqliteConnection::OpenFileWithPolicy(path, connection);
    if (!status.ok()) {
        return status;
    }

    std::int64_t version = 0;
    status = ReadUserVersion(connection.handle(), version);
    if (!status.ok()) {
        return status;
    }

    if (version == 0) {
        bool has_user_tables = false;
        status = HasPreExistingUserTables(connection.handle(), has_user_tables);
        if (!status.ok()) {
            return status;
        }
        if (has_user_tables) {
            return bim::foundation::Status::Error(
                "schema v3: user_version is 0 but pre-existing user table(s) were found; "
                "refusing to bootstrap over an unknown schema");
        }
        status = BootstrapSchemaV3(connection.handle());
        if (!status.ok()) {
            return status;
        }
    } else if (version == kSchemaV1Version) {
        status = MigrateSchemaV1ToV3(connection.handle());
        if (!status.ok()) {
            return status;
        }
    } else if (version == kSchemaV2Version) {
        status = MigrateSchemaV2ToV3(connection.handle());
        if (!status.ok()) {
            return status;
        }
    } else if (version == kSchemaV3Version) {
        status = ValidateSchemaV3(connection.handle());
        if (!status.ok()) {
            return status;
        }
    } else if (version > kSchemaV3Version) {
        return bim::foundation::Status::Error("schema v3: database user_version " +
                                              std::to_string(version) +
                                              " is newer than this build supports (max 3)");
    } else {
        return bim::foundation::Status::Error("schema v3: database user_version " +
                                              std::to_string(version) + " is invalid (negative)");
    }

    out = std::move(connection);
    return bim::foundation::Status::Ok();
}

} // namespace bim::persistence::detail
