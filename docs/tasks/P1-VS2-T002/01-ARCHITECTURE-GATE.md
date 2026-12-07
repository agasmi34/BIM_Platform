# BIM Platform - P1-VS2-T002 Architecture Gate

Status: APPROVED / FROZEN
Implementation Authorization: AUTHORIZED
ACR: NONE

## Ownership

P1-VS2-T002 extends the existing bim_document / bim::document module.

No new first-party module is introduced.
No production CMake dependency change is authorized.

## Authoritative model inputs

Door:
{id, host_wall_id, center_u, width, height}

Window:
{id, host_wall_id, center_u, width, height, sill_height}

The model-only structural validation from P1-VS2-T001 remains unchanged.

## Document public API delta

AddDoor
AddWindow
UpdateDoor
UpdateWindow
FindDoor
FindWindow
ListDoors
ListWindows

DeleteElement is extended.

## DocumentResultCode delta

Append only:

HostedOpeningOutOfBounds
HostedOpeningConflict

All existing numeric values and meanings remain stable.

Existing generic results are reused:

InvalidElement
DuplicateElementId
ElementNotFound
ElementKindMismatch
RehostNotAllowed
ElementHasDependents
NodeIdExhausted
GraphRejected
DerivedGeometryInvalid
RecomputeFailed
InternalFailure

## Identity law

ElementId remains durable BIM identity.

DependencyGraph::NodeId remains private runtime identity.

One live ElementId maps to exactly one NodeId.

ElementId namespace is global across:
Level
StraightWall
Door
Window

## Dependency law

Level -> StraightWall
Door -> StraightWall
Window -> StraightWall

Exactly one Level edge exists per wall.
Exactly one hosted edge exists per Door/Window.

No graph cycle.
No reverse host edge.
No derived pseudo-node.

## Hosted bounds

For C=center_u, O=width and L=wall length:

C - O/2 > 0
C + O/2 < L

Door:
height < wall.height

Window:
sill_height + height < wall.height

Equality is invalid.
No hidden epsilon.

## Conflict law

For every pair of Door/Window openings on the same wall, U intervals must be
strictly separated.

Overlap is rejected.
Touch is rejected.

Door/Door, Window/Window and Door/Window are all checked.

## Atomicity

Every mutation operates against staged private state.

Wall edits revalidate every hosted child before publication.

Any validation, graph, recompute, fit, conflict or internal failure produces
zero observable mutation.

## Delete law

Door/Window may be deleted.

StraightWall deletion is rejected with ElementHasDependents while any hosted
Door/Window remains.

Level deletion remains rejected while any StraightWall remains.

No cascade.
No automatic rehost.

## Geometry boundary

P1-VS2-T002 performs no OCCT Boolean operation and adds no public opening
geometry type.

Existing FindWallGeometry remains the existing neutral base wall extrusion.

Opening cutting belongs to P1-VS2-T005.

## Persistence safety

P1-VS2-T002 does not modify persistence schema.

Until P1-VS2-T004 schema v3 exists, Save must fail closed with
DocumentLifecycleResultCode::PersistenceFailure whenever the document contains
any Door or Window.

Level/StraightWall-only Save/Open behavior remains unchanged.

## Architecture protection

Existing architecture rules remain active.

No change to tools/architecture_checker.cmake is authorized by this task.

P1-VS2-T003 must extend command/query mutation-name protections before hosted
command/query implementation is authorized.