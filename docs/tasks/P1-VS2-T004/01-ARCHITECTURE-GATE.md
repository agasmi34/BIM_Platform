# P1-VS2-T004 - Architecture Gate

Architecture ID:
BIM-AG-P1-VS2-T004

Status:
APPROVED / FROZEN

ACR:
NONE

## 1. Schema authority

PRAGMA user_version remains the only schema-version authority.

Current schema after this task:

user_version = 3

No competing schema-version field is permitted.

document_metadata remains semantically unchanged and its format tag is not
a schema-version authority.

## 2. Element encoding

Existing values remain frozen:

1 = Level
2 = StraightWall

Append only:

3 = Door
4 = Window

No renumbering is permitted.

One global ElementId namespace remains authoritative across all four kinds.

## 3. Schema-v3 durable state

Existing durable tables remain:

journal_transactions
journal_entries
document_metadata
elements
levels
straight_walls

Schema v3 adds exactly:

doors
windows

Door durable values:

id
host_wall_id
center_u
width
height

Window durable values:

id
host_wall_id
center_u
width
height
sill_height

Door.host_wall_id and Window.host_wall_id reference StraightWall durable
identity.

## 4. Identity

ElementId remains durable BIM identity.

Canonical persistence remains exactly the project-owned lowercase
36-character textual representation.

DependencyGraph NodeId is runtime-only and is never persisted.

## 5. Non-persisted state

Do not persist:

NodeId
ElementId-to-NodeId mapping
allocator state
dependency graph runtime state
dirty state
recompute plans
graph snapshots
derived geometry
OCCT topology or handles
opening Boolean results
viewport meshes
GPU data
transient face indices

## 6. Migration law

Empty schema 0 with no user tables:
direct atomic 0 -> 3.

Schema 0 with any pre-existing user table:
reject with zero mutation.

Valid schema 1:
validate schema v1 first, then migrate atomically to complete v3.
No observable committed schema v2 intermediate state.

Valid schema 2:
validate schema v2 first, preserve all Level, StraightWall and journal
state, then migrate atomically to complete v3.

Schema 3:
validate complete v3 before use.

Schema greater than 3 or invalid:
fail closed with zero mutation.

Any failed migration rolls back completely.

## 7. Schema-v2 reuse

schema_v2 remains a frozen historical schema.

A narrowly-scoped detail helper may be extracted from schema_v2.hpp/cpp
to create the frozen v2 BIM tables and metadata inside a caller-owned
transaction without setting user_version.

Existing schema-v2 bootstrap and migration must reuse that helper and
retain their previous behavior.

Schema-v3 implementation must not duplicate an independently drifting copy
of the schema-v2 table definitions.

## 8. Public persistence boundary

DocumentSnapshot extends to exactly:

Level
StraightWall
Door
Window

SaveDocument and LoadDocument retain their existing public role.

No SQLite type crosses the public persistence boundary.

## 9. Document lifecycle

Document::Save includes all four element kinds.

The temporary P1-VS2-T002 rule that hosted state makes Save fail is
retired by this task.

Document::Open rebuilds fresh runtime state from durable BIM parameters.

Reconstruction order is:

Level
StraightWall
Door
Window

Normal Document validation, host-fit, conflict and dependency invariants
must be applied before the reconstructed state is published.

Failed Open leaves the target Document unchanged.

## 10. Dependencies after reopen

Reconstruct:

Level -> StraightWall
Door -> StraightWall
Window -> StraightWall

No runtime graph identity is restored from disk.

## 11. Journal coordination

Existing record kinds remain unchanged:

bim.document.add_level.v1
bim.document.update_level_elevation.v1
bim.document.add_straight_wall.v1
bim.document.update_straight_wall.v1
bim.document.delete_element.v1

Add:

bim.document.add_door.v1
bim.document.update_door.v1
bim.document.add_window.v1
bim.document.update_window.v1

Door/Window deletion uses the existing:

bim.document.delete_element.v1

Every successful hosted mutation prepares exactly one transaction with
exactly one record.

Failed mutations prepare no journal record.

## 12. Save atomicity

One SQLite transaction persists:

authoritative snapshot
+
all pending journal transactions

Both become durable or neither does.

A failed Save does not clear pending journal state.

## 13. Architecture boundary

Persistence remains below document.

Allowed:

persistence -> foundation/model/transactions/SQLite
document -> persistence/transactions privately

Forbidden:

persistence -> document
persistence -> commands
persistence -> query
commands -> persistence
query -> persistence

Existing R21 and R22 remain sufficient and semantically unchanged.

No architecture checker or architecture fixture change is authorized.

## 14. Explicit exclusions

No opening Boolean geometry.
No tessellation.
No viewport work.
No desktop/UI workflow.
No rehost.
No cascade deletion.
No generic hosting framework.
No event sourcing.
No journal replay.
No undo/redo.
No autosave.
No incremental persistence.
No collaboration/cloud sync.
No new third-party dependency.

Opening geometry belongs to P1-VS2-T005.

## 15. ACR

ACR = NONE