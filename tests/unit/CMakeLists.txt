add_executable(unit_foundation_smoke
    unit_foundation_smoke.cpp
)
target_link_libraries(unit_foundation_smoke
    PRIVATE
        bim::foundation
        Catch2::Catch2WithMain
)
target_compile_features(unit_foundation_smoke PRIVATE cxx_std_20)
bim_apply_warnings(unit_foundation_smoke)
add_test(NAME unit_foundation_smoke COMMAND unit_foundation_smoke)

add_executable(unit_model_links_foundation
    unit_model_links_foundation.cpp
)
target_link_libraries(unit_model_links_foundation
    PRIVATE
        bim::model
        bim::foundation
        Catch2::Catch2WithMain
)
target_compile_features(unit_model_links_foundation PRIVATE cxx_std_20)
bim_apply_warnings(unit_model_links_foundation)
add_test(NAME unit_model_links_foundation COMMAND unit_model_links_foundation)

# unit_model_face_reference_resolver - P0-T008 Topological Reference Spike
# (Implementation Brief BIM-TASK-P0-T008-CLAUDE v1.0). Links bim::model and
# bim::geometry_api only, deliberately never bim::geometry_occt - a
# successful build of this target is itself mechanical proof that
# ResolveFaceReference() and every type it depends on need no OCCT symbol.
# Every FaceObservation this file exercises is hand-constructed data, never
# produced by a real kernel solid (the real-kernel proof corpus lives under
# tests/integration/ instead) - this is where the mandatory model-level,
# kernel-free enumeration-order-independence test lives, along with corpus
# cases F (split face -> Ambiguous) and H (invalid owner / invalid
# reference).
add_executable(unit_model_face_reference_resolver
    unit_model_face_reference_resolver.cpp
)
target_link_libraries(unit_model_face_reference_resolver
    PRIVATE
        bim::model
        bim::geometry_api
        Catch2::Catch2WithMain
)
target_compile_features(unit_model_face_reference_resolver PRIVATE cxx_std_20)
bim_apply_warnings(unit_model_face_reference_resolver)
add_test(NAME unit_model_face_reference_resolver COMMAND unit_model_face_reference_resolver)

# unit_geometry_api_contract - P0-T002 Phase C-M (Implementation Brief
# section 23; Amendment 01 AA-C08: "must link ONLY bim::geometry_api" - this
# target deliberately does NOT link bim::geometry_occt, so a successful
# build of this target is itself mechanical proof that the public
# geometry_api surface exercised here needs no OCCT symbol).
add_executable(unit_geometry_api_contract
    unit_geometry_api_contract.cpp
)
target_link_libraries(unit_geometry_api_contract
    PRIVATE
        bim::geometry_api
        Catch2::Catch2WithMain
)
target_compile_features(unit_geometry_api_contract PRIVATE cxx_std_20)
bim_apply_warnings(unit_geometry_api_contract)
add_test(NAME unit_geometry_api_contract COMMAND unit_geometry_api_contract)

# --- P0-T003 Desktop + Viewport Spike (Implementation Brief
# BIM-TASK-P0-T003-CLAUDE v1.0 section 24) - the neutral bim::viewport
# contract's unit tests. Each links ONLY bim::viewport (never
# bim::viewport_bgfx) - a successful build of these targets is itself
# mechanical proof that bim::viewport needs no bgfx/Qt/D3D symbol, mirroring
# unit_geometry_api_contract's "link only the neutral layer" pattern above.

add_executable(unit_viewport_mesh_contract
    unit_viewport_mesh_contract.cpp
)
target_link_libraries(unit_viewport_mesh_contract
    PRIVATE
        bim::viewport
        Catch2::Catch2WithMain
)
target_compile_features(unit_viewport_mesh_contract PRIVATE cxx_std_20)
bim_apply_warnings(unit_viewport_mesh_contract)
add_test(NAME unit_viewport_mesh_contract COMMAND unit_viewport_mesh_contract)

add_executable(unit_viewport_camera
    unit_viewport_camera.cpp
)
target_link_libraries(unit_viewport_camera
    PRIVATE
        bim::viewport
        Catch2::Catch2WithMain
)
target_compile_features(unit_viewport_camera PRIVATE cxx_std_20)
bim_apply_warnings(unit_viewport_camera)
add_test(NAME unit_viewport_camera COMMAND unit_viewport_camera)

add_executable(unit_viewport_ray
    unit_viewport_ray.cpp
)
target_link_libraries(unit_viewport_ray
    PRIVATE
        bim::viewport
        Catch2::Catch2WithMain
)
target_compile_features(unit_viewport_ray PRIVATE cxx_std_20)
bim_apply_warnings(unit_viewport_ray)
add_test(NAME unit_viewport_ray COMMAND unit_viewport_ray)

add_executable(unit_viewport_lifecycle
    unit_viewport_lifecycle.cpp
)
target_link_libraries(unit_viewport_lifecycle
    PRIVATE
        bim::viewport
        Catch2::Catch2WithMain
)
target_compile_features(unit_viewport_lifecycle PRIVATE cxx_std_20)
bim_apply_warnings(unit_viewport_lifecycle)
add_test(NAME unit_viewport_lifecycle COMMAND unit_viewport_lifecycle)

# unit_transactions_journal_contract - P0-T004 Phase B (Implementation
# Brief BIM-TASK-P0-T004-CLAUDE v1.0 section 16 / Architecture Gate
# BIM-AG-P0-T004 v1.0 section 5). Links ONLY bim::transactions (never
# bim::persistence) - a successful build is itself mechanical proof the
# neutral journal contract needs no persistence/SQLite symbol.
add_executable(unit_transactions_journal_contract
    unit_transactions_journal_contract.cpp
)
target_link_libraries(unit_transactions_journal_contract
    PRIVATE
        bim::transactions
        Catch2::Catch2WithMain
)
target_compile_features(unit_transactions_journal_contract PRIVATE cxx_std_20)
bim_apply_warnings(unit_transactions_journal_contract)
add_test(NAME unit_transactions_journal_contract COMMAND unit_transactions_journal_contract)

# --- P0-T005 IFC Spike (Implementation Brief BIM-TASK-P0-T005-CLAUDE v1.0
# section 9 / Execution Packet v1.1 section 9's "unit_ifc_probe_contract").
# Links bim::ifc, which is only defined when BIM_ENABLE_IFC is ON (root
# CMakeLists.txt) - see src/interop/ifc/CMakeLists.txt's own comment on why
# this module, unlike every other one here, is not always available.
if(BIM_ENABLE_IFC)
    add_executable(unit_ifc_probe_contract
        unit_ifc_probe_contract.cpp
    )
    target_link_libraries(unit_ifc_probe_contract
        PRIVATE
            bim::ifc
            Catch2::Catch2WithMain
    )
    target_compile_features(unit_ifc_probe_contract PRIVATE cxx_std_20)
    bim_apply_warnings(unit_ifc_probe_contract)
    add_test(NAME unit_ifc_probe_contract COMMAND unit_ifc_probe_contract)
endif()

# --- P0-T006 DWG / ODA Evaluation (Execution Packet BIM-AA-P0-T006 v1.0
# sections 6, 10; AA CP2B-H3 clarification's "unit_dwg_probe_contract").
# Links bim::dwg, which is only defined when BIM_ENABLE_DWG is ON (root
# CMakeLists.txt) - see src/interop/dwg/CMakeLists.txt's own comment on why
# this module, like bim::ifc above, is not always available.
if(BIM_ENABLE_DWG)
    add_executable(unit_dwg_probe_contract
        unit_dwg_probe_contract.cpp
    )
    target_link_libraries(unit_dwg_probe_contract
        PRIVATE
            bim::dwg
            Catch2::Catch2WithMain
    )
    target_compile_features(unit_dwg_probe_contract PRIVATE cxx_std_20)
    bim_apply_warnings(unit_dwg_probe_contract)
    add_test(NAME unit_dwg_probe_contract COMMAND unit_dwg_probe_contract)

    # [CP3-H4 minimum-delta correction] Stage the AA-authorized 21-module
    # controlled Phase-0 sufficient ODA runtime set beside this executable's
    # own build output. bim_dwg is STATIC, so the Windows loader resolves
    # these PE modules from the executable's own runtime directory, not
    # from beside a static archive (AA CP3-H4 section 9). The file list is
    # resolved/validated once in src/interop/dwg/CMakeLists.txt and
    # published via a GLOBAL PROPERTY, read back here rather than
    # rediscovered - one place names the 21 filenames. No wildcard/glob
    # copy; only this one DWG executable in this file receives it.
    get_property(_bim_p0_t006_dwg_runtime_files GLOBAL PROPERTY BIM_P0_T006_DWG_RUNTIME_FILES)
    add_custom_command(TARGET unit_dwg_probe_contract POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${_bim_p0_t006_dwg_runtime_files}
            "$<TARGET_FILE_DIR:unit_dwg_probe_contract>"
        COMMENT "Staging the AA CP3-H4 controlled 21-module ODA runtime set beside unit_dwg_probe_contract"
        VERBATIM
    )
endif()

# unit_dependency_graph - P0-T009 Dependency Graph Spike (Architecture Gate
# BIM-AG-P0-T009 v1.0; Implementation Brief P0-T009-IB v1.0; Implementation
# Authorization BIM-AUTH-P0-T009 v1.0). Links ONLY bim::dependency_graph and
# bim::foundation (Architecture Gate section 17: bim_dependency_graph ->
# bim::foundation only) - a successful build of this target is itself
# mechanical proof the dependency-graph public surface needs no
# model/geometry/transactions/persistence/interop/desktop/viewport symbol.
# Fine-grained per-operation coverage; the named mandatory proof corpus
# (A-H) lives in
# tests/integration/integration_p0_t009_dependency_graph_spike.cpp.
add_executable(unit_dependency_graph
    unit_dependency_graph.cpp
)
target_link_libraries(unit_dependency_graph
    PRIVATE
        bim::dependency_graph
        bim::foundation
        Catch2::Catch2WithMain
)
target_compile_features(unit_dependency_graph PRIVATE cxx_std_20)
bim_apply_warnings(unit_dependency_graph)
add_test(NAME unit_dependency_graph COMMAND unit_dependency_graph)

# --- P1-T001 Core BIM Identity & Domain Model (Implementation Brief
# BIM-TASK-P1-T001-CLAUDE v1.0 section 16). Each target links ONLY bim::model
# (never bim::geometry_occt, never bim::dependency_graph): the ElementId,
# Level, StraightWall and wall-face-reference contracts are pure,
# standard-library-only value logic, and a successful build of these targets
# is itself mechanical proof they need no kernel, graph, persistence or UI
# symbol.
add_executable(unit_model_element_id
    unit_model_element_id.cpp
)
target_link_libraries(unit_model_element_id
    PRIVATE
        bim::model
        Catch2::Catch2WithMain
)
target_compile_features(unit_model_element_id PRIVATE cxx_std_20)
bim_apply_warnings(unit_model_element_id)
add_test(NAME unit_model_element_id COMMAND unit_model_element_id)

add_executable(unit_model_domain_validation
    unit_model_domain_validation.cpp
)
target_link_libraries(unit_model_domain_validation
    PRIVATE
        bim::model
        Catch2::Catch2WithMain
)
target_compile_features(unit_model_domain_validation PRIVATE cxx_std_20)
bim_apply_warnings(unit_model_domain_validation)
add_test(NAME unit_model_domain_validation COMMAND unit_model_domain_validation)

add_executable(unit_model_wall_face_reference
    unit_model_wall_face_reference.cpp
)
target_link_libraries(unit_model_wall_face_reference
    PRIVATE
        bim::model
        Catch2::Catch2WithMain
)
target_compile_features(unit_model_wall_face_reference PRIVATE cxx_std_20)
bim_apply_warnings(unit_model_wall_face_reference)
add_test(NAME unit_model_wall_face_reference COMMAND unit_model_wall_face_reference)

# --- P1-T002 Document Runtime & Dependency Recompute (Implementation Brief
# P1-T002-IB section 17). Links ONLY bim::document and Catch2 - deliberately
# never bim::dependency_graph (the document's private runtime machinery is not
# visible to this target, so the whole proof goes through the public document
# API), and never bim::geometry_occt (P1-T002 derives neutral geometry only).
add_executable(unit_document_runtime
    unit_document_runtime.cpp
)
target_link_libraries(unit_document_runtime
    PRIVATE
        bim::document
        Catch2::Catch2WithMain
)
target_compile_features(unit_document_runtime PRIVATE cxx_std_20)
bim_apply_warnings(unit_document_runtime)
add_test(NAME unit_document_runtime COMMAND unit_document_runtime)

# --- P1-T003 Commands & Query Vertical Slice (Implementation Brief P1-T003-IB
# sections 10-11). Links ONLY bim::commands, bim::query and Catch2 - the
# document's private runtime machinery is not visible to this target (and
# bim::dependency_graph, bim::transactions and bim::persistence are deliberately
# not linked), so the whole proof goes through the public command and query
# APIs. This is exactly one new CTest registration.
add_executable(unit_p1_t003_commands_query
    unit_p1_t003_commands_query.cpp
)
target_link_libraries(unit_p1_t003_commands_query
    PRIVATE
        bim::commands
        bim::query
        Catch2::Catch2WithMain
)
target_compile_features(unit_p1_t003_commands_query PRIVATE cxx_std_20)
bim_apply_warnings(unit_p1_t003_commands_query)
add_test(NAME unit_p1_t003_commands_query COMMAND unit_p1_t003_commands_query)

# --- P1-T005 Geometry Tessellation & Viewport Bridge (Implementation Brief
# P1-T005). Links ONLY bim::presentation and Catch2 - the document, model and
# renderer are not visible to this target (and bim::viewport_bgfx is deliberately
# not linked), so the whole proof goes through the public wall-mesh API on
# hand-written neutral extrusion specs. This is exactly one new CTest registration.
add_executable(unit_p1_t005_wall_mesh
    unit_p1_t005_wall_mesh.cpp
)
target_link_libraries(unit_p1_t005_wall_mesh
    PRIVATE
        bim::presentation
        Catch2::Catch2WithMain
)
target_compile_features(unit_p1_t005_wall_mesh PRIVATE cxx_std_20)
bim_apply_warnings(unit_p1_t005_wall_mesh)
add_test(NAME unit_p1_t005_wall_mesh COMMAND unit_p1_t005_wall_mesh)

# --- P1-T006 Desktop VS1 End-to-End Acceptance (Implementation Brief
# P1-T006-IB section 7). Links ONLY bim::model and Catch2 (the neutral
# bim::geometry_api contract arrives transitively) and deliberately never
# bim::geometry_occt: every face observation is hand-constructed analytic data,
# so a successful build of this target is itself mechanical proof that
# ResolveWallFaceReference() needs no kernel symbol. This is exactly one new
# CTest registration.
add_executable(unit_p1_t006_wall_face_reference_resolver
    unit_p1_t006_wall_face_reference_resolver.cpp
)
target_link_libraries(unit_p1_t006_wall_face_reference_resolver
    PRIVATE
        bim::model
        Catch2::Catch2WithMain
)
target_compile_features(unit_p1_t006_wall_face_reference_resolver PRIVATE cxx_std_20)
bim_apply_warnings(unit_p1_t006_wall_face_reference_resolver)
add_test(NAME unit_p1_t006_wall_face_reference_resolver COMMAND unit_p1_t006_wall_face_reference_resolver)

# --- P1-VS2-T001 Hosted Elements Domain Model (Architecture Gate
# BIM-AG-P1-VS2-T001 section 14; Implementation Brief BIM-IB-P1-VS2-T001
# section 14). Links ONLY bim::model and Catch2: Door / Window /
# OpeningFaceReference validation is structural, so this target deliberately
# never links bim::document, bim::dependency_graph, bim::persistence or
# bim::geometry_occt. This is exactly one new CTest registration.
add_executable(unit_p1_vs2_t001_hosted_elements_domain
    unit_p1_vs2_t001_hosted_elements_domain.cpp
)
target_link_libraries(unit_p1_vs2_t001_hosted_elements_domain
    PRIVATE
        bim::model
        Catch2::Catch2WithMain
)
target_compile_features(unit_p1_vs2_t001_hosted_elements_domain PRIVATE cxx_std_20)
bim_apply_warnings(unit_p1_vs2_t001_hosted_elements_domain)
add_test(NAME unit_p1_vs2_t001_hosted_elements_domain COMMAND unit_p1_vs2_t001_hosted_elements_domain)

# --- P1-VS2-T002 Hosted Runtime & Dependency Recompute (Architecture Gate
# BIM-AG-P1-VS2-T002; Implementation Brief BIM-IB-P1-VS2-T002). Public-API unit
# proof of the hosted Door / Window runtime. Links ONLY bim::document and Catch2:
# it deliberately never links bim::dependency_graph, so the private runtime graph
# is provably unreachable from the proof. Exactly one new CTest registration.
add_executable(unit_p1_vs2_t002_hosted_runtime
    unit_p1_vs2_t002_hosted_runtime.cpp
)
target_link_libraries(unit_p1_vs2_t002_hosted_runtime
    PRIVATE
        bim::document
        Catch2::Catch2WithMain
)
target_compile_features(unit_p1_vs2_t002_hosted_runtime PRIVATE cxx_std_20)
bim_apply_warnings(unit_p1_vs2_t002_hosted_runtime)
add_test(NAME unit_p1_vs2_t002_hosted_runtime COMMAND unit_p1_vs2_t002_hosted_runtime)
