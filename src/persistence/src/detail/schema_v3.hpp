#pragma once

#include "schema_v2.hpp"
#include "sqlite_connection.hpp"

#include "bim/foundation/status.hpp"

#include <cstdint>
#include <filesystem>

namespace bim::persistence::detail {

// P1-VS2-T004 Persistence Schema v3. PRAGMA user_version remains the ONLY
// schema-version authority. Schema v3 keeps the frozen journal tables, the
// document_metadata, levels and straight_walls tables exactly as schema v2
// defines them, widens the elements.element_type CHECK to the four element
// codes below and adds the two hosted-element tables doors and windows. Each
// hosted row identifies its host wall by the host StraightWall's canonical
// ElementId text (a foreign key to straight_walls); no NodeId, dependency graph
// or geometry is ever persisted. Everything here is private to
// src/persistence/src/detail/: no public persistence header exposes it and no
// raw SQLite handle ever leaves this directory's callers.
inline constexpr std::int64_t kSchemaV3Version = 3;

// element_type encoding of the schema-v3 elements table. Codes 1 and 2 are the
// schema-v2 codes (kElementTypeLevel, kElementTypeStraightWall) and never change.
inline constexpr std::int64_t kElementTypeDoor = 3;
inline constexpr std::int64_t kElementTypeWindow = 4;

// Opens a local file-backed database at `path` (frozen file runtime policy via
// SqliteConnection::OpenFileWithPolicy), then applies the frozen schema-v3
// authority rule:
//
//   user_version == 0, no pre-existing user table -> direct, atomic 0 -> 3
//     bootstrap (journal tables + the complete v3 BIM tables + metadata +
//     user_version = 3 in ONE transaction; versions 1 and 2 are never observable)
//   user_version == 0, a pre-existing user table  -> reject, zero mutation
//   user_version == 1 -> validate the frozen schema-v1 journal structure, then
//     migrate atomically 1 -> 3 (the legacy journal is preserved exactly)
//   user_version == 2 -> validate the complete schema v2, then migrate
//     atomically 2 -> 3 (Level and StraightWall state and the journal preserved)
//   user_version == 3 -> validate the complete schema v3; accept only if valid
//   user_version  > 3 -> reject as an unsupported newer schema, no mutation
//   user_version  < 0 -> reject as invalid, fail closed
//
// On any failure `out` is left unmodified and the connection (if one was
// opened) is closed.
[[nodiscard]] bim::foundation::Status OpenOrCreateSchemaV3(const std::filesystem::path& path,
                                                           SqliteConnection& out);

// Structurally validates that `db` holds exactly the complete schema v3: the
// frozen schema-v1 journal structure; the six BIM tables with exactly their
// frozen DDL (columns, types, NOT NULL, primary keys, CHECK constraints and
// foreign keys with their ON DELETE actions); no other user table, no view and
// no trigger; and exactly one well-formed document_metadata row. Read-only.
[[nodiscard]] bim::foundation::Status ValidateSchemaV3(sqlite3* db);

// Direct atomic 0 -> 3 bootstrap in one BEGIN IMMEDIATE / COMMIT transaction.
// Re-checks inside the transaction that user_version is 0 and that no user table
// exists, builds the journal tables and the complete v3 BIM tables, validates the
// complete result and only then sets user_version = 3. Any failure rolls back,
// leaving user_version 0 and no table observable.
[[nodiscard]] bim::foundation::Status BootstrapSchemaV3(sqlite3* db);

// Atomic 1 -> 3 migration in one BEGIN IMMEDIATE / COMMIT transaction. Validates
// the frozen schema-v1 journal structure, creates ONLY the new BIM state, then
// validates the complete result before setting user_version = 3. Any failure
// rolls back, leaving version 1 and every committed journal row exactly as they
// were. Nothing is inferred from journal payloads: the migrated snapshot is empty.
[[nodiscard]] bim::foundation::Status MigrateSchemaV1ToV3(sqlite3* db);

// Atomic 2 -> 3 migration in one BEGIN IMMEDIATE / COMMIT transaction. Validates
// the complete schema v2, rebuilds the BIM tables under their v3 definitions
// carrying every element, Level and StraightWall row over unchanged, adds the
// empty doors and windows tables, validates the complete result and only then
// sets user_version = 3. The journal tables are not touched. Any failure rolls
// back, leaving version 2 and all state exactly as it was.
[[nodiscard]] bim::foundation::Status MigrateSchemaV2ToV3(sqlite3* db);

} // namespace bim::persistence::detail
