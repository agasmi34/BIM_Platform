# bim_desktop_spike - the ONLY target permitted to include Qt headers or
# link Qt (Implementation Brief BIM-TASK-P0-T003-CLAUDE v1.0, section 11;
# mirrors the bim_geometry_occt / bim_viewport_bgfx "sole owner" pattern).
# Widgets only (Phase A fact: qtbase 6.11.1#1 Widgets-only, Qt Quick
# forbidden) - never QtQuick/QtQml/QtQuickWidgets.
#
# This rule is checked mechanically by tools/architecture_checker.cmake
# rule R9/QT_DESKTOP_ONLY, and by the negative fixture
# tests/fixtures/p0_t003_bad_qt_owner (arch_p0_t003_qt_fixture_rejected).
#
# RISK / UNVERIFIED (disclosed per docs/evidence/P0-T003/CLAUDE_HANDOVER.md):
# the exact CMake package/component names exported by vcpkg's qtbase port
# (Qt6::Widgets via find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets),
# as assumed below, is the standard upstream Qt6 CMake shape and should
# match, but was not independently confirmed against the actual installed
# vcpkg qtbase config files in this session - no execution channel).

# ------------------------------------------------------------------------------
# bim_desktop_vs1_workflow - P1-T006 Desktop VS1 End-to-End Acceptance
# (Architecture Gate BIM-AG-P1-T006 section 3; Implementation Brief P1-T006-IB
# section 3). The Qt-free desktop workflow: it owns the live Document and
# coordinates the VS1 operations (create / change / delete through
# bim::commands, committed reads through bim::query, Save / Open through
# bim::document, wall render meshes through bim::presentation).
#
# Its direct target dependencies are exactly bim::commands, bim::query,
# bim::document and bim::presentation. It deliberately does NOT link
# bim::model (model value types arrive only transitively through the approved
# public command / query / document contracts), bim::geometry_api,
# bim::geometry_occt, bim::dependency_graph, bim::transactions,
# bim::persistence, bim::viewport, bim::viewport_bgfx, Qt, bgfx, SQLite, OCCT,
# Direct3D, ODA or IfcOpenShell - checked mechanically by
# tools/architecture_checker.cmake rule R26 (DESKTOP_VS1_DEPENDENCY_BOUNDARY).
# It is defined before the Qt package lookup on purpose: nothing in it needs Qt.
# ------------------------------------------------------------------------------
add_library(bim_desktop_vs1_workflow STATIC
    src/vs1_workflow.cpp
)
add_library(bim::desktop_vs1_workflow ALIAS bim_desktop_vs1_workflow)

target_include_directories(bim_desktop_vs1_workflow
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(bim_desktop_vs1_workflow
    PUBLIC
        bim::commands
        bim::query
        bim::document
        bim::presentation
)

target_compile_features(bim_desktop_vs1_workflow PUBLIC cxx_std_20)

bim_apply_warnings(bim_desktop_vs1_workflow)
bim_apply_sanitizers(bim_desktop_vs1_workflow)

# --- Qt executable (P0-T003 spike target, preserved) ---------------------------

find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)

add_executable(bim_desktop_spike
    src/main.cpp
    src/main_window.cpp
    src/viewport_window.cpp
    src/viewport_bridge.cpp
    src/spike_scene.cpp
    src/evidence_mode.cpp
    src/vs2_acceptance_mode.cpp
)

set_target_properties(bim_desktop_spike PROPERTIES
    AUTOMOC ON
)

# P1-T006: the executable keeps its name and its P0-T003 evidence modes, and
# additionally links the Qt-free VS1 workflow for the normal interactive mode.
#
# P1-VS2-T006: the final executable is the composition boundary that supplies the
# real geometry kernel. bim::presentation (BuildHostedWallMesh) only DECLARES the
# public geometry operations MakeLinearExtrusion / Cut / Tessellate, and the
# workflow target above links no kernel; bim::geometry_occt is therefore linked
# here, PRIVATE to this executable only, so the hosted-aware render path and the
# --vs2-acceptance mode run against the real OpenCASCADE-backed implementation.
# bim::presentation is also named here, ahead of bim::geometry_occt, so that a
# single-pass linker sees the references of the former before the definitions of
# the latter (the same ordering the P1-VS2-T005 integration target uses); it adds
# no new dependency, bim::desktop_vs1_workflow already exposes it.
target_link_libraries(bim_desktop_spike
    PRIVATE
        bim::desktop_vs1_workflow
        bim::viewport
        bim::viewport_bgfx
        bim::presentation
        bim::geometry_occt
        Qt6::Widgets
)

target_compile_features(bim_desktop_spike PRIVATE cxx_std_20)

bim_apply_warnings(bim_desktop_spike)
bim_apply_sanitizers(bim_desktop_spike)

# Shader binaries compiled by src/viewport/bgfx/CMakeLists.txt
# (bim_viewport_bgfx_shaders) land under ${CMAKE_BINARY_DIR}/shaders;
# renderer.cpp's LoadCompiledShader resolves them relative to the running
# executable's working directory, so they are copied next to
# bim_desktop_spike's output on every build.
add_dependencies(bim_desktop_spike bim_viewport_bgfx_shaders)
add_custom_command(TARGET bim_desktop_spike POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_BINARY_DIR}/shaders"
        "$<TARGET_FILE_DIR:bim_desktop_spike>/shaders"
    COMMENT "bim_desktop_spike: staging compiled shader binaries next to the executable"
    VERBATIM
)

# Qt runtime deployment (windeployqt or equivalent, to place Qt6Widgets.dll
# etc. next to the executable) is intentionally NOT wired here - the
# Implementation Brief's build-environment section describes a
# VISUAL_STUDIO_BUNDLED_VCPKG mode where vcpkg's dynamic-triplet Qt DLLs
# are already discoverable via the build's PATH/output layout. If the
# Operator's actual build cannot locate the Qt DLLs at run time, that is a
# real gap to close here (e.g. a windeployqt POST_BUILD step), not
# something this authoring pass could verify without a live build.
