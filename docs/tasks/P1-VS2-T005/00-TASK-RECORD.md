# P1-VS2-T005 - Hosted Opening Geometry & Viewport Bridge

## Lifecycle

Task: P1-VS2-T005

Branch:
task/P1-VS2-T005-hosted-opening-geometry-viewport-bridge

Worktree:
D:\Projects\BIM-Platform-WT-P1-VS2-T005

Frozen baseline commit:
e15cb03fe74f7ee5298acd0302612f6ea49aa655

Frozen baseline tree:
923d9dc52da9fa8848f30c14be9f989a40fd74e7

## Objective

Complete the VS2 geometry path:

StraightWall
+ hosted Door / Window
-> deterministic project-neutral opening specification
-> real wall Boolean subtraction
-> neutral tessellation
-> RenderMeshData
-> existing viewport / bgfx boundary.

Door and Window remain semantic BIM elements hosted by exactly one
StraightWall. Their geometry in this task is the wall opening only.

## Existing accepted runtime

P1-VS2-T002 already owns:

- Door and Window live state;
- exactly one StraightWall host;
- hosted -> StraightWall dependency edges;
- exact fit validation;
- exact non-overlap and non-touch validation;
- wall-edit revalidation;
- hosted mutation dirtiness propagation to the wall;
- staged whole-mutation atomicity.

Hosted elements do not own independent derived geometry nodes.

The wall remains the derived-geometry owner.

## Persistence

P1-VS2-T004 schema v3 remains authoritative.

Save persists Level, StraightWall, Door and Window.

Open reconstructs runtime and derived geometry from durable BIM state.

T005 persists no:

- OCCT shape;
- mesh;
- topology identity;
- face or edge index;
- runtime NodeId;
- viewport resource.

No schema v4 is authorized.

## Host-local geometry

For StraightWall:

U = normalize(start -> end)
W = +Z
V = W x U

center_u is a physical distance from the ordered wall start.

Door opening:
- center = center_u;
- width = width;
- bottom = wall base;
- height = door.height.

Window opening:
- center = center_u;
- width = width;
- bottom = wall base + sill_height;
- height = window.height.

Every opening cuts through the complete wall thickness.

## Determinism

Doors and Windows hosted by one wall are combined and sorted by hosted
ElementId ascending before cutter construction.

Creation order, NodeId, SQLite order and OCCT topology order do not control
the result.

## Validation authority

Existing hosted domain rules remain authoritative:

- center_u - width / 2 > 0;
- center_u + width / 2 < wall length;
- Door height < wall height;
- Window sill_height + height < wall height;
- hosted U intervals are strictly separated;
- touching is rejected.

No domain epsilon, clipping, shift, resize or merge is introduced.

## Geometry

Conceptual result:

WallSolid
- Opening1
- Opening2
- ...
- OpeningN
= FinalWallSolid

The viewport receives tessellation of the final cut wall.

A fake visual overlay is not acceptable.

## Atomicity

No partial domain state, partial wall solid or partial render mesh is
published on failure.

## Lifecycle state

A1 = PASS / CLOSED
A2 = APPROVED / FROZEN / CLOSED
A3 = PASS / CLOSED
A4 = PASS / CLOSED
A4-R1 = PASS / CLOSED
A5 = APPROVED / FROZEN / CLOSED
A6-R1 = PASS / CLOSED

A6-R2 = AUTHORIZED / OPEN

Implementation authorization has not been issued.

## ACR

ACR = NONE