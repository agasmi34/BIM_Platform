# P1-VS2-T003 Architecture Gate

Status: APPROVED / FROZEN

## Commands

Add:
- CreateDoor
- ChangeDoor
- CreateWindow
- ChangeWindow

DeleteElement remains the only delete command.

No:
- DeleteDoor
- DeleteWindow
- RehostDoor
- RehostWindow
- generic hosted command

ChangeDoor and ChangeWindow preserve:
- ElementId
- host_wall_id

They may change only their defining hosted parameters.

## CommandResultCode

Existing values 0 through 10 remain unchanged.

Append only:
- 11 HostedOpeningOutOfBounds
- 12 HostedOpeningConflict

Document HostedOpeningOutOfBounds maps to command HostedOpeningOutOfBounds.
Document HostedOpeningConflict maps to command HostedOpeningConflict.

GraphRejected, RehostNotAllowed and InternalFailure map to InternalFailure.

InvalidElement preserves ValidationCode.

## Kind semantics

For type-specific change commands:

- globally absent id -> ElementNotFound
- id present as another element kind -> ElementKindMismatch

This applies to:
- ChangeStraightWallGeometry
- ChangeDoor
- ChangeWindow

## Query

Add:
- FindDoor
- FindWindow
- ListDoors
- ListWindows

All query functions:
- receive const Document&
- read committed state only
- perform no mutation
- expose no NodeId
- expose no persistence/runtime implementation details

Lists are deterministic ElementId ascending.

## Architecture enforcement

Expand existing mutation guards to include:

Document mutations:
- AddDoor
- AddWindow
- UpdateDoor
- UpdateWindow

Command mutations:
- CreateDoor
- ChangeDoor
- CreateWindow
- ChangeWindow

No architecture-rule weakening is authorized.

## Out of scope

Persistence -> P1-VS2-T004
Opening geometry -> P1-VS2-T005
Desktop/UAT -> P1-VS2-T006

ACR: NONE