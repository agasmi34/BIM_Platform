# ==============================================================================
# tools/architecture_checker.cmake
#
# Dependency-free (no Python) mechanical architecture-boundary checker for
# BIM Platform, run via `cmake -P` (Implementation Brief Phase J: "Prefer a
# CMake script (cmake -P) or another dependency-free repository mechanism.
# Do not add Python only for this checker in P0-T001.").
#
# Usage:
#   cmake -DBIM_ARCH_CHECK_ROOT=<path> [-DBIM_ARCH_CHECK_RULE=<rule>] -P tools/architecture_checker.cmake
#
# BIM_ARCH_CHECK_ROOT is scanned as if it were the repository's src/
# directory: this script looks for <root>/<module>/... below it. This lets
# the SAME script be run both against the real src/ tree
# (CTest test: arch_repository_boundaries, must PASS) and against the
# controlled bad fixture under tests/fixtures/bad_architecture/
# (CTest test: arch_checker_detects_violation, the checker must FAIL here -
# see tests/architecture/CMakeLists.txt, which sets WILL_FAIL TRUE on that
# test so CTest reports it as passing only when this script correctly
# rejects the fixture).
#
# BIM_ARCH_CHECK_RULE (added P0-T002 Phase C-M, Amendment 01 AA-C09; extended
# P0-T003; extended P0-T004 Phase F; extended P0-T005; extended P0-T006;
# extended P1-T002; extended P1-T003)
# selects which rule group to run:
#   ALL                          (default) - every rule below (R1-R20)
#   GEOMETRY_API_NO_OCCT_LEAK    - only R6
#   GEOMETRY_OCCT_ONLY_KERNEL_OWNER - only R7
#   VIEWPORT_PUBLIC_NEUTRAL      - only R8  (P0-T003)
#   QT_DESKTOP_ONLY              - only R9  (P0-T003)
#   BGFX_VIEWPORT_OWNER          - only R10 (P0-T003)
#   NO_DIRECT_D3D                - only R11 (P0-T003)
#   SQLITE_PERSISTENCE_ONLY      - only R12 (P0-T004 Phase F)
#   PERSISTENCE_PUBLIC_NEUTRAL   - only R13 (P0-T004 Phase F)
#   IFC_OPEN_SHELL_ONLY_IFC_OWNER - only R14 (P0-T005)
#   IFC_PUBLIC_NEUTRAL           - only R15 (P0-T005)
#   ODA_DRAWINGS_ONLY_DWG_OWNER  - only R16 (P0-T006)
#   DWG_PUBLIC_NEUTRAL           - only R17 (P0-T006)
#   DOCUMENT_PUBLIC_RUNTIME_NEUTRAL - only R18 (P1-T002)
#   COMMANDS_PUBLIC_BOUNDARY     - only R19 (P1-T003)
#   QUERY_READ_ONLY_BOUNDARY     - only R20 (P1-T003)
# This selector exists so each single-rule CTest test (arch_geometry_api_no_occt_leak,
# arch_geometry_occt_only_kernel_owner, and, as of P0-T003,
# arch_viewport_public_neutral / arch_qt_desktop_only / arch_bgfx_viewport_owner /
# arch_no_direct_d3d, and, as of P0-T004 Phase F,
# arch_sqlite_persistence_only / arch_persistence_public_neutral, and, as of
# P0-T005, arch_ifc_openshell_only_ifc_owner / arch_ifc_public_neutral, and,
# as of P0-T006, arch_p0_t006_oda_owner / arch_p0_t006_dwg_public_neutral, and,
# as of P1-T002, arch_document_public_runtime_neutral, and, as of P1-T003,
# arch_commands_public_boundary / arch_query_read_only_boundary -
# tests/architecture/CMakeLists.txt) can each exercise exactly one rule,
# while arch_repository_boundaries and arch_checker_detects_violation
# continue to omit BIM_ARCH_CHECK_RULE entirely and so continue to run
# every rule (ALL), preserving their pre-P0-T002 behavior unchanged.
#
# Rules enforced:
#   R1 - no OCCT/Qt/SQLite/ODA/IfcOpenShell tokens in <root>/model/include/**
#   R2 - foundation (<root>/foundation/include/** and <root>/foundation/src/**)
#        references no project module and no third-party dependency
#   R3 - no "sqlite3" token anywhere under <root>/commands/**
#   R4 - no raw OCCT tokens in <root>/viewport/** or <root>/desktop/**
#        headers, if any exist yet
#   R5 - <root>/foundation/CMakeLists.txt (if present) contains no
#        non-comment target_link_libraries() line
#   R6 - (P0-T002; Amendment 01 AA-C09) no OCCT token in
#        <root>/geometry/api/include/** - the public geometry_api surface
#        must stay OCCT-free (Implementation Brief section 6, "no OCCT type
#        may appear here")
#   R7 - (P0-T002; Amendment 01 AA-C09) no OCCT token anywhere under
#        BIM_ARCH_CHECK_ROOT outside <root>/geometry/occt/** -
#        bim_geometry_occt remains the ONLY OCCT owner (Architecture Gate
#        AG-006, generalized repository-wide rather than only checked
#        against bim_geometry_occt's own CMakeLists.txt link graph)
#   R8 - (P0-T003) bim::viewport's public contract stays neutral: no
#        Qt/bgfx/D3D/Windows/OCCT/BIM-semantic token under
#        <root>/viewport/include/** or <root>/viewport/bgfx/include/**
#        (Implementation Brief BIM-TASK-P0-T003-CLAUDE v1.0 sections 4-9:
#        the neutral contract depends on nothing first-party and nothing
#        third-party beyond the standard library, and bim::viewport_bgfx's
#        one public header exposes zero bgfx types via pimpl)
#   R9 - (P0-T003) no Qt token anywhere under BIM_ARCH_CHECK_ROOT outside
#        <root>/desktop/** - bim_desktop_spike remains the ONLY Qt owner
#        (Brief section 11), mirroring R7's ownership-partition pattern
#   R10 - (P0-T003) no bgfx token anywhere under BIM_ARCH_CHECK_ROOT
#        outside <root>/viewport/bgfx/** - bim_viewport_bgfx remains the
#        ONLY bgfx owner (Brief section 9), mirroring R7's
#        ownership-partition pattern
#   R11 - (P0-T003) no direct D3D11/DXGI token anywhere under
#        BIM_ARCH_CHECK_ROOT, with NO exception directory (not even
#        <root>/viewport/bgfx/**) - D3D11 is reached ONLY through bgfx
#        itself, never called directly by any first-party BIM Platform
#        code (Brief section 9). Deliberately stricter than a bare "no
#        direct D3D11" framing: this also forbids the dxgi.h/IDXGI
#        tokens, disclosed as an intentional addition rather than a
#        literal restatement of the Brief text.
#   R12 - (P0-T004 Phase F) SQLITE_PERSISTENCE_ONLY: raw SQLite API
#        ownership belongs only to <root>/persistence/**. No SQLite
#        implementation token (#include <sqlite3.h>, #include "sqlite3.h",
#        sqlite3_, SQLITE_, sqlite3*, sqlite3 *) may appear in any
#        first-party C/C++ source/header file under BIM_ARCH_CHECK_ROOT
#        outside <root>/persistence/** (Architecture Gate rule
#        R12/SQLITE_PERSISTENCE_ONLY). Mirrors R7/R9/R10's
#        ownership-partition pattern exactly.
#   R13 - (P0-T004 Phase F) PERSISTENCE_PUBLIC_NEUTRAL: bim::persistence's
#        public contract stays vendor-neutral - no SQLite implementation
#        token under <root>/persistence/include/** (Architecture Gate rule
#        R13/PERSISTENCE_PUBLIC_NEUTRAL). This is the public-boundary rule;
#        R12 is the ownership rule. Deliberately scoped to
#        persistence/include/** only, so it never scans
#        <root>/persistence/src/detail/** - private detail headers there
#        (schema_v1.hpp, journal_store.hpp) are not public API and are not
#        in this rule's file list at all, so an opaque private sqlite3*
#        signature there can never trigger R13 (see Implementation Brief
#        BIM-TASK-P0-T004-CLAUDE v1.0 Phase F section 7).
#   R14 - (P0-T005) IFC_OPEN_SHELL_ONLY_IFC_OWNER: IfcOpenShell-specific
#        tokens are permitted only under <root>/interop/ifc/** (Execution
#        Packet v1.1 section 10; Implementation Brief
#        BIM-TASK-P0-T005-CLAUDE v1.0 section 13). Mirrors R7/R9/R10's
#        ownership-partition pattern, but - per the Brief's own explicit
#        instruction - uses identifier-aware/token-boundary matching for
#        every token (bim_scan_files_for_boundary_tokens_ignoring_comments()
#        / bim_scan_files_for_case_sensitive_boundary_tokens_ignoring_comments(),
#        the same helpers RD1-05/RD1-05A added for R7/R8/R10's "Handle("/
#        "bgfx::"/"BGFX_"), specifically to avoid R12/R13's known latent
#        plain-substring false-positive class. R12/R13 are deliberately NOT
#        touched or refactored by this addition (Brief section 13: "Do not
#        repair or refactor R12/R13 as part of P0-T005").
#   R15 - (P0-T005) IFC_PUBLIC_NEUTRAL: bim::ifc's public contract stays
#        vendor-neutral - no IfcOpenShell/IfcParse/IfcUtil/Ifc4 token under
#        <root>/interop/ifc/include/** (Execution Packet v1.1 section 10;
#        Brief section 13). Mirrors R6/R8/R13's public-header-neutrality
#        pattern exactly, including using the existing plain comment-aware
#        substring helper (not the boundary-aware one) - consistent with
#        R6/R8/R13's own precedent, since a public-header file set is small
#        and entirely first-party-authored, unlike R14's repository-wide
#        scan.
#   R16 - (P0-T006) ODA_DRAWINGS_ONLY_DWG_OWNER: ODA Drawings-specific
#        tokens are permitted only under <root>/interop/dwg/** (Execution
#        Packet BIM-AA-P0-T006 v1.0 section 3). Mirrors R7/R9/R10/R12's
#        ownership-partition pattern AND their plain-substring matcher
#        (bim_scan_files_for_tokens_ignoring_comments()) - deliberately NOT
#        R14's boundary-aware helper, since ODA's own type/macro names
#        (OdDb*, OdGe*, OdGi*, OdRx*, TD_*, ...) are prefix-style C++
#        identifiers with no "::"-qualified namespace form the way
#        IfcOpenShell::/IfcParse:: are, so they carry the same low
#        suffix-collision risk R12/R13's own tokens do, not R7/R8/R10's
#        "Handle("/"bgfx::" false-positive class.
#   R17 - (P0-T006) DWG_PUBLIC_NEUTRAL: bim::dwg's public contract stays
#        vendor-neutral - no ODA Drawings token under
#        <root>/interop/dwg/include/** (Execution Packet BIM-AA-P0-T006 v1.0
#        section 3). Mirrors R6/R8/R13/R15's public-header-neutrality
#        pattern exactly, including reusing the same plain comment-aware
#        substring helper and the same token set as R16, for the same
#        low-false-positive-risk reason R15 gives for reusing R14's token
#        set against a small, entirely first-party-authored public header
#        set.
#   R18 - (P1-T002) DOCUMENT_PUBLIC_RUNTIME_NEUTRAL: bim::document's public
#        contract stays free of dependency-graph runtime identities and of
#        persistence/transaction internals - no token from the frozen R18 set
#        (dependency-graph include path/namespace, the runtime node identity,
#        graph result/plan/snapshot types, persistence and transaction
#        include paths/namespaces, journal transaction/record types) in real
#        code under <root>/document/include/** (Architecture Gate
#        BIM-AG-P1-T002 section 16). Mirrors R6/R8/R13/R15/R17's
#        public-header-neutrality pattern, including their plain
#        comment-aware substring helper for every token, with one narrow
#        exact-identifier exemption (the document-owned result code
#        NodeIdExhausted) - see this file's own P1-T002 ADDITION NOTE below.
#   R19 - (P1-T003) COMMANDS_PUBLIC_BOUNDARY: bim::commands depends on
#        bim::document only. No dependency-graph, transaction, persistence,
#        SQLite, geometry_occt, Qt, bgfx, ODA or IfcOpenShell token in real code
#        anywhere under <root>/commands/** or in the non-comment lines of
#        <root>/commands/CMakeLists.txt, and no runtime graph identity or type
#        (NodeId, GraphResult, RecomputePlan, GraphSnapshot, DependencyGraph,
#        JournalTransaction, JournalRecord) in the public headers
#        <root>/commands/include/** (Architecture Gate BIM-AG-P1-T003 sections
#        2, 4 and 11).
#   R20 - (P1-T003) QUERY_READ_ONLY_BOUNDARY: bim::query is strictly read-only.
#        In real code anywhere under <root>/query/** the only permitted use of
#        the Document type is a const reference, no Document mutation or command
#        name is called, const_cast is not used, and no command, dependency-graph,
#        transaction, persistence, SQLite, geometry_occt, Qt, bgfx, ODA or
#        IfcOpenShell token appears (Architecture Gate BIM-AG-P1-T003 sections
#        2, 9 and 11) - see this file's own P1-T003 ADDITION NOTE below.
#   R21 - (P1-T004) PERSISTENCE_DOCUMENT_STORE_BOUNDARY: bim::persistence stays
#        below the document layer. No document, commands, query, dependency-graph,
#        geometry_occt, Qt, bgfx, ODA or IfcOpenShell token in real code anywhere
#        under <root>/persistence/** or in the non-comment lines of
#        <root>/persistence/CMakeLists.txt, and no runtime graph identity or
#        derived-geometry cache name (NodeId, GraphResult, RecomputePlan,
#        GraphSnapshot, DependencyGraph, wall_geometry) in real code anywhere
#        under <root>/persistence/** (Architecture Gate BIM-AG-P1-T004 sections
#        2, 3 and 13) - see this file's own P1-T004 ADDITION NOTE below.
#   R22 - (P1-T004) DOCUMENT_LIFECYCLE_BOUNDARY: the document lifecycle
#        (Save / Open) is a private implementation detail of bim::document.
#        <root>/document/CMakeLists.txt may link bim::persistence and
#        bim::transactions only PRIVATE (never PUBLIC, INTERFACE or without a
#        scope keyword); the public headers <root>/document/include/** name no
#        storage-engine, document-store, snapshot or pending-journal token; and
#        the DocumentResultCode enumeration carries no persistence enumerator
#        (Architecture Gate BIM-AG-P1-T004 sections 10 and 13) - see this file's
#        own P1-T004 ADDITION NOTE below.
#   R23 - (P1-T005) PRESENTATION_BRIDGE_BOUNDARY: bim::presentation is a pure
#        bridge between bim::geometry_api and bim::viewport. In real code under
#        <root>/presentation/** every #include is a standard-library header or
#        a bim/geometry_api/, bim/viewport/ or bim/presentation/ header, and no
#        document, model, commands, query, dependency-graph, transactions,
#        persistence, geometry_occt / OpenCASCADE, Qt, bgfx, Direct3D / Windows
#        native, SQLite, IfcOpenShell or ODA Drawings vocabulary appears; the
#        non-comment target_link_libraries() arguments of
#        <root>/presentation/CMakeLists.txt are limited to bim::geometry_api and
#        bim::viewport (Architecture Gate BIM-AG-P1-T005) - see this file's own
#        P1-T005 ADDITION NOTE below.
#   R24 - (P1-T005) VIEWPORT_UPSTREAM_ISOLATION: the viewport module, including
#        <root>/viewport/bgfx/**, never depends upward. No presentation,
#        geometry_api, geometry_occt, document or model include path, namespace
#        or target name appears in real code or in the non-comment lines of any
#        CMake file under <root>/viewport/** (Architecture Gate BIM-AG-P1-T005)
#        - see this file's own P1-T005 ADDITION NOTE below.
#   R25 - (P1-T006) DESKTOP_VS1_COMMAND_BOUNDARY: the desktop mutates the
#        Document only through bim::commands. In real code under
#        <root>/desktop/** none of Document::AddLevel, AddStraightWall,
#        UpdateLevelElevation, UpdateStraightWall, AddDoor, AddWindow,
#        UpdateDoor, UpdateWindow or DeleteElement is reached by a member call,
#        a Document:: qualification or (for the eight names unique to Document)
#        any stand-alone use (Architecture Gate BIM-AG-P1-T006; hosted names
#        added by P1-VS2-T003) - see this file's own P1-T006 and P1-VS2-T003
#        ADDITION NOTEs below.
#   R26 - (P1-T006) DESKTOP_VS1_DEPENDENCY_BOUNDARY: the Qt-free workflow
#        target bim_desktop_vs1_workflow links exactly bim::commands, bim::query,
#        bim::document and bim::presentation, and its own files carry only the
#        approved bim/ includes and no persistence, transaction, kernel, viewport
#        adapter, Qt, bgfx, Direct3D, SQLite, ODA or IfcOpenShell vocabulary
#        (Architecture Gate BIM-AG-P1-T006) - see this file's own P1-T006
#        ADDITION NOTE below.
#   R27 - (P1-T006) PRODUCTION_WALL_FACE_RESOLUTION_BOUNDARY: the production
#        wall-face resolver files under <root>/model/** include only
#        standard-library, bim/geometry_api/ and bim/model/ headers and reuse
#        neither the P0-T008 spike identity (FeatureOwnerId, FaceRole,
#        PersistentFaceReference, FeatureFrame) nor a kernel node id, nor any
#        document / commands / query / persistence / viewport / kernel / Qt /
#        bgfx vocabulary (Architecture Gate BIM-AG-P1-T006) - see this file's own
#        P1-T006 ADDITION NOTE below.
#   R28 - (P1-VS2-T001) HOSTED_MODEL_DOMAIN_BOUNDARY: the hosted-element
#        model-domain surface under <root>/model/** (door, window and
#        opening_face_reference files, any *hosted_element* file, and the shared
#        validation header and source) includes only standard-library and
#        bim/model/ headers, and names no document, dependency_graph, commands,
#        query, transactions, persistence, geometry_occt, viewport, desktop, Qt,
#        bgfx, SQLite, ODA or IfcOpenShell vocabulary and no P0-T008 spike or
#        kernel node identity (Architecture Gate BIM-AG-P1-VS2-T001) - see this
#        file's own P1-VS2-T001 ADDITION NOTE below.
#
# ==============================================================================
# P0-T004 PHASE F ADDITION NOTE - R12/SQLITE_PERSISTENCE_ONLY,
# R13/PERSISTENCE_PUBLIC_NEUTRAL
#
# Added to mechanically enforce the persistence/SQLite boundaries already
# implemented and proven in Phases B-E (Architecture Gate AG-P0T004-001/002;
# Implementation Brief BIM-TASK-P0-T004-CLAUDE v1.0 Phase F). Both rules
# reuse existing helpers unchanged rather than inventing new scanning
# machinery: R12 mirrors R7/R9/R10's ownership-partition pattern
# (bim_scan_files_for_tokens_ignoring_comments() against the
# outside-persistence-owner file subset) and R13 mirrors R6/R8's
# public-header-neutrality pattern (the same comment-aware helper against
# only the persistence/include/** file list). Plain substring tokens are
# used throughout (like R2's/R3's existing "sqlite3" token), not the
# identifier-boundary-aware helpers RD1-05/RD1-05A added for "Handle(" and
# "bgfx::" - none of R12/R13's tokens share those tokens' known
# suffix-collision false-positive class (a real identifier merely ENDING in
# "sqlite3_"/"SQLITE_"/"sqlite3*" would be a false positive in principle,
# but no such identifier exists anywhere in this codebase at the time of
# this addition - see this phase's own report for the real-tree PASS
# evidence).
#
# This addition was authored without a live command-execution channel in
# this session (no execution channel - consistent with every UNVERIFIED
# disclosure elsewhere in this file and in this task's own Phase D/E
# reports) and could not be self-validated against real fixture input by
# actually running cmake -P. The Windows Execution Operator's first real
# `ctest -R "^arch_"` run against these two new rules is their first actual
# execution.
# ==============================================================================
# ROUND 7 REVISION NOTE - R6/R7 COMMENT-INSENSITIVE SCANNING FALSE-POSITIVE FIX
# (post-format authoritative Windows build/test attempt reached real
# configure/build/CTest for the first time; Architecture Authority read-only
# classification; not an ACR; scope limited to this file plus the two
# handover documents - no other path changed).
#
# Finding (R7-01): the authoritative CTest run showed arch_geometry_api_no_occt_leak
# and arch_geometry_occt_only_kernel_owner both FAIL against the real
# geometry/api public headers (geometry.hpp, probe.hpp), even though neither
# header actually declares, aliases, includes, forward-declares, or exposes
# any OCCT type. Inspection of every reported token occurrence found each one
# was inside a C/C++ comment - explanatory documentation such as
# "must never ... reference an OCCT type (TopoDS_*, gp_*, BRep*, Handle(...),
# ...)" - never in executable code. R6 and R7 both previously called
# bim_scan_files_for_tokens(), which is a deliberately whole-file,
# comment-INSENSITIVE substring scan (see that function's own comment below)
# - correct and intentional for R1-R5, but a false-positive generator for
# R6/R7, whose contract is about actual source/API/kernel ownership, not
# about what a comment happens to mention while explaining that contract.
#
# Correction: R6 and R7 now call a new, separate function,
# bim_scan_files_for_tokens_ignoring_comments() (below), which strips C/C++
# "//" line comments and "/* ... */" block comments (including multi-line
# block comments) from each file's content before scanning - respecting
# string ("...") and character ('...') literals (with backslash-escape
# awareness) so a "//" or "/*" inside a real literal is never mistaken for a
# comment start. Real, non-comment code before and/or after a comment on the
# same line is preserved and still scanned (e.g. `TopoDS_Shape x; // comment`
# still fails; `// TopoDS_Shape is forbidden here` and a multi-line
# `/* ... BRep ... */` block do not). R1-R5 are completely untouched - they
# still call the original bim_scan_files_for_tokens() unchanged, preserving
# their existing, deliberately comment-inclusive behavior exactly as before;
# nothing about this correction weakens or removes any protected OCCT token
# from the R6 or R7 token sets, and any actual code-level OCCT occurrence
# (outside the authorized kernel owner, or anywhere in geometry/api's public
# headers) still fails exactly as before. The pre-existing negative fixture
# (tests/fixtures/bad_architecture/, exercised by CTest arch_checker_detects_violation)
# is not modified by this correction and is not itself one of this round's
# three authorized paths; since R1-R5's scanning behavior is byte-identical
# to before, and R6/R7 still fail on any genuine code-level violation, this
# correction does not weaken that fixture's ability to trigger a detected
# violation unless its specific violation were itself comment-only text
# scoped to R6/R7 alone - a fixture built to demonstrate a real architecture
# violation would not be designed that way. This was not independently
# re-inspected this round (out of this correction's authorized scope), and
# that is disclosed rather than silently assumed.
# ==============================================================================
# P0-T003 ADDITION NOTE - R8/VIEWPORT_PUBLIC_NEUTRAL, R9/QT_DESKTOP_ONLY,
# R10/BGFX_VIEWPORT_OWNER, R11/NO_DIRECT_D3D
#
# Added for the P0-T003 Desktop + Viewport Spike (Implementation Brief
# BIM-TASK-P0-T003-CLAUDE v1.0 sections 4, 9, 11; Implementation
# Authorization section 6). R8 reuses bim_scan_files_for_tokens_ignoring_comments()
# (the round-7 comment-aware helper) deliberately, to avoid repeating the
# exact R7-01 false-positive defect that helper was written to fix - a
# design comment in a viewport header that merely names a forbidden token
# while explaining why it is forbidden (as this very file's comments do)
# must not self-trigger the rule. R9 and R10 both replicate R7's
# ownership-partition pattern (partition all first-party files by whether
# they live under the rule's owner directory, then scan only the
# outside-owner subset) rather than inventing a new mechanism - R9 for
# "Qt only inside desktop/**", R10 for "bgfx only inside viewport/bgfx/**".
# R11 has deliberately NO exception directory, unlike R9/R10: not even
# bim_viewport_bgfx itself may reference D3D11/DXGI tokens directly, since
# it is meant to reach D3D11 exclusively through bgfx's own abstraction.
#
# This addition was authored without a live CMake execution channel in
# this session (no execution channel - see docs/evidence/P0-T003/CLAUDE_HANDOVER.md)
# and could not be self-validated against real fixture input the way round
# 7's R7-01 correction was (that correction's self-validation is described
# above and remains accurate for R1-R7 only). The Operator's first real
# `ctest -R "^arch_"` run is this addition's first actual execution.
# ==============================================================================
# AA RUNBOOK D ATTEMPT 1 CORRECTION NOTE (RD1-05) - R7/R8/R10 LEXICAL
# FALSE-POSITIVE FIX
#
# The above addition's "first actual execution" happened: the authoritative
# first Runbook D attempt ran the real build and its real CTest suite, and
# R7, R8, and R10 rejected genuine, architecturally-allowed project code -
# not a fixture, and not a defect in the architecture itself:
#   - R7 (repo-wide OCCT-owner) and R8 (viewport public-neutral contract)
#     both matched their "Handle(" token as a plain substring, so real
#     identifiers merely ENDING with that text - `...windowHandle()` calls
#     in src/desktop/src/main.cpp, and RenderMeshHandle's own constructor
#     declarations inside src/viewport/bgfx/include/bim/viewport_bgfx/
#     renderer.hpp (R8's own scanned scope) - were mistaken for the
#     standalone OCCT `Handle(...)` construction these rules exist to
#     forbid.
#   - R10 (bgfx sole-owner) matched "bgfx::" as a plain substring, so the
#     legitimate first-party namespace `bim::viewport_bgfx::...` (used
#     throughout src/desktop/** to call the allowed adapter, e.g.
#     `bim::viewport_bgfx::Renderer`) was mistaken for a desktop-side raw
#     `bgfx::` call, which is exactly the ownership violation R10 exists to
#     catch - but this is not that violation.
#
# Correction: "Handle(" (R7, R8) and "bgfx::"/"BGFX_" (R10) are now scanned
# by a new bim_scan_files_for_boundary_tokens_ignoring_comments() (see
# above), which requires the match to sit at an identifier boundary (not
# immediately preceded by [a-z0-9_]) rather than matching anywhere as a
# substring. Every other token in R7/R8/R10's sets, and every token used by
# R1-R6/R9/R11, is completely untouched - still the original plain
# substring (or comment-aware substring) matcher, unchanged. The negative
# fixtures this correction must not weaken
# (tests/fixtures/p0_t003_bad_bgfx_owner's `bgfx::touch(0);`, and R7/R8's
# pre-existing OCCT fixture(s) outside this task's own footprint) were
# reasoned through rather than re-executed (still no execution channel in
# this session): each fixture's forbidden token is preceded by whitespace
# or a statement-boundary character, never by an identifier character, so
# the boundary condition this correction adds does not change whether they
# are caught - disclosed as reasoned-not-executed, consistent with every
# other UNVERIFIED disclosure in this file and in
# docs/evidence/P0-T003/CLAUDE_HANDOVER.md.
# ==============================================================================
# AA RD1.1 CORRECTION NOTE (RD1-05A) - R10 "BGFX_" MADE CASE-SENSITIVE
#
# Architecture Authority actually EXECUTED the RD1-05-corrected checker (the
# first time this had happened for this specific rule) against an isolated
# copy of the current candidate: GEOMETRY_OCCT_ONLY_KERNEL_OWNER and
# VIEWPORT_PUBLIC_NEUTRAL both PASS, but BGFX_VIEWPORT_OWNER FAILED with
# exactly one false positive - src/desktop/src/evidence_mode.cpp's real,
# legitimate evidence-JSON field key "bgfx_version_frozen_baseline"
# (lowercase, a string literal naming what it records - the frozen bgfx
# port version - not a macro use).
#
# Root cause: RD1-05's bim_scan_files_for_boundary_tokens_ignoring_comments()
# lowercases both file content and token before matching, which was correct
# for "Handle(" and "bgfx::" (neither is meant to be case-sensitive) but
# wrong for "BGFX_" - real bgfx macros (BGFX_STATE_DEFAULT and friends) are
# always upper-case; lowercasing the token turned "BGFX_" into "bgfx_",
# which then matched the leading six letters of the unrelated lowercase
# identifier/string above.
#
# Correction: added bim_scan_files_for_case_sensitive_boundary_tokens_ignoring_comments()
# (below, immediately after the case-insensitive variant), identical in
# every other respect (comment-stripped first, same identifier-boundary
# rule, same leading sentinel, same optional-whitespace-before-"("
# allowance) but WITHOUT the string(TOLOWER ...) calls. R10 now routes
# "BGFX_" through this exact-case path while "bgfx::" stays on the
# original case-insensitive boundary path, unchanged - "Handle(" (R7/R8)
# is untouched by this correction entirely, still case-insensitive as
# intended. src/desktop/src/evidence_mode.cpp was not modified and no
# fixture was modified or suppressed to hide this false positive - the
# checker's own matching logic was the defect.
# ==============================================================================
#
# ==============================================================================
# P0-T005 ADDITION NOTE - R14/IFC_OPEN_SHELL_ONLY_IFC_OWNER,
# R15/IFC_PUBLIC_NEUTRAL
#
# Added to mechanically enforce the IfcOpenShell sole-ownership and
# public-neutrality boundaries established by ACR-P0-T005-001 and
# Implementation Brief BIM-TASK-P0-T005-CLAUDE v1.0 sections 7-8, 13. R14
# reuses the existing RD1-05/RD1-05A boundary-aware helpers (added for R7's
# "Handle(" and R10's "bgfx::"/"BGFX_") per the Brief's own explicit
# instruction, rather than R12's plain-substring helper - this is a
# deliberate, disclosed divergence from R12/R13's own precedent, made
# because the Brief singles out R14 specifically to avoid repeating
# R12/R13's known latent substring-false-positive class, while also
# explicitly forbidding touching R12/R13 themselves in this same change.
# R15 instead follows R6/R8/R13's plain-substring public-header-neutrality
# precedent unchanged, since the Brief does not extend the boundary-aware
# instruction to R15 and R15's scanned scope (a small, first-party-only
# public header set) carries the same low false-positive risk R6/R8/R13
# already accepted.
#
# This addition was authored without a live command-execution channel
# against the real IfcOpenShell dependency in this session (no device_bash
# on the Windows worktree; building IfcOpenShell+Boost from source in this
# cloud sandbox is infeasible within this session - consistent with every
# other UNVERIFIED disclosure in this file and in this task's own
# implementation report). It WAS, however, self-validated locally in this
# session's own cloud sandbox (which has a bare `cmake` binary, no
# IfcOpenShell/Boost/vcpkg needed - this checker is dependency-free by
# design) by running `cmake -P` against a local mirror of the real src/
# tree plus both new P0-T005 negative fixtures - see this task's own
# implementation report for that run's actual output, mirroring how P0-T004
# Phase F's R12/R13 self-validation was performed before this task's first
# real Windows execution.
# ==============================================================================
# P0-T006 ADDITION NOTE - R16/ODA_DRAWINGS_ONLY_DWG_OWNER,
# R17/DWG_PUBLIC_NEUTRAL
#
# Added to mechanically enforce the ODA Drawings sole-ownership and
# public-neutrality boundaries established by Execution Packet
# BIM-AA-P0-T006 v1.0 sections 3, 6, 9-11 and its AA clarification response
# (fixture-footprint correction; TEIGHA_TRIAL private-define authorization).
# R16 mirrors R7/R9/R10/R12's ownership-partition pattern AND their plain
# comment-aware substring matcher (bim_scan_files_for_tokens_ignoring_comments()),
# a deliberate divergence from R14's own precedent: R14 was told explicitly
# to use the boundary-aware helper because IfcOpenShell::/IfcParse:: are
# "::"-namespace-qualified tokens vulnerable to the specific suffix-collision
# class RD1-05 fixed (a real identifier merely ENDING in the raw substring).
# ODA's own tokens (OdDb*, OdGe*, OdGi*, OdRx*, TD_*, ...) are prefix-style
# C++ identifiers with no namespace-qualified form - the same token shape
# R12/R13's own SQLite tokens ("sqlite3_", "SQLITE_", ...) already have -
# so R16/R17 follow R12/R13's plain-substring precedent instead, not R14's.
# R17 reuses R16's exact same token set against only
# <root>/interop/dwg/include/**, mirroring R15's own reuse of R14's token
# set for the identical reason: a small, entirely first-party-authored
# public header set carries the same low false-positive risk R6/R8/R13/R15
# already accepted.
#
# This addition was authored without a live command-execution channel
# against the real ODA Drawings SDK in this session (no device_bash on the
# Windows worktree at authoring time; this checker is dependency-free by
# design - a bare `cmake` binary is sufficient - so, exactly as for R14/R15,
# it WAS self-validated locally in this session's own cloud sandbox by
# running `cmake -P` against a local mirror of the real src/ tree plus both
# new P0-T006 negative fixtures before delivery; see this task's own
# implementation report for that run's actual output). The Windows
# Execution Operator's own real `ctest -R "^arch_"` run against R16/R17 is
# this addition's first execution against the real, locked ODA Drawings SDK
# tree itself.
# ==============================================================================
# P1-T002 ADDITION NOTE - R18/DOCUMENT_PUBLIC_RUNTIME_NEUTRAL
#
# Added for P1-T002 Document Runtime & Dependency Recompute (Architecture Gate
# BIM-AG-P1-T002 section 16; Implementation Brief P1-T002-IB sections 19-21;
# Implementation Authorization BIM-AUTH-P1-T002 section 8). bim::document
# privately owns the runtime ElementId <-> dependency-graph node association;
# R18 mechanically keeps that runtime identity, the graph types and the
# persistence/transaction layers out of document's PUBLIC headers
# (<root>/document/include/**), exactly as R13/R15/R17 do for their modules.
# R1-R17 are untouched: their semantics and token sets are unchanged.
#
# Matching. All twelve frozen tokens use the existing plain comment-aware
# substring semantics, like R13/R15/R17, via a new helper
# (bim_scan_files_for_tokens_ignoring_comments_except_exact_identifiers, below)
# that differs from bim_scan_files_for_tokens_ignoring_comments() in exactly
# one way: before the substring scan it blanks out every occurrence of an
# explicitly listed, EXACT, case-sensitive, whole identifier. R18 lists exactly
# one such identifier, "NodeIdExhausted": the frozen document result contract
# (Architecture Gate section 7) names its exhaustion code that way, and it
# merely CONTAINS the forbidden token "NodeId", so without the exemption R18
# would reject bim::document's own approved public header. The exemption is
# deliberately NOT a general "whole identifier" rule for NodeId: NodeId in any
# other form is still a violation, including inside a larger identifier
# (NodeIdMap, MyNodeIdHolder, dependency_graph::NodeId, std::map<NodeId, ...>,
# NodeId{1}, ...), and so is any compound that merely begins or ends with the
# exempt name (NodeIdExhaustedMap, MyNodeIdExhausted) or differs from it in case
# (nodeidexhausted). Only a stand-alone, exactly spelled NodeIdExhausted is
# allowed.
#
# Scope. Only <root>/document/include/** headers are scanned (never
# document/src/**: the private implementation legitimately uses the graph).
# ==============================================================================
# P1-T003 ADDITION NOTE - R19/COMMANDS_PUBLIC_BOUNDARY,
# R20/QUERY_READ_ONLY_BOUNDARY
#
# Added for P1-T003 Commands & Query Vertical Slice (Architecture Gate
# BIM-AG-P1-T003 sections 2, 4, 9 and 11; Implementation Brief P1-T003-IB
# sections 8 and 9). R1-R18 are untouched: their semantics and token sets are
# unchanged. Each new rule has one real-tree positive test and one controlled
# negative fixture test (tests/architecture/CMakeLists.txt).
#
# R19 keeps the command module on its frozen dependency direction
# (commands -> document only). Two scopes: (1) every first-party source/header
# file under <root>/commands/** and the non-comment lines of
# <root>/commands/CMakeLists.txt are scanned for the coupling tokens listed in
# the R19 block below - dependency-graph, transaction, persistence, SQLite,
# geometry_occt, Qt, bgfx, ODA Drawings and IfcOpenShell, reusing the R9/R16
# token vocabulary; (2) the PUBLIC headers <root>/commands/include/** are
# additionally scanned for the runtime graph identity and types (NodeId and the
# graph result/plan/snapshot types), with NO exemption: unlike bim::document, the
# command contract has no legitimate use for even the document-owned
# NodeIdExhausted spelling - it publishes RuntimeCapacityExhausted instead.
# commands.cpp may legitimately name the document's NodeIdExhausted code while
# translating it, which is why the runtime-identity tokens are scoped to the public
# headers only. All token matching is the existing plain, case-insensitive,
# comment-aware substring semantics (comments are ignored, real code is not).
#
# R20 keeps the query module read-only. It scans every first-party
# source/header file under <root>/query/** and the non-comment lines of
# <root>/query/CMakeLists.txt for the same coupling tokens plus the command
# module, and adds two query-specific checks that are NOT plain substring tests:
#   * Mutable Document. The identifier Document may appear in query code ONLY as
#     the referent of a const lvalue reference - `const Document&`,
#     `const bim::document::Document&` or the east-const `Document const&` (an
#     optional leading `::`, `bim::document::` or `document::` qualifier is
#     accepted). Every such occurrence is blanked out first; any occurrence of the
#     stand-alone identifier Document that remains - `Document&`,
#     `bim::document::Document &`, `Document*`, a by-value Document, a template
#     argument, `using Alias = ...Document`, `Document::Member` - is a violation.
#     This is deliberately NOT "forbid every Document& substring": the required
#     `const bim::document::Document&` is permitted and a non-const reference is
#     rejected. A longer identifier that merely contains the word (DocumentResult)
#     is a different identifier and is not matched. As a consequence query code
#     must spell the const reference out; a using-declaration for Document is
#     itself a violation.
#   * Mutation calls. The Document mutation operations (AddLevel,
#     AddStraightWall, UpdateLevelElevation, UpdateStraightWall, AddDoor,
#     AddWindow, UpdateDoor, UpdateWindow, DeleteElement), the nine command names
#     (CreateLevel, ChangeLevelElevation, CreateStraightWall,
#     ChangeStraightWallGeometry, CreateDoor, ChangeDoor, CreateWindow,
#     ChangeWindow, DeleteElement) and const_cast are rejected as exact
#     stand-alone identifiers (case-sensitive, identifier-boundary matched), so
#     ListLevels, FindLevel, FindDoor, FindWindow, ListDoors or ListWindows can
#     never false-match them. (The four hosted Document and four hosted command
#     names were added by P1-VS2-T003.)
#
# Scope. Both rules are text scans over <root>/commands/** and <root>/query/**
# only; the P1-T002 fixture and every other module are out of scope. CMake
# comment lines (from `#` to end of line) are ignored when scanning
# CMakeLists.txt; bracket comments are not used in this repository and are not
# handled.
# ==============================================================================
# P1-T004 ADDITION NOTE - R21/PERSISTENCE_DOCUMENT_STORE_BOUNDARY,
# R22/DOCUMENT_LIFECYCLE_BOUNDARY
#
# Added for P1-T004 Persistence Schema v2 (Architecture Gate BIM-AG-P1-T004
# sections 2, 3, 10 and 13; Implementation Brief BIM-IB-P1-T004 section 12).
# R1-R20 are untouched: their semantics and token sets are unchanged. Each new
# rule has one real-tree positive test and one controlled negative fixture test
# (tests/architecture/CMakeLists.txt).
#
# R21 keeps the document store below the document layer. The store is a
# storage-neutral API over bim::model values: the document layer calls it, never
# the reverse, and it may not even name the runtime state it deliberately does
# not persist. Scope: every first-party source/header file under
# <root>/persistence/** is scanned (plain, case-insensitive, comment-aware
# substring semantics, the same as R19) for the document, commands, query,
# dependency-graph, geometry_occt, Qt, bgfx, ODA Drawings and IfcOpenShell
# vocabulary, and for the runtime graph identity / derived-geometry cache names
# that must never be persisted. SQLite tokens are NOT scanned here: R12 and R13
# already own SQLite (the private persistence code legitimately uses it). The
# non-comment lines of <root>/persistence/CMakeLists.txt are scanned for the
# bim_document, bim_commands, bim_query, dependency_graph and geometry_occt
# targets and for Qt, bgfx, OpenCASCADE and IfcOpenShell packages (the bare word
# "document" is deliberately not a token: it is part of the document_store.cpp
# source name).
#
# R22 keeps the lifecycle private to bim::document. Three scopes: (1) the
# non-comment target_link_libraries() calls of <root>/document/CMakeLists.txt are
# parsed with a small link-scope parser; every occurrence of bim::persistence,
# bim_persistence, bim::transactions or bim_transactions must follow the PRIVATE
# keyword - under PUBLIC, INTERFACE or no keyword at all it is a violation, so
# a linking consumer of bim::document can never inherit either target; (2) the
# public headers <root>/document/include/** are scanned for SQLite and
# document-store vocabulary (the store API names, the snapshot type and the
# pending-journal member), on top of the R18 token set that already keeps the
# persistence / transaction includes, namespaces and journal types out; (3) the
# body of the DocumentResultCode enumeration in the public headers must carry no
# persistence enumerator, because Save / Open report through the separate
# DocumentLifecycleResult contract. The enumeration body is located after
# stripping comments; the lifecycle enumeration (DocumentLifecycleResultCode) is
# a different identifier and is not inspected by the third scope.
#
# Scope. Both rules are text scans over <root>/persistence/** and
# <root>/document/** only; every other module is out of scope.
# ==============================================================================
# P1-T005 ADDITION NOTE - R23/PRESENTATION_BRIDGE_BOUNDARY,
# R24/VIEWPORT_UPSTREAM_ISOLATION
#
# Added for P1-T005 Geometry Tessellation & Viewport Bridge (Architecture Gate
# BIM-AG-P1-T005). R1-R22 are untouched: their semantics, token sets and scopes
# are unchanged (R8-R11 in particular are not weakened). Each new rule has one
# real-tree positive test and one controlled negative fixture test
# (tests/architecture/CMakeLists.txt).
#
# R23 keeps bim::presentation a pure bridge. Three scopes over
# <root>/presentation/**: (1) include allow-list - after comments are stripped,
# every #include in a header or source file must name a standard-library header
# (no directory part and no file extension, e.g. <cmath>) or a header under
# bim/geometry_api/, bim/viewport/ or bim/presentation/; anything else is a
# violation, which also rejects platform headers such as <windows.h>; (2)
# forbidden vocabulary - the same plain, case-insensitive, comment-aware
# substring scan used by R19/R21 for the document, model, commands, query,
# dependency-graph, transactions, persistence, geometry_occt / OpenCASCADE, Qt,
# bgfx, Direct3D / Windows native, SQLite, IfcOpenShell and ODA Drawings
# vocabulary; (3) the target_link_libraries() calls in the non-comment text of
# <root>/presentation/CMakeLists.txt are parsed with the same small link parser
# as R22, but as an allow-list: every argument after the target name that is
# not a PUBLIC / PRIVATE / INTERFACE keyword must equal (case-insensitive)
# bim::geometry_api, bim_geometry_api, bim::viewport or bim_viewport. The CMake
# file is additionally scanned for the vendor package names (Qt, bgfx,
# OpenCASCADE, IfcOpenShell, SQLite). Test targets are not scanned: the
# integration test legitimately links bim::document and bim::viewport_bgfx.
#
# R24 keeps the viewport module upstream-free. Every first-party source/header
# under <root>/viewport/** (recursive, so <root>/viewport/bgfx/** is included) is
# scanned for the presentation, geometry_api, geometry_occt, document and model
# include paths, namespaces and target names, and every CMakeLists.txt / *.cmake
# under <root>/viewport/** is scanned for the same names in its non-comment
# text. Plain, case-insensitive, comment-aware substring semantics.
#
# Scope. R23 reads only <root>/presentation/**; R24 reads only
# <root>/viewport/**; every other module is out of scope.
# P1-T006 ADDITION NOTE - R25/DESKTOP_VS1_COMMAND_BOUNDARY,
# R26/DESKTOP_VS1_DEPENDENCY_BOUNDARY,
# R27/PRODUCTION_WALL_FACE_RESOLUTION_BOUNDARY
#
# Added for P1-T006 Desktop VS1 End-to-End Acceptance (Architecture Gate
# BIM-AG-P1-T006). R1-R24 are untouched: their semantics, token sets and scopes
# are unchanged, and the ALL mode simply also runs the three new rules. Each new
# rule has one real-tree positive test and one controlled negative fixture test
# (tests/architecture/CMakeLists.txt).
#
# R25 keeps every Document mutation behind bim::commands. After comments are
# stripped, every header and source under <root>/desktop/** is scanned for the
# Document mutation entry points (five from P1-T006; P1-VS2-T003 adds AddDoor,
# AddWindow, UpdateDoor and UpdateWindow): as a member access (`.` or `->`), as a
# `Document::` qualification, and - for AddLevel, AddStraightWall,
# UpdateLevelElevation, UpdateStraightWall, AddDoor, AddWindow, UpdateDoor and
# UpdateWindow, which exist only on Document - as a stand-alone identifier. bim::commands::DeleteElement is the approved delete
# command, so the bare name DeleteElement is not rejected, only its member and
# Document:: forms are.
#
# R26 keeps the Qt-free workflow target closed. (1) The target_link_libraries()
# calls for bim_desktop_vs1_workflow in <root>/desktop/CMakeLists.txt must name
# exactly bim::commands, bim::query, bim::document and bim::presentation (calls
# for the Qt executable are not inspected, and a missing required dependency is
# a violation too); (2) the workflow's own header and source (every file named
# *vs1_workflow.* under <root>/desktop/**) pass an include allow-list of
# standard-library headers and bim/commands, query, document, presentation,
# model, geometry_api, viewport and desktop headers - model, geometry_api and
# viewport headers are the value types that the four approved targets expose
# publicly, not link dependencies; (3) the same files are scanned with the plain,
# case-insensitive, comment-aware substring scan for transactions, persistence,
# dependency-graph, geometry_occt, viewport_bgfx, OpenCASCADE, Qt, bgfx,
# Direct3D / Windows, SQLite, ODA Drawings and IfcOpenShell vocabulary.
#
# R27 keeps the production resolver separate from the P0-T008 spike. The files
# named *wall_face_reference_resolver.* under <root>/model/** pass an include
# allow-list of standard-library, bim/geometry_api/ and bim/model/ headers, a
# plain comment-aware substring scan (P0-T008 spike headers and entry points,
# kernel node ids, and the document, commands, query, transactions, persistence,
# viewport, kernel, Qt, bgfx, Direct3D / Windows and SQLite vocabulary) and a
# case-sensitive exact-identifier scan for FeatureOwnerId, FaceRole,
# PersistentFaceReference and FeatureFrame. The spike files themselves
# (persistent_face_reference.hpp, face_reference_resolver.*) are not scanned.
#
# Scope. R25 and R26 read only <root>/desktop/**; R27 reads only
# <root>/model/**; every other module is out of scope.
# ==============================================================================
# P1-VS2-T001 ADDITION NOTE - R28/HOSTED_MODEL_DOMAIN_BOUNDARY
#
# Added for P1-VS2-T001 Hosted Elements Domain Model (Architecture Gate
# BIM-AG-P1-VS2-T001). R1-R27 are untouched: their semantics, token sets and
# scopes are unchanged (R1 still reads every model public header, comments
# included, and R7 is unchanged), and the ALL mode simply also runs R28. R28 has
# one real-tree positive test and one controlled negative fixture test
# (tests/architecture/CMakeLists.txt).
#
# R28 keeps the hosted-element value types and their structural validation pure
# model vocabulary. The files scanned, all under <root>/model/**, are
# *door.*, *window.*, *opening_face_reference.*, *hosted_element.* and the shared
# *validation.* header and source. Comments are stripped first
# (bim_strip_cpp_comments); then (1) every #include must be a standard-library
# header or start with bim/model/; (2) a plain, case-insensitive substring scan
# rejects the P0-T008 spike headers, the document, dependency_graph, commands,
# query, transactions, persistence, geometry_occt, OpenCASCADE, viewport,
# desktop, Qt, bgfx, Direct3D / Windows, SQLite, ODA and IfcOpenShell
# vocabulary; (3) a case-sensitive exact-identifier scan rejects FeatureOwnerId,
# FaceRole, PersistentFaceReference, FeatureFrame, NodeId and Document (whole
# identifiers only, so OpeningFaceRole and WallFaceRole are not FaceRole).
#
# Scope. R28 reads only <root>/model/**; every other module is out of scope.
# ==============================================================================
# P1-VS2-T002 A8-R1 ADDITION NOTE - R22/DOCUMENT_LIFECYCLE_BOUNDARY exact exemption
#
# Added for the A8-R1 Compatibility Reconciliation of P1-VS2-T002 (finding
# A8-01). The third R22 scope (DocumentResultCode carries no persistence
# enumerator) is a case-insensitive substring scan for Persistence, Sqlite,
# Journal, Save, Open, Load and Storage. The two hosted-opening result codes
# HostedOpeningOutOfBounds and HostedOpeningConflict contain "Open" only through
# the domain word "Opening"; they are not lifecycle enumerators. R22 therefore
# gained one narrow, exact, case-sensitive WHOLE-IDENTIFIER exemption for exactly
# those two identifiers. The forbidden token set is unchanged ("Open" is still
# forbidden), the exemption does not match the substring "Opening" or any other
# identifier containing "Open", and every other enumerator (for example
# OpenFailure, PersistenceError, SaveFailure, LoadFailure, JournalError,
# StorageFailure, or a suffix/case variant of the two exempt names) is still a
# violation. R1-R21 and R23-R28 are untouched.
# ==============================================================================
# ==============================================================================
# P1-VS2-T003 ADDITION NOTE - R20/QUERY_READ_ONLY_BOUNDARY and
# R25/DESKTOP_VS1_COMMAND_BOUNDARY hosted mutation identifiers
#
# Added for P1-VS2-T003 Hosted Commands & Query (Architecture Gate
# BIM-AG-P1-VS2-T003). No rule is added, weakened or exempted; the two existing
# exact-identifier mutation guards simply learn the hosted mutation names.
#
# R20 rejects, as exact stand-alone identifiers in real code under <root>/query/**,
# the Document mutations AddDoor, AddWindow, UpdateDoor and UpdateWindow and the
# commands CreateDoor, ChangeDoor, CreateWindow and ChangeWindow, next to the
# nine names it already rejected. The read-only FindDoor, FindWindow, ListDoors
# and ListWindows are different identifiers and stay legal.
#
# R25 rejects AddDoor, AddWindow, UpdateDoor and UpdateWindow under
# <root>/desktop/** in all three shapes it already used for AddLevel and its
# siblings (member access, Document:: qualification, and - because the four
# names exist only on Document - stand-alone use). DeleteElement keeps its
# existing treatment, so bim::commands::DeleteElement remains the approved
# delete command. R1-R19, R21-R24 and R26-R28 are untouched.
# ==============================================================================
# ==============================================================================
# On the first pass through the selected rule(s), every violation found is
# collected; if any exist, this script calls message(FATAL_ERROR ...), which
# makes `cmake -P` exit non-zero. On a clean pass it prints
# "ARCHITECTURE CHECK PASSED" and exits 0.
# ==============================================================================

if(NOT DEFINED BIM_ARCH_CHECK_ROOT)
    message(FATAL_ERROR "architecture_checker.cmake: BIM_ARCH_CHECK_ROOT was not set. Usage: cmake -DBIM_ARCH_CHECK_ROOT=<path> -P tools/architecture_checker.cmake")
endif()

get_filename_component(BIM_ARCH_CHECK_ROOT "${BIM_ARCH_CHECK_ROOT}" ABSOLUTE)

if(NOT EXISTS "${BIM_ARCH_CHECK_ROOT}")
    message(FATAL_ERROR "architecture_checker.cmake: root '${BIM_ARCH_CHECK_ROOT}' does not exist.")
endif()

if(NOT DEFINED BIM_ARCH_CHECK_RULE OR BIM_ARCH_CHECK_RULE STREQUAL "")
    set(BIM_ARCH_CHECK_RULE "ALL")
endif()

set(_bim_valid_rules
    "ALL"
    "GEOMETRY_API_NO_OCCT_LEAK"
    "GEOMETRY_OCCT_ONLY_KERNEL_OWNER"
    "VIEWPORT_PUBLIC_NEUTRAL"
    "QT_DESKTOP_ONLY"
    "BGFX_VIEWPORT_OWNER"
    "NO_DIRECT_D3D"
    "SQLITE_PERSISTENCE_ONLY"
    "PERSISTENCE_PUBLIC_NEUTRAL"
    "IFC_OPEN_SHELL_ONLY_IFC_OWNER"
    "IFC_PUBLIC_NEUTRAL"
    "ODA_DRAWINGS_ONLY_DWG_OWNER"
    "DWG_PUBLIC_NEUTRAL"
    "DOCUMENT_PUBLIC_RUNTIME_NEUTRAL"
    "COMMANDS_PUBLIC_BOUNDARY"
    "QUERY_READ_ONLY_BOUNDARY"
    "PERSISTENCE_DOCUMENT_STORE_BOUNDARY"
    "DOCUMENT_LIFECYCLE_BOUNDARY"
    "PRESENTATION_BRIDGE_BOUNDARY"
    "VIEWPORT_UPSTREAM_ISOLATION"
    "DESKTOP_VS1_COMMAND_BOUNDARY"
    "DESKTOP_VS1_DEPENDENCY_BOUNDARY"
    "PRODUCTION_WALL_FACE_RESOLUTION_BOUNDARY"
    "HOSTED_MODEL_DOMAIN_BOUNDARY"
)
list(FIND _bim_valid_rules "${BIM_ARCH_CHECK_RULE}" _bim_rule_idx)
if(_bim_rule_idx EQUAL -1)
    message(FATAL_ERROR "architecture_checker.cmake: unknown BIM_ARCH_CHECK_RULE '${BIM_ARCH_CHECK_RULE}'. Valid values: ${_bim_valid_rules}")
endif()

set(BIM_VIOLATIONS "")

# ------------------------------------------------------------------------------
# Helper: scan a list of files for a list of forbidden (case-insensitive)
# substrings; append a human-readable entry to BIM_VIOLATIONS for every hit.
# Whole-file substring search (including comments) is intentional: a
# forbidden third-party type mentioned even in a comment inside a real
# public header is still a signal worth a human look, and this checker is a
# blunt, auditable, dependency-free mechanism, not a full parser.
# Used by R1-R5 only (unchanged since before round 7) - see
# bim_scan_files_for_tokens_ignoring_comments() below, used by R6/R7 only,
# for the comment-aware variant added in round 7's R7-01 correction.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_tokens files tokens rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        string(TOLOWER "${_content}" _content_lower)
        foreach(tok IN LISTS tokens)
            string(TOLOWER "${tok}" _tok_lower)
            string(FIND "${_content_lower}" "${_tok_lower}" _idx)
            if(NOT _idx EQUAL -1)
                list(APPEND BIM_VIOLATIONS "[${rule_id}] token '${tok}' found in ${f}")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (added round 7, R7-01 correction): strip C/C++ "//" line comments and
# "/* ... */" block comments (including multi-line block comments) from a
# single string of file content, respecting string ("...") and character
# ('...') literals - each scanned with backslash-escape awareness - so a
# "//" or "/*" occurring inside a real literal is never mistaken for the
# start of a comment. Real code before and/or after a comment on the same
# line is preserved unchanged; only the comment text itself is removed.
# Implemented as a position-search loop (string(FIND ...) for each candidate
# marker, advancing past whichever is nearest) rather than a single regex, so
# it does not depend on how far a given CMake regex engine lets "." match
# across a literal newline - block-comment ends are located by literal
# substring search, so multi-line block comments are handled correctly
# regardless of that regex behavior.
# ------------------------------------------------------------------------------
function(bim_strip_cpp_comments content_in out_var)
    set(_remaining "${content_in}")
    set(_out "")
    # A sentinel variable (rather than a bare `while(TRUE)`) is used
    # deliberately: with CMP0012 unset (this script's default, since it sets
    # no cmake_minimum_required/policy of its own), if()/while() fall back to
    # the pre-CMP0012-NEW behavior of dereferencing a bareword condition as a
    # variable name rather than recognizing it as the boolean constant TRUE -
    # `while(TRUE)` then looks up an unset variable named TRUE (empty/false)
    # and the loop body never runs at all, silently. This was caught by
    # actually executing this function against real test input in this
    # sandbox (CMake 3.28.3) during round 7's self-validation, not by static
    # review alone - see section 12 of the handover.
    set(_bim_loop_active TRUE)
    while(_bim_loop_active)
        string(LENGTH "${_remaining}" _rem_len)
        if(_rem_len EQUAL 0)
            set(_bim_loop_active FALSE)
            break()
        endif()

        string(FIND "${_remaining}" "\"" _pos_dq)
        string(FIND "${_remaining}" "'" _pos_sq)
        string(FIND "${_remaining}" "//" _pos_line)
        string(FIND "${_remaining}" "/*" _pos_block)

        set(_min_pos -1)
        set(_kind "")
        foreach(_cand_kind dq sq line block)
            if(_cand_kind STREQUAL "dq")
                set(_cand_pos ${_pos_dq})
            elseif(_cand_kind STREQUAL "sq")
                set(_cand_pos ${_pos_sq})
            elseif(_cand_kind STREQUAL "line")
                set(_cand_pos ${_pos_line})
            else()
                set(_cand_pos ${_pos_block})
            endif()
            if(NOT _cand_pos EQUAL -1)
                if(_min_pos EQUAL -1 OR _cand_pos LESS _min_pos)
                    set(_min_pos ${_cand_pos})
                    set(_kind "${_cand_kind}")
                endif()
            endif()
        endforeach()

        if(_min_pos EQUAL -1)
            # No more quotes/comment-openers in the remainder - it is all
            # real code (or real code with no further literals/comments).
            string(APPEND _out "${_remaining}")
            break()
        endif()

        # Everything strictly before the marker is real code - keep it.
        string(SUBSTRING "${_remaining}" 0 ${_min_pos} _prefix)
        string(APPEND _out "${_prefix}")
        string(SUBSTRING "${_remaining}" ${_min_pos} -1 _tail)

        if(_kind STREQUAL "dq")
            string(REGEX MATCH "^\"(\\\\.|[^\"\\\\])*\"" _match "${_tail}")
            if(_match STREQUAL "")
                # Unterminated string literal - not a comment; keep verbatim.
                string(APPEND _out "${_tail}")
                break()
            endif()
            string(APPEND _out "${_match}")
            string(LENGTH "${_match}" _match_len)
            string(SUBSTRING "${_tail}" ${_match_len} -1 _remaining)
        elseif(_kind STREQUAL "sq")
            string(REGEX MATCH "^'(\\\\.|[^'\\\\])*'" _match "${_tail}")
            if(_match STREQUAL "")
                string(APPEND _out "${_tail}")
                break()
            endif()
            string(APPEND _out "${_match}")
            string(LENGTH "${_match}" _match_len)
            string(SUBSTRING "${_tail}" ${_match_len} -1 _remaining)
        elseif(_kind STREQUAL "line")
            # "//" line comment: discard through end of line, preserving the
            # newline itself so line-oriented content is otherwise unaffected.
            string(FIND "${_tail}" "\n" _nl_pos)
            if(_nl_pos EQUAL -1)
                set(_remaining "")
            else()
                string(SUBSTRING "${_tail}" ${_nl_pos} -1 _remaining)
            endif()
        else() # block comment
            string(SUBSTRING "${_tail}" 2 -1 _after_open)
            string(FIND "${_after_open}" "*/" _close_pos)
            if(_close_pos EQUAL -1)
                # Unterminated block comment - nothing after it is real code.
                set(_remaining "")
            else()
                math(EXPR _skip "${_close_pos} + 2")
                string(SUBSTRING "${_after_open}" ${_skip} -1 _remaining)
            endif()
        endif()
    endwhile()
    set(${out_var} "${_out}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (added round 7, R7-01 correction): same contract as
# bim_scan_files_for_tokens() above, except each file's content is passed
# through bim_strip_cpp_comments() first, so a forbidden token appearing only
# inside a "//" or "/* ... */" comment is never reported as a violation.
# Real, non-comment code occurrences of a forbidden token still fail exactly
# as before. Used by R6 and R7 only; R1-R5 continue to use the original
# comment-inclusive bim_scan_files_for_tokens() above, unchanged.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_tokens_ignoring_comments files tokens rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code_only)
        string(TOLOWER "${_code_only}" _content_lower)
        foreach(tok IN LISTS tokens)
            string(TOLOWER "${tok}" _tok_lower)
            string(FIND "${_content_lower}" "${_tok_lower}" _idx)
            if(NOT _idx EQUAL -1)
                list(APPEND BIM_VIOLATIONS "[${rule_id}] token '${tok}' found in ${f} (code, not comment)")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (AA Runbook D Attempt 1 correction, RD1-05): same contract as
# bim_scan_files_for_tokens_ignoring_comments() above (comments stripped
# first via bim_strip_cpp_comments()), but additionally requires each match
# to sit at an identifier boundary - the character immediately before the
# token's first character must NOT be an identifier character
# ([a-z0-9_], checked post-tolower). This is what R7/R8's "Handle(" token
# and R10's "bgfx::"/"BGFX_" tokens actually need and did not have: the
# authoritative first Runbook D attempt found R7/R8 rejecting real,
# project-owned code such as `... .windowHandle();` (main.cpp) and
# `RenderMeshHandle(...)` (renderer.hpp/.cpp) purely because those
# identifiers END with the substring "Handle(" - neither is the standalone
# OCCT `Handle(...)` construction R7/R8 exist to forbid. The same class of
# false positive applies to R10's "bgfx::" against the legitimate
# "bim::viewport_bgfx::..." namespace (the raw token is a substring of
# "..._bgfx::...").
#
# Only the SPECIFIC tokens a caller opts in via `boundary_tokens` go through
# this stricter path; every other token in a rule's token set keeps using
# the existing, unchanged substring matcher above - this does not change
# matching behavior for any token not explicitly opted in, and does not
# weaken any rule's ability to catch a genuine, boundary-correct violation
# (the negative fixtures' own tokens - e.g. leaky_bgfx.cpp's
# `bgfx::touch(0);` - are themselves already preceded by whitespace/
# punctuation, never by an identifier character, so they remain caught).
#
# A single leading sentinel character is prepended to each file's
# (comment-stripped, lowercased) content before matching, so a real token
# occurring at byte offset 0 is still correctly boundary-matched - this
# avoids relying on CMake regex "^" mid-string, which anchors to the start
# of the whole subject string, not to each candidate match position.
#
# A token ending in a literal "(" (currently only "Handle(") additionally
# allows optional horizontal whitespace between the identifier and "(" -
# "Handle (" still counts as the same OCCT construction pattern. Every
# other boundary token here (":: "/"_"-suffixed, no trailing "(") is
# matched as an exact literal suffix. The known boundary_tokens values
# passed by R7/R8/R10 below contain no regex metacharacters other than the
# ":"/"("/"_" already accounted for, so this helper does not attempt
# general-purpose regex escaping - a future boundary token containing
# other regex-special characters would need this helper extended first.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_boundary_tokens_ignoring_comments files boundary_tokens rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code_only)
        string(TOLOWER "${_code_only}" _content_lower)
        # Leading sentinel - see comment above.
        set(_content_lower " ${_content_lower}")
        foreach(tok IN LISTS boundary_tokens)
            string(TOLOWER "${tok}" _tok_lower)
            string(REGEX MATCH "\\($" _ends_with_paren "${_tok_lower}")
            if(NOT _ends_with_paren STREQUAL "")
                string(LENGTH "${_tok_lower}" _tok_len)
                math(EXPR _prefix_len "${_tok_len} - 1")
                string(SUBSTRING "${_tok_lower}" 0 ${_prefix_len} _tok_ident)
                set(_pattern "[^a-z0-9_]${_tok_ident}[ \t]*\\(")
            else()
                set(_pattern "[^a-z0-9_]${_tok_lower}")
            endif()
            string(REGEX MATCH "${_pattern}" _match "${_content_lower}")
            if(NOT _match STREQUAL "")
                list(APPEND BIM_VIOLATIONS "[${rule_id}] boundary-matched token '${tok}' found in ${f} (code, not comment)")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (AA RD1.1 correction, RD1-05A): identical contract to
# bim_scan_files_for_boundary_tokens_ignoring_comments() immediately above -
# same identifier-boundary rule, same leading sentinel, same optional
# -whitespace-before-"(" allowance - EXCEPT this variant does not
# lowercase either the file content or the token before matching, so it is
# exact-case. Added specifically for R10's "BGFX_" macro-prefix token:
# Architecture Authority's own executed-checker run found the
# case-insensitive path (which R10 used for "BGFX_" until this correction)
# lowercasing src/desktop/src/evidence_mode.cpp's legitimate lowercase
# metadata string/identifier "bgfx_version_frozen_baseline" down to a false
# match against the lowercased "bgfx_" token - "BGFX_" is, in real bgfx
# headers, always an upper-case macro prefix (e.g. BGFX_STATE_DEFAULT), and
# a lowercase identifier that merely happens to start with the same six
# letters is not that macro and must not be flagged. "Handle(" (R7/R8) and
# raw "bgfx::" (R10) are deliberately NOT switched to this path - the AA's
# instruction is explicit that both remain case-insensitive as already
# intended - only "BGFX_" moves here.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_case_sensitive_boundary_tokens_ignoring_comments files boundary_tokens rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code_only)
        # No string(TOLOWER ...) here - this path is deliberately exact-case
        # (RD1-05A).
        set(_content_exact " ${_code_only}")
        foreach(tok IN LISTS boundary_tokens)
            string(REGEX MATCH "\\($" _ends_with_paren "${tok}")
            if(NOT _ends_with_paren STREQUAL "")
                string(LENGTH "${tok}" _tok_len)
                math(EXPR _prefix_len "${_tok_len} - 1")
                string(SUBSTRING "${tok}" 0 ${_prefix_len} _tok_ident)
                set(_pattern "[^A-Za-z0-9_]${_tok_ident}[ \t]*\\(")
            else()
                set(_pattern "[^A-Za-z0-9_]${tok}")
            endif()
            string(REGEX MATCH "${_pattern}" _match "${_content_exact}")
            if(NOT _match STREQUAL "")
                list(APPEND BIM_VIOLATIONS "[${rule_id}] case-sensitive boundary-matched token '${tok}' found in ${f} (code, not comment)")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T002, R18): same contract as
# bim_scan_files_for_tokens_ignoring_comments() above (comments stripped first
# via bim_strip_cpp_comments(), then a case-insensitive plain substring scan of
# every token) with exactly one addition: `exempt_identifiers` is a list of
# EXACT identifiers that are removed from the comment-stripped code BEFORE the
# substring scan. An identifier is removed only where it occurs as a complete,
# stand-alone, exactly-cased (case-sensitive) identifier - the character
# immediately before and after the occurrence must not be an identifier
# character ([A-Za-z0-9_]) - so a longer identifier that merely contains it
# (MyNodeIdExhausted, NodeIdExhaustedMap), or a differently-cased spelling, is
# NOT exempt and is scanned normally. Each removed occurrence is replaced by a
# single space (never by nothing), so removal can never glue two neighbouring
# tokens into a new forbidden spelling. Sentinel spaces at both ends let an
# occurrence at the very start or end of a file still have both boundaries; the
# removal is repeated until it no longer changes the text, so back-to-back
# occurrences that share a boundary character are all removed. Used by R18 only,
# with the single exempt identifier "NodeIdExhausted". Like the other helpers,
# this one does not attempt general regex escaping: exempt identifiers must be
# plain identifier characters.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_tokens_ignoring_comments_except_exact_identifiers files tokens exempt_identifiers rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code_only)
        set(_code_only " ${_code_only} ")
        foreach(_exempt IN LISTS exempt_identifiers)
            set(_exempt_changing TRUE)
            while(_exempt_changing)
                string(REGEX REPLACE "([^A-Za-z0-9_])${_exempt}([^A-Za-z0-9_])" "\\1 \\2" _code_next "${_code_only}")
                if(_code_next STREQUAL _code_only)
                    set(_exempt_changing FALSE)
                else()
                    set(_code_only "${_code_next}")
                endif()
            endwhile()
        endforeach()
        string(TOLOWER "${_code_only}" _content_lower)
        foreach(tok IN LISTS tokens)
            string(TOLOWER "${tok}" _tok_lower)
            string(FIND "${_content_lower}" "${_tok_lower}" _idx)
            if(NOT _idx EQUAL -1)
                list(APPEND BIM_VIOLATIONS "[${rule_id}] token '${tok}' found in ${f} (code, not comment)")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T003, R19/R20): scans the NON-COMMENT text of CMakeLists.txt files
# for a list of forbidden (case-insensitive) substrings. Every `#` through the
# end of its line is removed first, so a comment that merely describes a
# forbidden dependency never self-triggers the rule; real target names in
# target_link_libraries() and friends still do. Bracket comments (#[[ ... ]])
# are not used in this repository and are not handled.
# ------------------------------------------------------------------------------
function(bim_scan_cmake_files_for_tokens_ignoring_comments files tokens rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        string(REGEX REPLACE "#[^\n]*" "" _code_only "${_content}")
        string(TOLOWER "${_code_only}" _content_lower)
        foreach(tok IN LISTS tokens)
            string(TOLOWER "${tok}" _tok_lower)
            string(FIND "${_content_lower}" "${_tok_lower}" _idx)
            if(NOT _idx EQUAL -1)
                list(APPEND BIM_VIOLATIONS "[${rule_id}] token '${tok}' found in ${f} (CMake code, not comment)")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T003, R20): rejects exact, stand-alone, case-sensitive identifiers
# in real code (comments stripped first via bim_strip_cpp_comments()). An
# identifier matches only where the character immediately before and after it
# is not an identifier character ([A-Za-z0-9_]); sentinel spaces at both ends let
# an occurrence at the very start or end of a file still have both boundaries.
# So `AddLevel` matches `document.AddLevel(level)` but never `ListLevels`,
# `FindLevel` or `MyAddLevel`. Identifiers must be plain identifier characters
# (no regex escaping is attempted).
# ------------------------------------------------------------------------------
function(bim_scan_files_for_exact_identifiers_ignoring_comments files identifiers rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code_only)
        set(_code_only " ${_code_only} ")
        foreach(_id IN LISTS identifiers)
            string(REGEX MATCH "[^A-Za-z0-9_]${_id}[^A-Za-z0-9_]" _match "${_code_only}")
            if(NOT _match STREQUAL "")
                list(APPEND BIM_VIOLATIONS "[${rule_id}] forbidden identifier '${_id}' found in ${f} (code, not comment)")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T003, R20): in real code (comments stripped first), the stand-alone
# identifier `Document` may appear ONLY as the referent of a const lvalue
# reference. Every `const Document&` / `const bim::document::Document&` /
# `const document::Document&` / `const ::bim::document::Document&` and every
# east-const `Document const&` form (whitespace anywhere around `::`, `const` and
# `&`) is blanked out first, the blanking repeated until the text stops changing;
# any stand-alone `Document` identifier that is left over is a mutable or
# otherwise non-read-only use (`Document&`, `Document *`, a by-value Document, a
# template argument, `using Alias = ...Document`, `Document::Member`, ...) and is
# reported. This is intentionally NOT a test for the substring "Document&": the
# permitted const reference passes, a non-const one fails. `DocumentResult`,
# `DocumentResultCode` and any other longer identifier are different identifiers
# and never match, because the stand-alone test requires a non-identifier
# character on both sides.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_non_const_document_ignoring_comments files rule_id)
    set(_ws "[ \t\r\n]")
    set(_qual "(::${_ws}*)?((bim${_ws}*::${_ws}*)?document${_ws}*::${_ws}*)?")
    set(_west_const_re "([^A-Za-z0-9_])const${_ws}+${_qual}Document${_ws}*&")
    set(_east_const_re "([^A-Za-z0-9_])${_qual}Document${_ws}+const${_ws}*&")
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code_only)
        set(_code_only " ${_code_only} ")
        foreach(_re IN ITEMS "${_west_const_re}" "${_east_const_re}")
            set(_changing TRUE)
            while(_changing)
                string(REGEX REPLACE "${_re}" "\\1 " _code_next "${_code_only}")
                if(_code_next STREQUAL _code_only)
                    set(_changing FALSE)
                else()
                    set(_code_only "${_code_next}")
                endif()
            endwhile()
        endforeach()
        string(REGEX MATCH "[^A-Za-z0-9_]Document[^A-Za-z0-9_]" _match "${_code_only}")
        if(NOT _match STREQUAL "")
            list(APPEND BIM_VIOLATIONS "[${rule_id}] non-const use of the Document type (only a const reference is allowed) in ${f} (code, not comment)")
        endif()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T004, R22): link-scope parser for CMakeLists.txt files. In the
# NON-COMMENT text of each file (every `#` through the end of its line removed),
# every target_link_libraries( ... ) call is split into whitespace-separated
# arguments; the first is the target, and each later argument inherits the most
# recent PUBLIC / PRIVATE / INTERFACE keyword (no keyword seen yet = "NONE", the
# plain signature). An argument equal (case-insensitive) to one of `restricted`
# whose scope is not PRIVATE is a violation. Arguments are compared whole, so
# bim::persistence_extras would not match bim::persistence. Calls are consumed
# one at a time (never joined into a CMake list), so a generator expression
# containing `;` cannot corrupt the parse. Bracket comments are not used in this
# repository and are not handled.
# ------------------------------------------------------------------------------
function(bim_scan_cmake_link_scope_private_only files restricted rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        string(REGEX REPLACE "#[^\n]*" "" _rest "${_content}")
        set(_more TRUE)
        while(_more)
            string(REGEX MATCH "[Tt][Aa][Rr][Gg][Ee][Tt]_[Ll][Ii][Nn][Kk]_[Ll][Ii][Bb][Rr][Aa][Rr][Ii][Ee][Ss][ \t\r\n]*\\(([^)]*)\\)" _call "${_rest}")
            if(_call STREQUAL "")
                set(_more FALSE)
            else()
                set(_args "${CMAKE_MATCH_1}")
                string(FIND "${_rest}" "${_call}" _call_pos)
                string(LENGTH "${_call}" _call_len)
                math(EXPR _after "${_call_pos} + ${_call_len}")
                string(SUBSTRING "${_rest}" ${_after} -1 _rest)
                string(REGEX REPLACE "[ \t\r\n]+" ";" _arg_list "${_args}")
                set(_scope "NONE")
                set(_first TRUE)
                foreach(_arg IN LISTS _arg_list)
                    if(_arg STREQUAL "")
                        continue()
                    endif()
                    if(_first)
                        set(_first FALSE)
                        continue()
                    endif()
                    if(_arg STREQUAL "PUBLIC" OR _arg STREQUAL "PRIVATE" OR _arg STREQUAL "INTERFACE")
                        set(_scope "${_arg}")
                        continue()
                    endif()
                    string(TOLOWER "${_arg}" _arg_lower)
                    foreach(_r IN LISTS restricted)
                        string(TOLOWER "${_r}" _r_lower)
                        if(_arg_lower STREQUAL _r_lower AND NOT _scope STREQUAL "PRIVATE")
                            list(APPEND BIM_VIOLATIONS "[${rule_id}] '${_r}' is linked with scope ${_scope} in ${f} (must be PRIVATE)")
                        endif()
                    endforeach()
                endforeach()
            endif()
        endwhile()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T004, R22): the DocumentResultCode enumeration in the given public
# headers must carry no persistence enumerator. Comments are stripped first; the
# body `{ ... }` of `enum class DocumentResultCode` (exactly that identifier -
# DocumentLifecycleResultCode never matches because `enum class
# DocumentResultCode` is not a substring of it) is isolated, and any of the
# supplied (case-insensitive) substrings inside that body is a violation.
#
# A8-R1: the optional fourth argument is a list of exempt enumerator identifiers.
# Before the substring scan, the body is split into identifiers (every run of
# non-identifier characters becomes a separator) and each identifier that equals
# an exempt entry EXACTLY (case-sensitive, whole identifier) is removed. An
# identifier that merely contains an exempt name, or differs from it in case, is
# not exempt. With no fourth argument the behaviour is unchanged.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_result_code_enum_tokens files tokens rule_id)
    set(_exempt_identifiers "${ARGN}")
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code_only)
        string(REGEX MATCH "enum[ \t\r\n]+class[ \t\r\n]+DocumentResultCode[^{]*{([^}]*)}" _enum "${_code_only}")
        if(_enum STREQUAL "")
            continue()
        endif()
        set(_body "${CMAKE_MATCH_1}")
        if(_exempt_identifiers)
            string(REGEX REPLACE "[^A-Za-z0-9_]+" ";" _body_ids "${_body}")
            list(REMOVE_ITEM _body_ids ${_exempt_identifiers})
            string(REPLACE ";" " " _body "${_body_ids}")
        endif()
        string(TOLOWER "${_body}" _body_lower)
        foreach(tok IN LISTS tokens)
            string(TOLOWER "${tok}" _tok_lower)
            string(FIND "${_body_lower}" "${_tok_lower}" _idx)
            if(NOT _idx EQUAL -1)
                list(APPEND BIM_VIOLATIONS "[${rule_id}] enumerator containing '${tok}' found in DocumentResultCode in ${f}")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

if(BIM_ARCH_CHECK_RULE STREQUAL "ALL")

# ------------------------------------------------------------------------------
# R1 - model public headers must not leak third-party types
# ------------------------------------------------------------------------------
file(GLOB_RECURSE _model_public_headers
    "${BIM_ARCH_CHECK_ROOT}/model/include/*.h"
    "${BIM_ARCH_CHECK_ROOT}/model/include/*.hpp"
    "${BIM_ARCH_CHECK_ROOT}/model/include/*.hh"
    "${BIM_ARCH_CHECK_ROOT}/model/include/*.hxx"
)
set(_r1_tokens
    "TopoDS_" "gp_Pnt" "gp_Trsf" "gp_Ax" "BRep" "Handle("
    "<Qt" "QObject" "sqlite3" "IfcOpenShell" "OdDb" "OdString" "opencascade"
)
bim_scan_files_for_tokens("${_model_public_headers}" "${_r1_tokens}" "R1-model-public-header-leak")

# ------------------------------------------------------------------------------
# R2 - foundation has zero project/third-party dependency
# ------------------------------------------------------------------------------
file(GLOB_RECURSE _foundation_sources
    "${BIM_ARCH_CHECK_ROOT}/foundation/include/*.h"
    "${BIM_ARCH_CHECK_ROOT}/foundation/include/*.hpp"
    "${BIM_ARCH_CHECK_ROOT}/foundation/src/*.h"
    "${BIM_ARCH_CHECK_ROOT}/foundation/src/*.hpp"
    "${BIM_ARCH_CHECK_ROOT}/foundation/src/*.cpp"
)
set(_r2_tokens
    "bim/model" "bim/geometry" "bim/persistence" "bim/transactions"
    "bim/query" "bim/commands" "bim/dependency_graph"
    "Qt" "TopoDS" "gp_Pnt" "sqlite3" "IfcOpenShell" "OdDb" "spdlog" "fmt/"
)
bim_scan_files_for_tokens("${_foundation_sources}" "${_r2_tokens}" "R2-foundation-dependency")

# ------------------------------------------------------------------------------
# R3 - no direct SQLite in commands
# ------------------------------------------------------------------------------
file(GLOB_RECURSE _commands_sources
    "${BIM_ARCH_CHECK_ROOT}/commands/*.h"
    "${BIM_ARCH_CHECK_ROOT}/commands/*.hpp"
    "${BIM_ARCH_CHECK_ROOT}/commands/*.cpp"
    "${BIM_ARCH_CHECK_ROOT}/commands/CMakeLists.txt"
)
bim_scan_files_for_tokens("${_commands_sources}" "sqlite3" "R3-commands-direct-sqlite")

# ------------------------------------------------------------------------------
# R4 - no raw OCCT in viewport/desktop public headers (future modules; empty
# file lists in P0-T001 since only README.md exists there today)
# ------------------------------------------------------------------------------
file(GLOB_RECURSE _future_public_headers
    "${BIM_ARCH_CHECK_ROOT}/viewport/*.h"
    "${BIM_ARCH_CHECK_ROOT}/viewport/*.hpp"
    "${BIM_ARCH_CHECK_ROOT}/desktop/*.h"
    "${BIM_ARCH_CHECK_ROOT}/desktop/*.hpp"
)
set(_r4_tokens "TopoDS_" "BRep" "gp_Pnt" "opencascade")
bim_scan_files_for_tokens("${_future_public_headers}" "${_r4_tokens}" "R4-future-module-occt-leak")

# ------------------------------------------------------------------------------
# R5 - foundation's own CMakeLists.txt links against nothing (non-comment
# lines only, so a comment merely describing this rule cannot self-trigger it)
# ------------------------------------------------------------------------------
set(_foundation_cmake "${BIM_ARCH_CHECK_ROOT}/foundation/CMakeLists.txt")
if(EXISTS "${_foundation_cmake}")
    file(STRINGS "${_foundation_cmake}" _foundation_cmake_all_lines)
    foreach(_line IN LISTS _foundation_cmake_all_lines)
        string(STRIP "${_line}" _stripped)
        if(_stripped MATCHES "^#")
            continue()
        endif()
        if(_stripped MATCHES "target_link_libraries")
            list(APPEND BIM_VIOLATIONS
                "[R5-foundation-cmake-link] non-comment target_link_libraries() line in foundation/CMakeLists.txt: ${_stripped}")
        endif()
    endforeach()
endif()

endif() # BIM_ARCH_CHECK_RULE STREQUAL "ALL"

# ------------------------------------------------------------------------------
# R6 - geometry_api public headers must not leak OCCT types (P0-T002;
# Amendment 01 AA-C09). Selectable alone via
# BIM_ARCH_CHECK_RULE=GEOMETRY_API_NO_OCCT_LEAK. Comment-aware since round 7
# (R7-01 correction): scans actual C/C++ code only, ignoring "//" and
# "/* ... */" comments, so architecture documentation that merely names a
# forbidden OCCT token while explaining this very rule does not self-trigger
# it - see bim_scan_files_for_tokens_ignoring_comments() above.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "GEOMETRY_API_NO_OCCT_LEAK")
    file(GLOB_RECURSE _geometry_api_public_headers
        "${BIM_ARCH_CHECK_ROOT}/geometry/api/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/geometry/api/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/geometry/api/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/geometry/api/include/*.hxx"
    )
    set(_r6_tokens
        "TopoDS_" "gp_Pnt" "gp_Vec" "gp_Dir" "gp_Trsf" "gp_Ax" "BRep" "Handle(" "opencascade"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_geometry_api_public_headers}" "${_r6_tokens}" "R6-geometry-api-occt-leak")
endif()

# ------------------------------------------------------------------------------
# R7 - bim_geometry_occt is the ONLY owner of OCCT: no OCCT token may appear
# anywhere under BIM_ARCH_CHECK_ROOT outside geometry/occt/** (P0-T002;
# Amendment 01 AA-C09). Selectable alone via
# BIM_ARCH_CHECK_RULE=GEOMETRY_OCCT_ONLY_KERNEL_OWNER. Comment-aware since
# round 7 (R7-01 correction) for the same reason as R6 above - see
# bim_scan_files_for_tokens_ignoring_comments() above.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "GEOMETRY_OCCT_ONLY_KERNEL_OWNER")
    file(GLOB_RECURSE _all_source_files
        "${BIM_ARCH_CHECK_ROOT}/*.h"
        "${BIM_ARCH_CHECK_ROOT}/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/*.cc"
    )
    set(_geometry_occt_dir "${BIM_ARCH_CHECK_ROOT}/geometry/occt/")
    set(_non_occt_owner_files "")
    foreach(f IN LISTS _all_source_files)
        string(FIND "${f}" "${_geometry_occt_dir}" _owner_idx)
        if(_owner_idx EQUAL -1)
            list(APPEND _non_occt_owner_files "${f}")
        endif()
    endforeach()
    # AA Runbook D Attempt 1 correction (RD1-05): "Handle(" moved out to a
    # separate boundary-aware pass below - see
    # bim_scan_files_for_boundary_tokens_ignoring_comments() above. The
    # authoritative first attempt found this plain substring match
    # rejecting real project code such as `...windowHandle();` (main.cpp)
    # and `RenderMeshHandle(...)` (renderer.cpp), neither of which is the
    # standalone OCCT `Handle(...)` construction this token exists to catch.
    set(_r7_tokens
        "TopoDS_" "gp_Pnt" "gp_Vec" "gp_Dir" "gp_Trsf" "gp_Ax" "BRep" "opencascade"
    )
    set(_r7_boundary_tokens "Handle(")
    bim_scan_files_for_tokens_ignoring_comments("${_non_occt_owner_files}" "${_r7_tokens}" "R7-occt-outside-kernel-owner")
    # P0-T004 Phase F AA correction: OCCT Handle(...) is a case-sensitive C++
    # construct. The prior case-insensitive boundary helper also matched the
    # unrelated lowercase persistence accessor handle(). Keep identifier-boundary
    # and comment stripping semantics, but require exact-case Handle( for R7.
    bim_scan_files_for_case_sensitive_boundary_tokens_ignoring_comments("${_non_occt_owner_files}" "${_r7_boundary_tokens}" "R7-occt-outside-kernel-owner")
endif()

# ------------------------------------------------------------------------------
# R8 - bim::viewport's public contract (VIEWPORT_PUBLIC_NEUTRAL, P0-T003) -
# no Qt/bgfx/D3D/Windows/OCCT/BIM-semantic token under
# <root>/viewport/include/** or <root>/viewport/bgfx/include/**. Selectable
# alone via BIM_ARCH_CHECK_RULE=VIEWPORT_PUBLIC_NEUTRAL. Comment-aware (see
# P0-T003 ADDITION NOTE above) for the same reason R6/R7 are.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "VIEWPORT_PUBLIC_NEUTRAL")
    file(GLOB_RECURSE _viewport_public_headers
        "${BIM_ARCH_CHECK_ROOT}/viewport/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/viewport/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/viewport/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/viewport/include/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/viewport/bgfx/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/viewport/bgfx/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/viewport/bgfx/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/viewport/bgfx/include/*.hxx"
    )
    # AA Runbook D Attempt 1 correction (RD1-05): "Handle(" moved out to a
    # separate boundary-aware pass below (same rationale as R7's above - the
    # authoritative first attempt found this token, as a plain substring,
    # rejecting real project code such as `RenderMeshHandle(...)`, declared
    # right inside this rule's own scanned scope in renderer.hpp). The
    # bgfx/Qt/D3D/BIM-semantic tokens are untouched - RD1-05 did not report
    # a false positive against any of them within viewport/include/** or
    # viewport/bgfx/include/**, the neutral contract's own public headers
    # never legitimately reference bim::viewport_bgfx (or any other
    # first-party module) by design, so R8's "bgfx::" token has no
    # equivalent RD1-05 finding the way R10's does below.
    set(_r8_tokens
        # Qt
        "<Qt" "QObject" "QWidget" "QString" "Qt::"
        # bgfx
        "<bgfx/" "bgfx::" "BGFX_"
        # D3D / Windows native
        "d3d11.h" "ID3D11" "D3D11_" "dxgi.h" "IDXGI" "<Windows.h>" "HWND"
        # OCCT
        "TopoDS_" "gp_Pnt" "gp_Vec" "gp_Dir" "gp_Trsf" "gp_Ax" "BRep" "opencascade"
        # BIM semantic/model/query modules (bim::viewport/bim::viewport_bgfx
        # themselves are never matched by these tokens - see the namespace
        # -qualified forms chosen below)
        "bim::model" "bim::query" "bim::transactions" "bim::commands"
        "bim::persistence" "bim::foundation" "bim::geometry_api" "bim::geometry_occt"
        "bim/model/" "bim/query/" "bim/transactions/" "bim/commands/"
        "bim/persistence/" "bim/foundation/" "bim/geometry/"
    )
    set(_r8_boundary_tokens "Handle(")
    bim_scan_files_for_tokens_ignoring_comments("${_viewport_public_headers}" "${_r8_tokens}" "R8-viewport-public-neutral")
    bim_scan_files_for_boundary_tokens_ignoring_comments("${_viewport_public_headers}" "${_r8_boundary_tokens}" "R8-viewport-public-neutral")
endif()

# ------------------------------------------------------------------------------
# R9 - Qt is owned exclusively by src/desktop/** (QT_DESKTOP_ONLY, P0-T003).
# Mirrors R7's ownership-partition pattern: partition all first-party files
# by whether they live under <root>/desktop/**, then scan only the
# outside-owner subset for Qt tokens. Selectable alone via
# BIM_ARCH_CHECK_RULE=QT_DESKTOP_ONLY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "QT_DESKTOP_ONLY")
    file(GLOB_RECURSE _all_source_files_r9
        "${BIM_ARCH_CHECK_ROOT}/*.h"
        "${BIM_ARCH_CHECK_ROOT}/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/*.cc"
    )
    set(_desktop_dir "${BIM_ARCH_CHECK_ROOT}/desktop/")
    set(_non_desktop_owner_files "")
    foreach(f IN LISTS _all_source_files_r9)
        string(FIND "${f}" "${_desktop_dir}" _owner_idx)
        if(_owner_idx EQUAL -1)
            list(APPEND _non_desktop_owner_files "${f}")
        endif()
    endforeach()
    # AA Source Review Round 2 MINOR: R9's token list previously covered
    # only a handful of the most common Qt Widgets symbols, giving weaker
    # coverage than R8's own grouped Qt list just above (which additionally
    # matches "<Qt" - header includes - and "Qt::"). Expanded here to also
    # catch QWindow/QScreen-based surface code (src/desktop's own M08/M11
    # corrections use these directly) and the other Qt Gui/Widgets/Core
    # symbols this codebase actually uses, mirroring R8's grouped style.
    set(_r9_tokens
        "<Qt" "Qt::" "QObject" "QWidget" "QString" "QApplication"
        "QGuiApplication" "QCoreApplication" "QWindow" "QMainWindow"
        "QTimer" "QScreen" "QMouseEvent" "QWheelEvent" "QResizeEvent"
        "QShowEvent" "QHideEvent" "QCloseEvent" "QExposeEvent"
        "QPlatformSurfaceEvent" "QDebug" "qDebug(" "Q_OBJECT" "Q_ASSERT"
        "QComboBox" "QLabel" "QStatusBar" "QToolBar" "QVBoxLayout"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_non_desktop_owner_files}" "${_r9_tokens}" "R9-qt-outside-desktop-owner")
endif()

# ------------------------------------------------------------------------------
# R10 - bgfx is owned exclusively by src/viewport/bgfx/** (BGFX_VIEWPORT_OWNER,
# P0-T003). Mirrors R7's ownership-partition pattern, symmetric to R9.
# Selectable alone via BIM_ARCH_CHECK_RULE=BGFX_VIEWPORT_OWNER.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "BGFX_VIEWPORT_OWNER")
    file(GLOB_RECURSE _all_source_files_r10
        "${BIM_ARCH_CHECK_ROOT}/*.h"
        "${BIM_ARCH_CHECK_ROOT}/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/*.cc"
    )
    set(_viewport_bgfx_dir "${BIM_ARCH_CHECK_ROOT}/viewport/bgfx/")
    set(_non_bgfx_owner_files "")
    foreach(f IN LISTS _all_source_files_r10)
        string(FIND "${f}" "${_viewport_bgfx_dir}" _owner_idx)
        if(_owner_idx EQUAL -1)
            list(APPEND _non_bgfx_owner_files "${f}")
        endif()
    endforeach()
    # AA Runbook D Attempt 1 correction (RD1-05): "bgfx::" and "BGFX_" moved
    # out to a separate boundary-aware pass below - the authoritative first
    # attempt found "bgfx::", as a plain substring, matching the tail of the
    # legitimate first-party namespace "bim::viewport_bgfx::..." (e.g.
    # "bim::viewport_bgfx::Renderer" used throughout src/desktop/**), which
    # is exactly the adapter usage the frozen architecture allows - not a
    # desktop-side raw bgfx:: call. "<bgfx/" has no equivalent false
    # positive (no legitimate identifier ends with that literal, "<"
    # -prefixed substring) and stays on the plain substring path.
    #
    # AA RD1.1 correction (RD1-05A): "BGFX_" split out from "bgfx::" into
    # its own, exact-case pass. Architecture Authority's own executed run
    # of the RD1-05 checker found "BGFX_", via the shared case-insensitive
    # boundary path both tokens previously used, lowercasing to "bgfx_" and
    # false-matching src/desktop/src/evidence_mode.cpp's legitimate
    # lowercase metadata string/identifier "bgfx_version_frozen_baseline" -
    # a real bgfx macro prefix is always upper-case (e.g.
    # BGFX_STATE_DEFAULT), so a lowercase identifier merely starting with
    # the same letters is not that macro. "bgfx::" keeps the
    # case-insensitive path unchanged (still correctly rejects
    # tests/fixtures/p0_t003_bad_bgfx_owner's `bgfx::touch(0);` and still
    # correctly allows `bim::viewport_bgfx::Renderer`) - only "BGFX_"
    # moves to the new exact-case helper, per the AA's explicit instruction
    # not to make "BGFX_" case-insensitive.
    set(_r10_tokens "<bgfx/")
    set(_r10_case_insensitive_boundary_tokens "bgfx::")
    set(_r10_case_sensitive_boundary_tokens "BGFX_")
    bim_scan_files_for_tokens_ignoring_comments("${_non_bgfx_owner_files}" "${_r10_tokens}" "R10-bgfx-outside-viewport-owner")
    bim_scan_files_for_boundary_tokens_ignoring_comments("${_non_bgfx_owner_files}" "${_r10_case_insensitive_boundary_tokens}" "R10-bgfx-outside-viewport-owner")
    bim_scan_files_for_case_sensitive_boundary_tokens_ignoring_comments("${_non_bgfx_owner_files}" "${_r10_case_sensitive_boundary_tokens}" "R10-bgfx-outside-viewport-owner")
endif()

# ------------------------------------------------------------------------------
# R11 - no first-party file, anywhere, includes D3D11/DXGI directly
# (NO_DIRECT_D3D, P0-T003). Deliberately has NO exception directory - not
# even <root>/viewport/bgfx/** - D3D11 is reached ONLY through bgfx's own
# abstraction. Selectable alone via BIM_ARCH_CHECK_RULE=NO_DIRECT_D3D.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "NO_DIRECT_D3D")
    file(GLOB_RECURSE _all_source_files_r11
        "${BIM_ARCH_CHECK_ROOT}/*.h"
        "${BIM_ARCH_CHECK_ROOT}/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/*.cc"
    )
    set(_r11_tokens "d3d11.h" "ID3D11" "D3D11_" "dxgi.h" "IDXGI")
    bim_scan_files_for_tokens_ignoring_comments("${_all_source_files_r11}" "${_r11_tokens}" "R11-no-direct-d3d")
endif()

# ------------------------------------------------------------------------------
# R12 - raw SQLite API ownership belongs only to src/persistence
# (SQLITE_PERSISTENCE_ONLY, P0-T004 Phase F). Mirrors R7/R9/R10's
# ownership-partition pattern exactly: partition all first-party files by
# whether they live under <root>/persistence/**, then scan only the
# outside-owner subset for SQLite implementation tokens. Selectable alone
# via BIM_ARCH_CHECK_RULE=SQLITE_PERSISTENCE_ONLY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "SQLITE_PERSISTENCE_ONLY")
    file(GLOB_RECURSE _all_source_files_r12
        "${BIM_ARCH_CHECK_ROOT}/*.h"
        "${BIM_ARCH_CHECK_ROOT}/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/*.cc"
    )
    set(_persistence_dir "${BIM_ARCH_CHECK_ROOT}/persistence/")
    set(_non_persistence_owner_files "")
    foreach(f IN LISTS _all_source_files_r12)
        string(FIND "${f}" "${_persistence_dir}" _owner_idx)
        if(_owner_idx EQUAL -1)
            list(APPEND _non_persistence_owner_files "${f}")
        endif()
    endforeach()
    set(_r12_tokens
        "#include <sqlite3.h>" "#include \"sqlite3.h\""
        "sqlite3_" "SQLITE_" "sqlite3*" "sqlite3 *"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_non_persistence_owner_files}" "${_r12_tokens}" "R12-sqlite-outside-persistence-owner")
endif()

# ------------------------------------------------------------------------------
# R13 - bim::persistence's public contract stays vendor-neutral
# (PERSISTENCE_PUBLIC_NEUTRAL, P0-T004 Phase F): no SQLite implementation
# token under <root>/persistence/include/**. Mirrors R6/R8's
# public-header-neutrality pattern: only the public include/** subtree is
# globbed, so <root>/persistence/src/detail/** (private headers such as
# schema_v1.hpp/journal_store.hpp, which do contain the opaque private
# sqlite3* type) is never even in this rule's file list - not merely
# tolerated by a token exception. Selectable alone via
# BIM_ARCH_CHECK_RULE=PERSISTENCE_PUBLIC_NEUTRAL. R13 is specifically the
# public-boundary rule; R12 above is the ownership rule.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "PERSISTENCE_PUBLIC_NEUTRAL")
    file(GLOB_RECURSE _persistence_public_headers
        "${BIM_ARCH_CHECK_ROOT}/persistence/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/persistence/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/persistence/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/persistence/include/*.hxx"
    )
    set(_r13_tokens
        "#include <sqlite3.h>" "#include \"sqlite3.h\""
        "sqlite3_" "SQLITE_" "sqlite3*" "sqlite3 *"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_persistence_public_headers}" "${_r13_tokens}" "R13-persistence-public-sqlite-leak")
endif()

# ------------------------------------------------------------------------------
# R14 - raw IfcOpenShell API ownership belongs only to src/interop/ifc
# (IFC_OPEN_SHELL_ONLY_IFC_OWNER, P0-T005). Mirrors R7/R9/R10/R12's
# ownership-partition pattern (partition all first-party files by whether
# they live under <root>/interop/ifc/**, then scan only the outside-owner
# subset), but - per Implementation Brief BIM-TASK-P0-T005-CLAUDE v1.0
# section 13's explicit instruction - every token is matched through the
# existing identifier-boundary-aware helpers (RD1-05/RD1-05A), not R12's
# plain-substring helper. Selectable alone via
# BIM_ARCH_CHECK_RULE=IFC_OPEN_SHELL_ONLY_IFC_OWNER.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "IFC_OPEN_SHELL_ONLY_IFC_OWNER")
    file(GLOB_RECURSE _all_source_files_r14
        "${BIM_ARCH_CHECK_ROOT}/*.h"
        "${BIM_ARCH_CHECK_ROOT}/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/*.cc"
    )
    set(_interop_ifc_dir "${BIM_ARCH_CHECK_ROOT}/interop/ifc/")
    set(_non_ifc_owner_files "")
    foreach(f IN LISTS _all_source_files_r14)
        string(FIND "${f}" "${_interop_ifc_dir}" _owner_idx)
        if(_owner_idx EQUAL -1)
            list(APPEND _non_ifc_owner_files "${f}")
        endif()
    endforeach()
    # "::"-suffixed so each token is inherently right-bounded (mirroring
    # R10's "bgfx::"), combined with the existing helper's left-boundary
    # check - a real project-owned identifier that merely ENDS with one of
    # these names (there are none in this codebase today) would still not
    # false-match, since the "::" immediately after it would not be present.
    set(_r14_case_sensitive_boundary_tokens
        "IfcOpenShell::" "IfcParse::" "IfcUtil::" "Ifc4::"
    )
    # Header-include forms: naturally delimited by "<"/"/" already (mirrors
    # R10's "<bgfx/" treatment), so the plain comment-aware substring helper
    # is sufficient here - no boundary-token variant needed for these two.
    set(_r14_include_tokens "<ifcparse/" "<ifcgeom/")
    bim_scan_files_for_case_sensitive_boundary_tokens_ignoring_comments("${_non_ifc_owner_files}" "${_r14_case_sensitive_boundary_tokens}" "R14-ifcopenshell-outside-ifc-owner")
    bim_scan_files_for_tokens_ignoring_comments("${_non_ifc_owner_files}" "${_r14_include_tokens}" "R14-ifcopenshell-outside-ifc-owner")
endif()

# ------------------------------------------------------------------------------
# R15 - bim::ifc's public contract stays vendor-neutral (IFC_PUBLIC_NEUTRAL,
# P0-T005): no IfcOpenShell/IfcParse/IfcUtil/Ifc4 token under
# <root>/interop/ifc/include/**. Mirrors R6/R8/R13's public-header
# -neutrality pattern exactly, including reusing the plain comment-aware
# substring helper (Implementation Brief BIM-TASK-P0-T005-CLAUDE v1.0
# section 13 does not extend the boundary-aware instruction to R15, and
# this rule's scanned scope - a small, entirely first-party-authored public
# header set - carries the same low false-positive risk R6/R8/R13 already
# accepted). Selectable alone via BIM_ARCH_CHECK_RULE=IFC_PUBLIC_NEUTRAL.
# R15 is specifically the public-boundary rule; R14 above is the ownership
# rule.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "IFC_PUBLIC_NEUTRAL")
    file(GLOB_RECURSE _ifc_public_headers
        "${BIM_ARCH_CHECK_ROOT}/interop/ifc/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/interop/ifc/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/interop/ifc/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/interop/ifc/include/*.hxx"
    )
    set(_r15_tokens
        "IfcOpenShell" "IfcParse" "IfcUtil" "Ifc4"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_ifc_public_headers}" "${_r15_tokens}" "R15-ifc-public-openshell-leak")
endif()

# ------------------------------------------------------------------------------
# R16 - raw ODA Drawings API ownership belongs only to src/interop/dwg
# (ODA_DRAWINGS_ONLY_DWG_OWNER, P0-T006). Mirrors R7/R9/R10/R12's
# ownership-partition pattern (partition all first-party files by whether
# they live under <root>/interop/dwg/**, then scan only the outside-owner
# subset), using the SAME plain comment-aware substring helper R12/R13 use
# (not R14's boundary-aware helper) - see this file's own P0-T006 ADDITION
# NOTE above for why. Every token here is grounded in a real symbol/macro
# actually used by src/interop/dwg/src/detail/oda_adapter.hpp/.cpp.
# Selectable alone via BIM_ARCH_CHECK_RULE=ODA_DRAWINGS_ONLY_DWG_OWNER.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "ODA_DRAWINGS_ONLY_DWG_OWNER")
    file(GLOB_RECURSE _all_source_files_r16
        "${BIM_ARCH_CHECK_ROOT}/*.h"
        "${BIM_ARCH_CHECK_ROOT}/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/*.cc"
    )
    set(_interop_dwg_dir "${BIM_ARCH_CHECK_ROOT}/interop/dwg/")
    set(_non_dwg_owner_files "")
    foreach(f IN LISTS _all_source_files_r16)
        string(FIND "${f}" "${_interop_dwg_dir}" _owner_idx)
        if(_owner_idx EQUAL -1)
            list(APPEND _non_dwg_owner_files "${f}")
        endif()
    endforeach()
    set(_r16_tokens
        "OdDb" "OdGe" "OdGi" "OdRx" "OdString" "OdError" "OdAnsiString"
        "OdStaticRxObject" "OdWrFileBuf" "OdFileBuf"
        "ExSystemServices" "ExHostAppServices"
        "odInitialize" "odUninitialize" "TEIGHA_TRIAL"
        "TD_Db" "TD_Ge" "TD_Gi" "TD_Root" "TD_Key" "TD_Alloc"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_non_dwg_owner_files}" "${_r16_tokens}" "R16-oda-drawings-outside-dwg-owner")
endif()

# ------------------------------------------------------------------------------
# R17 - bim::dwg's public contract stays vendor-neutral (DWG_PUBLIC_NEUTRAL,
# P0-T006): no ODA Drawings token under <root>/interop/dwg/include/**.
# Mirrors R6/R8/R13/R15's public-header-neutrality pattern exactly,
# including reusing the same plain comment-aware substring helper and the
# same R16 token set. Selectable alone via
# BIM_ARCH_CHECK_RULE=DWG_PUBLIC_NEUTRAL. R17 is specifically the
# public-boundary rule; R16 above is the ownership rule.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "DWG_PUBLIC_NEUTRAL")
    file(GLOB_RECURSE _dwg_public_headers
        "${BIM_ARCH_CHECK_ROOT}/interop/dwg/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/interop/dwg/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/interop/dwg/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/interop/dwg/include/*.hxx"
    )
    set(_r17_tokens
        "OdDb" "OdGe" "OdGi" "OdRx" "OdString" "OdError" "OdAnsiString"
        "OdStaticRxObject" "OdWrFileBuf" "OdFileBuf"
        "ExSystemServices" "ExHostAppServices"
        "odInitialize" "odUninitialize" "TEIGHA_TRIAL"
        "TD_Db" "TD_Ge" "TD_Gi" "TD_Root" "TD_Key" "TD_Alloc"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_dwg_public_headers}" "${_r17_tokens}" "R17-dwg-public-oda-leak")
endif()

# ------------------------------------------------------------------------------
# R18 - bim::document's public contract stays free of dependency-graph runtime
# identities and persistence/transaction internals
# (DOCUMENT_PUBLIC_RUNTIME_NEUTRAL, P1-T002): none of the frozen R18 tokens may
# appear in real code under <root>/document/include/**. Mirrors
# R6/R8/R13/R15/R17's public-header-neutrality pattern, using the same plain
# comment-aware substring semantics for every token, with one narrow
# exact-identifier exemption: the document-owned result code "NodeIdExhausted"
# (which merely contains the forbidden token "NodeId") is blanked out before the
# scan - see this file's own P1-T002 ADDITION NOTE for why and for exactly what
# is and is not exempt. Selectable alone via
# BIM_ARCH_CHECK_RULE=DOCUMENT_PUBLIC_RUNTIME_NEUTRAL.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "DOCUMENT_PUBLIC_RUNTIME_NEUTRAL")
    file(GLOB_RECURSE _document_public_headers
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.hxx"
    )
    set(_r18_tokens
        "bim/dependency_graph/" "bim::dependency_graph" "NodeId"
        "GraphResult" "RecomputePlan" "GraphSnapshot"
        "bim/persistence/" "bim::persistence"
        "bim/transactions/" "bim::transactions"
        "JournalTransaction" "JournalRecord"
    )
    # The ONLY approved exemption: the frozen document-owned result code, as an
    # exact stand-alone identifier. NodeId elsewhere, or inside any other
    # identifier, is still rejected.
    set(_r18_exempt_identifiers "NodeIdExhausted")
    bim_scan_files_for_tokens_ignoring_comments_except_exact_identifiers("${_document_public_headers}" "${_r18_tokens}" "${_r18_exempt_identifiers}" "R18-document-public-runtime-leak")
endif()

# ------------------------------------------------------------------------------
# R19 - bim::commands depends on bim::document only (COMMANDS_PUBLIC_BOUNDARY,
# P1-T003). Scope 1: every first-party source/header file under
# <root>/commands/** and the non-comment lines of <root>/commands/CMakeLists.txt
# are free of dependency-graph, transaction, persistence, SQLite, geometry_occt,
# Qt, bgfx, ODA Drawings and IfcOpenShell tokens. Scope 2: the public headers
# <root>/commands/include/** additionally carry no runtime graph identity or
# type, with no exemption. See this file's own P1-T003 ADDITION NOTE. Selectable
# alone via BIM_ARCH_CHECK_RULE=COMMANDS_PUBLIC_BOUNDARY.
# ------------------------------------------------------------------------------
set(_bim_boundary_coupling_tokens
    # dependency graph (include path, namespace, target) and OCCT kernel
    "dependency_graph" "geometry_occt"
    # transaction / persistence layers and SQLite
    "bim/transactions/" "bim::transactions" "bim/persistence/" "bim::persistence" "sqlite3"
    # Qt (R9's vocabulary)
    "<Qt" "Qt::" "QObject" "QWidget" "QString" "QApplication" "QGuiApplication"
    "QCoreApplication" "QWindow" "QMainWindow" "QTimer" "QScreen" "QMouseEvent"
    "QWheelEvent" "QResizeEvent" "QShowEvent" "QHideEvent" "QCloseEvent" "QExposeEvent"
    "QPlatformSurfaceEvent" "QDebug" "qDebug(" "Q_OBJECT" "Q_ASSERT" "QComboBox" "QLabel"
    "QStatusBar" "QToolBar" "QVBoxLayout"
    # bgfx
    "bgfx"
    # ODA Drawings (R16's vocabulary)
    "OdDb" "OdGe" "OdGi" "OdRx" "OdString" "OdError" "OdAnsiString"
    "OdStaticRxObject" "OdWrFileBuf" "OdFileBuf"
    "ExSystemServices" "ExHostAppServices"
    "odInitialize" "odUninitialize" "TEIGHA_TRIAL"
    "TD_Db" "TD_Ge" "TD_Gi" "TD_Root" "TD_Key" "TD_Alloc"
    # IfcOpenShell
    "IfcOpenShell" "IfcParse" "IfcUtil" "Ifc4::" "<ifcparse/" "<ifcgeom/"
)
set(_bim_boundary_cmake_coupling_tokens
    "dependency_graph" "geometry_occt" "transactions" "persistence" "sqlite"
    "Qt5" "Qt6" "bgfx" "OpenCASCADE" "IfcOpenShell"
)

if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "COMMANDS_PUBLIC_BOUNDARY")
    file(GLOB_RECURSE _commands_code_files
        "${BIM_ARCH_CHECK_ROOT}/commands/*.h"
        "${BIM_ARCH_CHECK_ROOT}/commands/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/commands/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/commands/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/commands/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/commands/*.cc"
    )
    file(GLOB_RECURSE _commands_public_headers
        "${BIM_ARCH_CHECK_ROOT}/commands/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/commands/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/commands/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/commands/include/*.hxx"
    )
    set(_r19_public_runtime_tokens
        "NodeId" "GraphResult" "RecomputePlan" "GraphSnapshot" "DependencyGraph"
        "JournalTransaction" "JournalRecord"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_commands_code_files}" "${_bim_boundary_coupling_tokens}" "R19-commands-coupling")
    bim_scan_files_for_tokens_ignoring_comments("${_commands_public_headers}" "${_r19_public_runtime_tokens}" "R19-commands-public-runtime-leak")
    bim_scan_cmake_files_for_tokens_ignoring_comments("${BIM_ARCH_CHECK_ROOT}/commands/CMakeLists.txt" "${_bim_boundary_cmake_coupling_tokens}" "R19-commands-cmake-coupling")
endif()

# ------------------------------------------------------------------------------
# R20 - bim::query is strictly read-only (QUERY_READ_ONLY_BOUNDARY, P1-T003).
# Every first-party source/header file under <root>/query/** is scanned for: the
# R19 coupling tokens plus the command module; any Document use other than a
# const lvalue reference; the Document mutation / command names and const_cast
# as exact identifiers. The non-comment lines of <root>/query/CMakeLists.txt are
# scanned for the same coupling plus the commands target. See this file's own
# P1-T003 ADDITION NOTE for the precise Document matching. Selectable alone via
# BIM_ARCH_CHECK_RULE=QUERY_READ_ONLY_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "QUERY_READ_ONLY_BOUNDARY")
    file(GLOB_RECURSE _query_code_files
        "${BIM_ARCH_CHECK_ROOT}/query/*.h"
        "${BIM_ARCH_CHECK_ROOT}/query/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/query/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/query/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/query/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/query/*.cc"
    )
    set(_r20_coupling_tokens ${_bim_boundary_coupling_tokens} "bim/commands/" "bim::commands" "bim_commands")
    set(_r20_cmake_coupling_tokens ${_bim_boundary_cmake_coupling_tokens} "commands")
    set(_r20_mutation_identifiers
        "AddLevel" "AddStraightWall" "UpdateLevelElevation" "UpdateStraightWall" "DeleteElement"
        "CreateLevel" "ChangeLevelElevation" "CreateStraightWall" "ChangeStraightWallGeometry"
        "AddDoor" "AddWindow" "UpdateDoor" "UpdateWindow"
        "CreateDoor" "ChangeDoor" "CreateWindow" "ChangeWindow"
        "const_cast"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_query_code_files}" "${_r20_coupling_tokens}" "R20-query-coupling")
    bim_scan_files_for_non_const_document_ignoring_comments("${_query_code_files}" "R20-query-mutable-document")
    bim_scan_files_for_exact_identifiers_ignoring_comments("${_query_code_files}" "${_r20_mutation_identifiers}" "R20-query-mutation-call")
    bim_scan_cmake_files_for_tokens_ignoring_comments("${BIM_ARCH_CHECK_ROOT}/query/CMakeLists.txt" "${_r20_cmake_coupling_tokens}" "R20-query-cmake-coupling")
endif()

# ------------------------------------------------------------------------------
# R21 - bim::persistence stays below the document layer
# (PERSISTENCE_DOCUMENT_STORE_BOUNDARY, P1-T004). Every first-party source/header
# file under <root>/persistence/** is free of document, commands, query,
# dependency-graph, geometry_occt, Qt, bgfx, ODA Drawings and IfcOpenShell tokens
# and of the runtime graph identity / derived-geometry cache names; the
# non-comment lines of <root>/persistence/CMakeLists.txt link none of those
# targets. SQLite is deliberately not scanned (R12/R13 own it). See this file's
# own P1-T004 ADDITION NOTE. Selectable alone via
# BIM_ARCH_CHECK_RULE=PERSISTENCE_DOCUMENT_STORE_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "PERSISTENCE_DOCUMENT_STORE_BOUNDARY")
    file(GLOB_RECURSE _persistence_code_files
        "${BIM_ARCH_CHECK_ROOT}/persistence/*.h"
        "${BIM_ARCH_CHECK_ROOT}/persistence/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/persistence/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/persistence/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/persistence/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/persistence/*.cc"
    )
    set(_r21_tokens
        # the layers above persistence
        "bim/document/" "bim::document" "bim_document"
        "bim/commands/" "bim::commands" "bim_commands"
        "bim/query/" "bim::query" "bim_query"
        # dependency graph (include path, namespace, target) and OCCT kernel
        "dependency_graph" "geometry_occt"
        # runtime identities and derived caches that are never persisted
        "NodeId" "GraphResult" "RecomputePlan" "GraphSnapshot" "DependencyGraph"
        "wall_geometry"
        # Qt (R9's vocabulary)
        "<Qt" "Qt::" "QObject" "QWidget" "QString" "QApplication" "QGuiApplication"
        "QCoreApplication" "QWindow" "QMainWindow" "QTimer" "QScreen" "QMouseEvent"
        "QWheelEvent" "QResizeEvent" "QShowEvent" "QHideEvent" "QCloseEvent" "QExposeEvent"
        "QPlatformSurfaceEvent" "QDebug" "qDebug(" "Q_OBJECT" "Q_ASSERT" "QComboBox" "QLabel"
        "QStatusBar" "QToolBar" "QVBoxLayout"
        # bgfx
        "bgfx"
        # ODA Drawings (R16's vocabulary)
        "OdDb" "OdGe" "OdGi" "OdRx" "OdString" "OdError" "OdAnsiString"
        "OdStaticRxObject" "OdWrFileBuf" "OdFileBuf"
        "ExSystemServices" "ExHostAppServices"
        "odInitialize" "odUninitialize" "TEIGHA_TRIAL"
        "TD_Db" "TD_Ge" "TD_Gi" "TD_Root" "TD_Key" "TD_Alloc"
        # IfcOpenShell
        "IfcOpenShell" "IfcParse" "IfcUtil" "Ifc4::" "<ifcparse/" "<ifcgeom/"
    )
    set(_r21_cmake_tokens
        "bim_document" "bim::document" "bim_commands" "bim::commands" "bim_query" "bim::query"
        "dependency_graph" "geometry_occt"
        "Qt5" "Qt6" "bgfx" "OpenCASCADE" "IfcOpenShell"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_persistence_code_files}" "${_r21_tokens}" "R21-persistence-document-store-boundary")
    bim_scan_cmake_files_for_tokens_ignoring_comments("${BIM_ARCH_CHECK_ROOT}/persistence/CMakeLists.txt" "${_r21_cmake_tokens}" "R21-persistence-cmake-coupling")
endif()

# ------------------------------------------------------------------------------
# R22 - the document lifecycle is private to bim::document
# (DOCUMENT_LIFECYCLE_BOUNDARY, P1-T004). (1) <root>/document/CMakeLists.txt
# links bim::persistence and bim::transactions only PRIVATE; (2) the public
# headers <root>/document/include/** name no SQLite or document-store vocabulary;
# (3) DocumentResultCode carries no persistence enumerator. See this file's own
# P1-T004 ADDITION NOTE. Selectable alone via
# BIM_ARCH_CHECK_RULE=DOCUMENT_LIFECYCLE_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "DOCUMENT_LIFECYCLE_BOUNDARY")
    file(GLOB_RECURSE _document_lifecycle_public_headers
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.h"
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/document/include/*.hxx"
    )
    set(_r22_restricted_link_targets
        "bim::persistence" "bim_persistence" "bim::transactions" "bim_transactions"
    )
    set(_r22_public_tokens
        "sqlite3" "SQLITE_"
        "DocumentSnapshot" "SaveDocument" "LoadDocument" "document_store" "pending_journal"
    )
    set(_r22_result_code_tokens "Persistence" "Sqlite" "Journal" "Save" "Open" "Load" "Storage")
    # A8-R1: exact whole-identifier exemption for the two hosted-opening result
    # codes ("Open" appears only through the domain word "Opening"). Nothing else.
    set(_r22_exempt_result_codes "HostedOpeningOutOfBounds" "HostedOpeningConflict")
    bim_scan_cmake_link_scope_private_only("${BIM_ARCH_CHECK_ROOT}/document/CMakeLists.txt" "${_r22_restricted_link_targets}" "R22-document-lifecycle-link-scope")
    bim_scan_files_for_tokens_ignoring_comments("${_document_lifecycle_public_headers}" "${_r22_public_tokens}" "R22-document-lifecycle-public-leak")
    bim_scan_files_for_result_code_enum_tokens("${_document_lifecycle_public_headers}" "${_r22_result_code_tokens}" "R22-document-result-code-extended" ${_r22_exempt_result_codes})
endif()

# ------------------------------------------------------------------------------
# Helper (P1-T005, R23): include allow-list. Comments are stripped first
# (bim_strip_cpp_comments); every `#include <x>` / `#include "x"` in the
# remaining code must name either a standard-library header (no '/' and no '.'
# in the name, e.g. <cmath>, <cstdint>) or a header whose path starts with one
# of the allowed prefixes. Anything else is a violation.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_include_allow_list files allowed_prefixes rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code)
        string(REGEX MATCHALL "#[ \t]*include[ \t]*[<\"][^>\"\n]+[>\"]" _includes "${_code}")
        foreach(_inc IN LISTS _includes)
            string(REGEX REPLACE "^#[ \t]*include[ \t]*[<\"]([^>\"\n]+)[>\"]$" "\\1" _hdr "${_inc}")
            set(_ok FALSE)
            if(NOT _hdr MATCHES "[/.]")
                set(_ok TRUE)
            endif()
            foreach(_pfx IN LISTS allowed_prefixes)
                string(FIND "${_hdr}" "${_pfx}" _pos)
                if(_pos EQUAL 0)
                    set(_ok TRUE)
                endif()
            endforeach()
            if(NOT _ok)
                list(APPEND BIM_VIOLATIONS "[${rule_id}] include '${_hdr}' is not a standard-library header or an allowed bim/ header in ${f}")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T005, R23): link allow-list for CMakeLists.txt files. Same call
# parsing as bim_scan_cmake_link_scope_private_only(): in the NON-COMMENT text
# every target_link_libraries( ... ) call is split into whitespace-separated
# arguments; the first is the target. Every later argument that is not a PUBLIC /
# PRIVATE / INTERFACE keyword must equal (case-insensitive) one of `allowed`;
# any other argument (a first-party target, a vendor library, a generator
# expression) is a violation.
# ------------------------------------------------------------------------------
function(bim_scan_cmake_link_allow_list files allowed rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        string(REGEX REPLACE "#[^\n]*" "" _rest "${_content}")
        set(_more TRUE)
        while(_more)
            string(REGEX MATCH "[Tt][Aa][Rr][Gg][Ee][Tt]_[Ll][Ii][Nn][Kk]_[Ll][Ii][Bb][Rr][Aa][Rr][Ii][Ee][Ss][ \t\r\n]*\\(([^)]*)\\)" _call "${_rest}")
            if(_call STREQUAL "")
                set(_more FALSE)
            else()
                set(_args "${CMAKE_MATCH_1}")
                string(FIND "${_rest}" "${_call}" _call_pos)
                string(LENGTH "${_call}" _call_len)
                math(EXPR _after "${_call_pos} + ${_call_len}")
                string(SUBSTRING "${_rest}" ${_after} -1 _rest)
                string(REGEX REPLACE "[ \t\r\n]+" ";" _arg_list "${_args}")
                set(_first TRUE)
                foreach(_arg IN LISTS _arg_list)
                    if(_arg STREQUAL "")
                        continue()
                    endif()
                    if(_first)
                        set(_first FALSE)
                        continue()
                    endif()
                    if(_arg STREQUAL "PUBLIC" OR _arg STREQUAL "PRIVATE" OR _arg STREQUAL "INTERFACE")
                        continue()
                    endif()
                    string(TOLOWER "${_arg}" _arg_lower)
                    set(_allowed_hit FALSE)
                    foreach(_a IN LISTS allowed)
                        string(TOLOWER "${_a}" _a_lower)
                        if(_arg_lower STREQUAL _a_lower)
                            set(_allowed_hit TRUE)
                        endif()
                    endforeach()
                    if(NOT _allowed_hit)
                        list(APPEND BIM_VIOLATIONS "[${rule_id}] link argument '${_arg}' is not in the allow-list in ${f}")
                    endif()
                endforeach()
            endif()
        endwhile()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T006, R25): direct Document mutation. In real code (comments
# stripped first) none of the Document mutation entry points -
# AddLevel, AddStraightWall, UpdateLevelElevation, UpdateStraightWall,
# DeleteElement and (P1-VS2-T003) AddDoor, AddWindow, UpdateDoor, UpdateWindow -
# may be reached from the files given. Three shapes are
# reported: (1) a member call through `.` or `->`; (2) a `Document::<name>`
# qualification (a call or a pointer-to-member); (3) the eight names that are
# unique to Document (AddLevel, AddStraightWall, UpdateLevelElevation,
# UpdateStraightWall, AddDoor, AddWindow, UpdateDoor, UpdateWindow) as
# stand-alone identifiers anywhere, which also rejects a
# using-declaration or an unqualified call. The name DeleteElement alone is NOT
# rejected as a stand-alone identifier, because bim::commands::DeleteElement is
# the approved delete command; it is rejected in shapes (1) and (2) only.
# Whitespace and newlines are allowed around `.`, `->`, `::` and before `(`.
# ------------------------------------------------------------------------------
function(bim_scan_files_for_document_mutation_calls files rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        bim_strip_cpp_comments("${_content}" _code)
        set(_names "AddLevel|AddStraightWall|UpdateLevelElevation|UpdateStraightWall|AddDoor|AddWindow|UpdateDoor|UpdateWindow|DeleteElement")
        string(REGEX MATCH "(\\.|->)[ \t\r\n]*(${_names})[^A-Za-z0-9_]" _member "${_code}")
        if(NOT _member STREQUAL "")
            list(APPEND BIM_VIOLATIONS "[${rule_id}] direct Document mutation through a member access (${_member}) in ${f}")
        endif()
        string(REGEX MATCH "Document[ \t\r\n]*::[ \t\r\n]*(${_names})[^A-Za-z0-9_]" _qualified "${_code}")
        if(NOT _qualified STREQUAL "")
            list(APPEND BIM_VIOLATIONS "[${rule_id}] direct Document mutation through a Document:: qualification (${_qualified}) in ${f}")
        endif()
        set(_code_padded " ${_code} ")
        foreach(_id AddLevel AddStraightWall UpdateLevelElevation UpdateStraightWall AddDoor AddWindow UpdateDoor UpdateWindow)
            string(REGEX MATCH "[^A-Za-z0-9_]${_id}[^A-Za-z0-9_]" _bare "${_code_padded}")
            if(NOT _bare STREQUAL "")
                list(APPEND BIM_VIOLATIONS "[${rule_id}] Document mutation entry point '${_id}' named in ${f}")
            endif()
        endforeach()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# Helper (P1-T006, R26): exact link set of one named target. In the NON-COMMENT
# text of each CMake file, every target_link_libraries( ... ) call whose first
# argument equals `target` (case-insensitive) is split into arguments (same
# parser as bim_scan_cmake_link_allow_list). Every argument that is not a
# PUBLIC / PRIVATE / INTERFACE keyword must equal one of `allowed`; and every
# member of `allowed` must appear at least once across the calls for the target.
# A file that has no such call at all is itself a violation. Calls for other
# targets (for example the Qt executable) are not inspected.
# ------------------------------------------------------------------------------
function(bim_scan_cmake_target_link_exact files target allowed rule_id)
    foreach(f IN LISTS files)
        if(NOT EXISTS "${f}")
            continue()
        endif()
        file(READ "${f}" _content)
        string(REGEX REPLACE "#[^\n]*" "" _rest "${_content}")
        string(TOLOWER "${target}" _target_lower)
        set(_seen "")
        set(_calls 0)
        set(_more TRUE)
        while(_more)
            string(REGEX MATCH "[Tt][Aa][Rr][Gg][Ee][Tt]_[Ll][Ii][Nn][Kk]_[Ll][Ii][Bb][Rr][Aa][Rr][Ii][Ee][Ss][ \t\r\n]*\\(([^)]*)\\)" _call "${_rest}")
            if(_call STREQUAL "")
                set(_more FALSE)
            else()
                set(_args "${CMAKE_MATCH_1}")
                string(FIND "${_rest}" "${_call}" _call_pos)
                string(LENGTH "${_call}" _call_len)
                math(EXPR _after "${_call_pos} + ${_call_len}")
                string(SUBSTRING "${_rest}" ${_after} -1 _rest)
                string(REGEX REPLACE "[ \t\r\n]+" ";" _arg_list "${_args}")
                set(_first TRUE)
                set(_is_target FALSE)
                foreach(_arg IN LISTS _arg_list)
                    if(_arg STREQUAL "")
                        continue()
                    endif()
                    if(_first)
                        set(_first FALSE)
                        string(TOLOWER "${_arg}" _arg_lower)
                        if(_arg_lower STREQUAL _target_lower)
                            set(_is_target TRUE)
                            math(EXPR _calls "${_calls} + 1")
                        endif()
                        continue()
                    endif()
                    if(NOT _is_target)
                        continue()
                    endif()
                    if(_arg STREQUAL "PUBLIC" OR _arg STREQUAL "PRIVATE" OR _arg STREQUAL "INTERFACE")
                        continue()
                    endif()
                    string(TOLOWER "${_arg}" _arg_lower)
                    set(_allowed_hit FALSE)
                    foreach(_a IN LISTS allowed)
                        string(TOLOWER "${_a}" _a_lower)
                        if(_arg_lower STREQUAL _a_lower)
                            set(_allowed_hit TRUE)
                            list(APPEND _seen "${_a_lower}")
                        endif()
                    endforeach()
                    if(NOT _allowed_hit)
                        list(APPEND BIM_VIOLATIONS "[${rule_id}] target ${target} links '${_arg}', which is not one of its allowed direct dependencies in ${f}")
                    endif()
                endforeach()
            endif()
        endwhile()
        if(_calls EQUAL 0)
            list(APPEND BIM_VIOLATIONS "[${rule_id}] no target_link_libraries() call for target ${target} in ${f}")
        else()
            foreach(_a IN LISTS allowed)
                string(TOLOWER "${_a}" _a_lower)
                list(FIND _seen "${_a_lower}" _idx)
                if(_idx EQUAL -1)
                    list(APPEND BIM_VIOLATIONS "[${rule_id}] target ${target} does not link its required direct dependency ${_a} in ${f}")
                endif()
            endforeach()
        endif()
    endforeach()
    set(BIM_VIOLATIONS "${BIM_VIOLATIONS}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------------------------
# R23 - bim::presentation is a pure bridge (PRESENTATION_BRIDGE_BOUNDARY,
# P1-T005). Under <root>/presentation/**: (1) include allow-list, (2) forbidden
# vocabulary, (3) target_link_libraries() allow-list of bim::geometry_api and
# bim::viewport plus a vendor-package scan of the CMake file. See this file's own
# P1-T005 ADDITION NOTE. Selectable alone via
# BIM_ARCH_CHECK_RULE=PRESENTATION_BRIDGE_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "PRESENTATION_BRIDGE_BOUNDARY")
    file(GLOB_RECURSE _presentation_code_files
        "${BIM_ARCH_CHECK_ROOT}/presentation/*.h"
        "${BIM_ARCH_CHECK_ROOT}/presentation/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/presentation/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/presentation/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/presentation/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/presentation/*.cc"
    )
    set(_r23_include_prefixes "bim/geometry_api/" "bim/viewport/" "bim/presentation/")
    set(_r23_tokens
        # first-party layers a bridge must not know
        "bim/document/" "bim::document" "bim_document"
        "bim/model/" "bim::model" "bim_model"
        "bim/commands/" "bim::commands" "bim_commands"
        "bim/query/" "bim::query" "bim_query"
        "bim/transactions/" "bim::transactions" "bim_transactions"
        "bim/persistence/" "bim::persistence" "bim_persistence"
        "dependency_graph" "geometry_occt"
        "bim/viewport_bgfx/" "bim::viewport_bgfx" "bim_viewport_bgfx"
        # OpenCASCADE
        "opencascade" "BRepMesh" "TopoDS" "gp_Pnt" "Standard_"
        # Qt (R9's vocabulary)
        "<Qt" "Qt::" "QObject" "QWidget" "QString" "QApplication" "QGuiApplication"
        "QCoreApplication" "QWindow" "QMainWindow" "QTimer" "Q_OBJECT"
        # bgfx and Direct3D / Windows native
        "bgfx" "d3d" "dxgi" "windows.h" "<wrl" "HWND"
        # SQLite
        "sqlite"
        # ODA Drawings (R16's vocabulary)
        "OdDb" "OdGe" "OdGi" "OdRx" "OdString" "OdError" "OdAnsiString"
        "odInitialize" "odUninitialize" "TD_Db" "TD_Ge" "TD_Gi" "TD_Root"
        # IfcOpenShell
        "IfcOpenShell" "IfcParse" "IfcUtil" "Ifc4::" "<ifcparse/" "<ifcgeom/"
        "bim/ifc/" "bim::ifc" "bim_ifc" "bim/dwg/" "bim::dwg" "bim_dwg"
    )
    set(_r23_cmake_tokens
        "Qt5" "Qt6" "bgfx" "OpenCASCADE" "IfcOpenShell" "SQLite" "sqlite"
    )
    set(_r23_allowed_links "bim::geometry_api" "bim_geometry_api" "bim::viewport" "bim_viewport")
    bim_scan_files_for_include_allow_list("${_presentation_code_files}" "${_r23_include_prefixes}" "R23-presentation-include-allow-list")
    bim_scan_files_for_tokens_ignoring_comments("${_presentation_code_files}" "${_r23_tokens}" "R23-presentation-bridge-boundary")
    bim_scan_cmake_link_allow_list("${BIM_ARCH_CHECK_ROOT}/presentation/CMakeLists.txt" "${_r23_allowed_links}" "R23-presentation-link-allow-list")
    bim_scan_cmake_files_for_tokens_ignoring_comments("${BIM_ARCH_CHECK_ROOT}/presentation/CMakeLists.txt" "${_r23_cmake_tokens}" "R23-presentation-cmake-coupling")
endif()

# ------------------------------------------------------------------------------
# R24 - the viewport module never depends upward (VIEWPORT_UPSTREAM_ISOLATION,
# P1-T005). Every first-party source/header under <root>/viewport/** (recursive,
# bgfx adapter included) and the non-comment text of every CMake file there is
# free of the presentation, geometry_api, geometry_occt, document and model
# include paths, namespaces and target names. See this file's own P1-T005
# ADDITION NOTE. Selectable alone via
# BIM_ARCH_CHECK_RULE=VIEWPORT_UPSTREAM_ISOLATION.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "VIEWPORT_UPSTREAM_ISOLATION")
    file(GLOB_RECURSE _viewport_upstream_code_files
        "${BIM_ARCH_CHECK_ROOT}/viewport/*.h"
        "${BIM_ARCH_CHECK_ROOT}/viewport/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/viewport/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/viewport/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/viewport/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/viewport/*.cc"
    )
    file(GLOB_RECURSE _viewport_upstream_cmake_files
        "${BIM_ARCH_CHECK_ROOT}/viewport/CMakeLists.txt"
        "${BIM_ARCH_CHECK_ROOT}/viewport/*/CMakeLists.txt"
        "${BIM_ARCH_CHECK_ROOT}/viewport/*.cmake"
    )
    set(_r24_tokens
        "bim/presentation/" "bim::presentation" "bim_presentation"
        "bim/geometry_api/" "bim::geometry_api" "bim_geometry_api"
        "bim/geometry_occt/" "bim::geometry_occt" "bim_geometry_occt"
        "bim/document/" "bim::document" "bim_document"
        "bim/model/" "bim::model" "bim_model"
    )
    bim_scan_files_for_tokens_ignoring_comments("${_viewport_upstream_code_files}" "${_r24_tokens}" "R24-viewport-upstream-isolation")
    bim_scan_cmake_files_for_tokens_ignoring_comments("${_viewport_upstream_cmake_files}" "${_r24_tokens}" "R24-viewport-upstream-cmake-coupling")
endif()

# ------------------------------------------------------------------------------
# R25 - the desktop mutates the Document only through bim::commands
# (DESKTOP_VS1_COMMAND_BOUNDARY, P1-T006). Under <root>/desktop/** (headers and
# sources) no real code reaches Document::AddLevel / AddStraightWall /
# UpdateLevelElevation / UpdateStraightWall / AddDoor / AddWindow / UpdateDoor /
# UpdateWindow / DeleteElement. See this file's own P1-T006 and P1-VS2-T003
# ADDITION NOTEs. Selectable alone via
# BIM_ARCH_CHECK_RULE=DESKTOP_VS1_COMMAND_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "DESKTOP_VS1_COMMAND_BOUNDARY")
    file(GLOB_RECURSE _desktop_vs1_code_files
        "${BIM_ARCH_CHECK_ROOT}/desktop/*.h"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*.hpp"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*.hh"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*.hxx"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*.cpp"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*.cc"
    )
    bim_scan_files_for_document_mutation_calls("${_desktop_vs1_code_files}" "R25-desktop-vs1-command-boundary")
endif()

# ------------------------------------------------------------------------------
# R26 - the Qt-free VS1 workflow keeps a closed dependency set
# (DESKTOP_VS1_DEPENDENCY_BOUNDARY, P1-T006). (1) In <root>/desktop/CMakeLists.txt
# the target_link_libraries() calls for bim_desktop_vs1_workflow name exactly
# bim::commands, bim::query, bim::document and bim::presentation; (2) the
# workflow's own files (**/vs1_workflow.*) include only standard-library or
# bim/commands|query|document|presentation|model|geometry_api|viewport|desktop
# headers; (3) they carry no transactions, persistence, dependency-graph,
# geometry_occt, viewport_bgfx, OpenCASCADE, Qt, bgfx, Direct3D / Windows,
# SQLite, ODA or IfcOpenShell vocabulary. Selectable alone via
# BIM_ARCH_CHECK_RULE=DESKTOP_VS1_DEPENDENCY_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "DESKTOP_VS1_DEPENDENCY_BOUNDARY")
    file(GLOB_RECURSE _desktop_vs1_workflow_files
        "${BIM_ARCH_CHECK_ROOT}/desktop/*vs1_workflow.h"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*vs1_workflow.hpp"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*vs1_workflow.hh"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*vs1_workflow.hxx"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*vs1_workflow.cpp"
        "${BIM_ARCH_CHECK_ROOT}/desktop/*vs1_workflow.cc"
    )
    set(_r26_allowed_links "bim::commands" "bim::query" "bim::document" "bim::presentation")
    set(_r26_include_prefixes
        "bim/commands/" "bim/query/" "bim/document/" "bim/presentation/"
        "bim/model/" "bim/geometry_api/" "bim/viewport/" "bim/desktop/"
    )
    set(_r26_tokens
        "bim/transactions/" "bim::transactions" "bim_transactions"
        "bim/persistence/" "bim::persistence" "bim_persistence"
        "dependency_graph"
        "geometry_occt" "viewport_bgfx"
        "opencascade" "BRepMesh" "TopoDS" "gp_Pnt" "Standard_"
        "<Qt" "Qt::" "QObject" "QWidget" "QString" "QApplication" "QGuiApplication"
        "QCoreApplication" "QWindow" "QMainWindow" "QTimer" "Q_OBJECT"
        "bgfx" "d3d" "dxgi" "windows.h" "<wrl" "HWND"
        "sqlite"
        "OdDb" "OdGe" "OdGi" "OdRx" "OdString" "OdError" "OdAnsiString"
        "odInitialize" "odUninitialize" "TD_Db" "TD_Ge" "TD_Gi" "TD_Root"
        "IfcOpenShell" "IfcParse" "IfcUtil" "Ifc4::" "<ifcparse/" "<ifcgeom/"
        "bim/ifc/" "bim::ifc" "bim_ifc" "bim/dwg/" "bim::dwg" "bim_dwg"
    )
    if(EXISTS "${BIM_ARCH_CHECK_ROOT}/desktop/CMakeLists.txt")
        bim_scan_cmake_target_link_exact("${BIM_ARCH_CHECK_ROOT}/desktop/CMakeLists.txt" "bim_desktop_vs1_workflow" "${_r26_allowed_links}" "R26-desktop-vs1-link-set")
    endif()
    bim_scan_files_for_include_allow_list("${_desktop_vs1_workflow_files}" "${_r26_include_prefixes}" "R26-desktop-vs1-include-allow-list")
    bim_scan_files_for_tokens_ignoring_comments("${_desktop_vs1_workflow_files}" "${_r26_tokens}" "R26-desktop-vs1-dependency-boundary")
endif()

# ------------------------------------------------------------------------------
# R27 - the production wall-face resolver is not the P0-T008 spike
# (PRODUCTION_WALL_FACE_RESOLUTION_BOUNDARY, P1-T006). Under <root>/model/**,
# the production resolver files (**/wall_face_reference_resolver.*): (1) include
# only standard-library or bim/geometry_api/ and bim/model/ headers; (2) name no
# P0-T008 spike identity (FeatureOwnerId, FaceRole, PersistentFaceReference,
# FeatureFrame, the spike resolver entry points or headers), no kernel node id,
# and no document, commands, query, transactions, persistence, dependency-graph,
# geometry_occt, OpenCASCADE, viewport, Qt, bgfx, Direct3D / Windows or SQLite
# vocabulary. Selectable alone via
# BIM_ARCH_CHECK_RULE=PRODUCTION_WALL_FACE_RESOLUTION_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "PRODUCTION_WALL_FACE_RESOLUTION_BOUNDARY")
    file(GLOB_RECURSE _wall_face_resolver_files
        "${BIM_ARCH_CHECK_ROOT}/model/*wall_face_reference_resolver.h"
        "${BIM_ARCH_CHECK_ROOT}/model/*wall_face_reference_resolver.hpp"
        "${BIM_ARCH_CHECK_ROOT}/model/*wall_face_reference_resolver.hh"
        "${BIM_ARCH_CHECK_ROOT}/model/*wall_face_reference_resolver.hxx"
        "${BIM_ARCH_CHECK_ROOT}/model/*wall_face_reference_resolver.cpp"
        "${BIM_ARCH_CHECK_ROOT}/model/*wall_face_reference_resolver.cc"
    )
    set(_r27_include_prefixes "bim/geometry_api/" "bim/model/")
    set(_r27_tokens
        # P0-T008 spike headers / entry points (the production file name
        # wall_face_reference_resolver does not contain these paths)
        "bim/model/persistent_face_reference" "bim/model/face_reference_resolver"
        "ResolveFaceReference"
        # kernel node ids
        "NodeId" "node_id"
        # first-party layers the resolver must not know
        "bim/document/" "bim::document" "bim_document"
        "bim/commands/" "bim::commands" "bim_commands"
        "bim/query/" "bim::query" "bim_query"
        "bim/transactions/" "bim::transactions" "bim_transactions"
        "bim/persistence/" "bim::persistence" "bim_persistence"
        "bim/viewport" "bim::viewport" "bim_viewport"
        "dependency_graph" "geometry_occt"
        "opencascade" "BRepMesh" "TopoDS" "gp_Pnt" "Standard_"
        "<Qt" "Qt::" "QObject" "QString"
        "bgfx" "d3d" "dxgi" "windows.h" "HWND"
        "sqlite"
    )
    set(_r27_identifiers
        "FeatureOwnerId" "FaceRole" "PersistentFaceReference" "FeatureFrame"
    )
    bim_scan_files_for_include_allow_list("${_wall_face_resolver_files}" "${_r27_include_prefixes}" "R27-wall-face-resolution-include-allow-list")
    bim_scan_files_for_tokens_ignoring_comments("${_wall_face_resolver_files}" "${_r27_tokens}" "R27-wall-face-resolution-boundary")
    bim_scan_files_for_exact_identifiers_ignoring_comments("${_wall_face_resolver_files}" "${_r27_identifiers}" "R27-wall-face-resolution-p0t008-identity")
endif()

# ------------------------------------------------------------------------------
# R28 - the hosted-element model domain stays pure model vocabulary
# (HOSTED_MODEL_DOMAIN_BOUNDARY, P1-VS2-T001). Under <root>/model/**, the files
# *door.*, *window.*, *opening_face_reference.*, *hosted_element.* and
# *validation.*: (1) include only standard-library or bim/model/ headers;
# (2) name no P0-T008 spike header, and no document, dependency_graph, commands,
# query, transactions, persistence, geometry_occt, OpenCASCADE, viewport,
# desktop, Qt, bgfx, Direct3D / Windows, SQLite, ODA or IfcOpenShell vocabulary;
# (3) use none of the identifiers FeatureOwnerId, FaceRole,
# PersistentFaceReference, FeatureFrame, NodeId and Document. Selectable alone
# via BIM_ARCH_CHECK_RULE=HOSTED_MODEL_DOMAIN_BOUNDARY.
# ------------------------------------------------------------------------------
if(BIM_ARCH_CHECK_RULE STREQUAL "ALL" OR BIM_ARCH_CHECK_RULE STREQUAL "HOSTED_MODEL_DOMAIN_BOUNDARY")
    set(_r28_files "")
    foreach(_r28_stem door window opening_face_reference hosted_element validation)
        foreach(_r28_ext h hpp hh hxx cpp cc)
            file(GLOB_RECURSE _r28_found "${BIM_ARCH_CHECK_ROOT}/model/*${_r28_stem}.${_r28_ext}")
            list(APPEND _r28_files ${_r28_found})
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES _r28_files)
    set(_r28_include_prefixes "bim/model/")
    set(_r28_tokens
        # P0-T008 spike headers / entry points
        "bim/model/persistent_face_reference" "bim/model/face_reference_resolver"
        "ResolveFaceReference"
        # first-party layers the hosted model domain must not know
        "bim/document/" "bim::document" "bim_document"
        "bim/commands/" "bim::commands" "bim_commands"
        "bim/query/" "bim::query" "bim_query"
        "bim/transactions/" "bim::transactions" "bim_transactions"
        "bim/persistence/" "bim::persistence" "bim_persistence"
        "bim/viewport" "bim::viewport" "bim_viewport" "viewport_bgfx"
        "bim/desktop/" "bim::desktop" "bim_desktop"
        "dependency_graph" "geometry_occt"
        # kernel and third-party vocabulary
        "opencascade" "BRepMesh" "TopoDS" "gp_Pnt" "Standard_"
        "<Qt" "Qt::" "QObject" "QString"
        "bgfx" "d3d" "dxgi" "windows.h" "HWND"
        "sqlite"
        "OdDb" "OdGe" "OdGi" "OdRx" "OdString" "OdError" "OdAnsiString"
        "odInitialize" "odUninitialize" "TD_Db" "TD_Ge" "TD_Gi" "TD_Root"
        "IfcOpenShell" "IfcParse" "IfcUtil" "Ifc4::" "<ifcparse/" "<ifcgeom/"
    )
    set(_r28_identifiers
        "FeatureOwnerId" "FaceRole" "PersistentFaceReference" "FeatureFrame"
        "NodeId" "Document"
    )
    bim_scan_files_for_include_allow_list("${_r28_files}" "${_r28_include_prefixes}" "R28-hosted-model-include-allow-list")
    bim_scan_files_for_tokens_ignoring_comments("${_r28_files}" "${_r28_tokens}" "R28-hosted-model-domain-boundary")
    bim_scan_files_for_exact_identifiers_ignoring_comments("${_r28_files}" "${_r28_identifiers}" "R28-hosted-model-p0t008-and-document-identity")
endif()

# ------------------------------------------------------------------------------
# Verdict
# ------------------------------------------------------------------------------
list(LENGTH BIM_VIOLATIONS _violation_count)
if(_violation_count GREATER 0)
    message("architecture_checker.cmake: ${_violation_count} violation(s) found under '${BIM_ARCH_CHECK_ROOT}' (rule=${BIM_ARCH_CHECK_RULE}):")
    foreach(v IN LISTS BIM_VIOLATIONS)
        message("  - ${v}")
    endforeach()
    message(FATAL_ERROR "ARCHITECTURE CHECK FAILED")
endif()

message("architecture_checker.cmake: scanned root '${BIM_ARCH_CHECK_ROOT}' (rule=${BIM_ARCH_CHECK_RULE}), 0 violations.")
message("ARCHITECTURE CHECK PASSED")
