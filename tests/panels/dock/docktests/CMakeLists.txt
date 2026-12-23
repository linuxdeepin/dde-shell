# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# Dock panels unit tests (taskmanager hoverpreviewproxymodel + globals,
# frame dockiteminfo, appruntimeitem windowmanager, tray trayitempositionmanager).
#
# Independent OBJECT library `dock_test_objects` (only for non-Q_OBJECT source)
# to avoid symbol clashes with frame_test_objects / applets_test_objects
# (esp. Q_LOGGING_CATEGORY) and to avoid AUTOMOC moc_*.cpp duplicate-symbol
# conflicts. Q_OBJECT/Q_GADGET production sources are compiled directly into
# their own test executable (same pattern as the existing taskmanager tests),
# because compiling a Q_OBJECT source in both an OBJECT library and a test
# executable that links its objects would produce duplicate moc symbols.
#
# Existing tests/panels/dock/taskmanager tests are untouched.

find_package(GTest REQUIRED)
find_package(Qt${QT_VERSION_MAJOR} ${REQUIRED_QT_VERSION} REQUIRED COMPONENTS
    Core
    Gui
    DBus
    Test
)

include(GoogleTest)

option(DOCK_BUILD_COVERAGE "Enable gcov coverage instrumentation for dock tests" ON)

# Common helper: coverage flags for a target (real sources only, not moc).
function(dock_apply_coverage target)
    if(DOCK_BUILD_COVERAGE)
        target_compile_options(${target} PRIVATE -fprofile-arcs -ftest-coverage -O0 -g)
        target_link_options(${target} PRIVATE -fprofile-arcs -ftest-coverage)
    endif()
endfunction()

# Common helper: expose protected/private members for the test build without
# the `#define private public` hack (which breaks gtest/libstdc++ <sstream>/<any>).
# -fno-access-control is the GCC/Clang-sanctioned way to disable access checks.
function(dock_expose_visibility target)
    target_compile_options(${target} PRIVATE -fno-access-control)
endfunction()

# ---------------------------------------------------------------------------
# Test source objects — only the non-Q_OBJECT source (dockiteminfo.cpp) is
# shared via an OBJECT library. Q_OBJECT/Q_GADGET sources are compiled directly
# into their own test executable to avoid AUTOMOC moc duplicate-symbol clashes.
# ---------------------------------------------------------------------------
add_library(dock_test_objects OBJECT
    ${CMAKE_SOURCE_DIR}/panels/dock/frame/dockiteminfo.cpp
)

target_include_directories(dock_test_objects PRIVATE
    ${CMAKE_SOURCE_DIR}/panels/dock/frame
)

target_link_libraries(dock_test_objects PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::DBus
)

dock_expose_visibility(dock_test_objects)
dock_apply_coverage(dock_test_objects)

# ---------------------------------------------------------------------------
# HoverPreviewProxyModel tests (taskmanager)
# ---------------------------------------------------------------------------
add_executable(hoverpreviewproxymodel_tests
    ${CMAKE_SOURCE_DIR}/panels/dock/taskmanager/hoverpreviewproxymodel.h
    ${CMAKE_SOURCE_DIR}/panels/dock/taskmanager/hoverpreviewproxymodel.cpp
    hoverpreviewproxymodeltests.cpp
    sourcemodel.h
)

target_include_directories(hoverpreviewproxymodel_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/frame
    ${CMAKE_SOURCE_DIR}/panels/dock/taskmanager
)

target_link_libraries(hoverpreviewproxymodel_tests PRIVATE
    GTest::GTest
    GTest::Main
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Quick
    Qt${QT_VERSION_MAJOR}::Test
    Dtk${DTK_VERSION_MAJOR}::Core
)

dock_expose_visibility(hoverpreviewproxymodel_tests)
dock_apply_coverage(hoverpreviewproxymodel_tests)
gtest_discover_tests(hoverpreviewproxymodel_tests)

# ---------------------------------------------------------------------------
# globals.h inline function tests (escapeToObjectPath / unescapeFromObjectPath)
# ---------------------------------------------------------------------------
add_executable(globalstests
    globalstests.cpp
)

target_include_directories(globalstests PRIVATE
    ${CMAKE_SOURCE_DIR}/panels/dock/taskmanager
)

target_link_libraries(globalstests PRIVATE
    GTest::GTest
    GTest::Main
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Test
)

dock_apply_coverage(globalstests)
gtest_discover_tests(globalstests)

# ---------------------------------------------------------------------------
# DockItemInfo tests (frame) — uses the shared OBJECT library.
# ---------------------------------------------------------------------------
add_executable(dockiteminfo_tests
    dockiteminfotests.cpp
    $<TARGET_OBJECTS:dock_test_objects>
)

target_include_directories(dockiteminfo_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/panels/dock/frame
)

target_link_libraries(dockiteminfo_tests PRIVATE
    GTest::GTest
    GTest::Main
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::DBus
    Qt${QT_VERSION_MAJOR}::Test
)

dock_expose_visibility(dockiteminfo_tests)
dock_apply_coverage(dockiteminfo_tests)
gtest_discover_tests(dockiteminfo_tests)

# ---------------------------------------------------------------------------
# WindowManager tests (appruntimeitem)
# ---------------------------------------------------------------------------
add_executable(windowmanager_tests
    ${CMAKE_SOURCE_DIR}/panels/dock/appruntimeitem/windowmanager.h
    ${CMAKE_SOURCE_DIR}/panels/dock/appruntimeitem/windowmanager.cpp
    windowmanagertests.cpp
)

target_include_directories(windowmanager_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/panels/dock/appruntimeitem
)

target_link_libraries(windowmanager_tests PRIVATE
    GTest::GTest
    GTest::Main
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Test
)

dock_expose_visibility(windowmanager_tests)
dock_apply_coverage(windowmanager_tests)
gtest_discover_tests(windowmanager_tests)

# ---------------------------------------------------------------------------
# TrayItemPositionManager tests (tray)
# Qt6 Qml dev package is not installed, so a stub <QQmlEngine> header
# (defining empty QML_ELEMENT/QML_SINGLETON macros and forward-declaring
# QQmlEngine/QJSEngine) is placed first in the include path.
# ---------------------------------------------------------------------------
add_executable(trayitempositionmanager_tests
    ${CMAKE_SOURCE_DIR}/panels/dock/tray/trayitempositionmanager.h
    ${CMAKE_SOURCE_DIR}/panels/dock/tray/trayitempositionmanager.cpp
    trayitempositionmanagertests.cpp
)

target_include_directories(trayitempositionmanager_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/stubs
    ${CMAKE_SOURCE_DIR}/panels/dock/tray
)

target_link_libraries(trayitempositionmanager_tests PRIVATE
    GTest::GTest
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Test
)

dock_expose_visibility(trayitempositionmanager_tests)
dock_apply_coverage(trayitempositionmanager_tests)
gtest_discover_tests(trayitempositionmanager_tests)

# ---------------------------------------------------------------------------
# coverage: execute dock tests and generate coverage report (output to build
# dir, generated code filtered out). Generated moc/qrc/ui/qml code is not
# instrumented (AUTOMOC only runs on the test executables; the non-Q_OBJECT
# OBJECT lib produces no moc), and lcov filters any residual generated code.
# ---------------------------------------------------------------------------
find_program(LCOV_BIN lcov)
find_program(GENHTML_BIN genhtml)
set(DOCK_COVERAGE_DIR ${CMAKE_BINARY_DIR}/coverage_report/dock)
set(DOCK_COVERAGE_INFO ${DOCK_COVERAGE_DIR}/dock_coverage.info)
set(DOCK_COVERAGE_FILTERED ${DOCK_COVERAGE_DIR}/dock_coverage_filtered.info)
set(_run_test_coverage "")
if(LCOV_BIN AND GENHTML_BIN)
    set(_run_test_coverage
        COMMAND ${CMAKE_COMMAND} -E make_directory ${DOCK_COVERAGE_DIR}
        COMMAND ${LCOV_BIN} --capture --directory ${CMAKE_BINARY_DIR}
                --output-file ${DOCK_COVERAGE_INFO}
                --rc lcov_branch_coverage=1
        COMMAND ${LCOV_BIN} --extract ${DOCK_COVERAGE_INFO}
                "${CMAKE_SOURCE_DIR}/panels/dock/frame/*"
                "${CMAKE_SOURCE_DIR}/panels/dock/taskmanager/*"
                "${CMAKE_SOURCE_DIR}/panels/dock/appruntimeitem/*"
                "${CMAKE_SOURCE_DIR}/panels/dock/tray/*"
                --output-file ${DOCK_COVERAGE_FILTERED}
                --rc lcov_branch_coverage=1
        COMMAND ${GENHTML_BIN} ${DOCK_COVERAGE_FILTERED}
                --output-directory ${DOCK_COVERAGE_DIR}/html
                --rc lcov_branch_coverage=1
    )
endif()
add_custom_target(dock_coverage
    DEPENDS
        hoverpreviewproxymodel_tests
        globalstests
        dockiteminfo_tests
        windowmanager_tests
        trayitempositionmanager_tests
    COMMAND ${CMAKE_CTEST_COMMAND} --test-dir "${CMAKE_BINARY_DIR}"
            -R "hoverpreviewproxymodel_tests|globalstests|dockiteminfo_tests|windowmanager_tests|trayitempositionmanager_tests"
            --output-on-failure
    ${_run_test_coverage}
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Run dock unit tests and generate coverage report in ${DOCK_COVERAGE_DIR}"
    VERBATIM
)

# Keep the Dock service and DConfig writes out of the developer's session.
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION AND TARGET dockpanel)
    add_executable(dockservice_tests dockservicetests.cpp
        ${CMAKE_SOURCE_DIR}/shell/appletmanager.cpp
        ${CMAKE_SOURCE_DIR}/shell/appletloader.cpp)
    target_include_directories(dockservice_tests PRIVATE ${CMAKE_SOURCE_DIR}/panels/dock ${CMAKE_SOURCE_DIR}/shell)
    target_link_libraries(dockservice_tests PRIVATE dockpanel dde-shell-frame Qt6::Test Qt6::DBus)
    add_dependencies(dockservice_tests dockpanel)
    if(TARGET trayitem AND TARGET dock-tray)
        add_dependencies(dockservice_tests trayitem dock-tray)
        target_compile_definitions(dockservice_tests PRIVATE
            TRAY_PACKAGE="${CMAKE_SOURCE_DIR}/panels/dock/tray/package")
    endif()
    target_compile_definitions(dockservice_tests PRIVATE
        DOCK_SERVICE_QML="${CMAKE_SOURCE_DIR}/panels/dock/package/DockService.qml"
        DOCK_CONFIG="${CMAKE_SOURCE_DIR}/panels/dock/dconfig/org.deepin.ds.dock.json"
        DOCK_PLUGIN="$<TARGET_FILE:dockpanel>"
    )
    add_test(NAME dock_multiscreen_service COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:dockservice_tests>)
    set_tests_properties(dock_multiscreen_service PROPERTIES
        ENVIRONMENT "DSG_DCONFIG_BACKEND_TYPE=FileBackend;QML_IMPORT_PATH=${PROJECT_BINARY_DIR}/plugins:${CMAKE_INSTALL_FULL_LIBDIR}/qt6/qml")
endif()

if(DBUS_RUN_SESSION AND TARGET trayitem AND TARGET dock-tray)
    add_executable(trayservice_tests trayservicetests.cpp
        ${CMAKE_SOURCE_DIR}/panels/dock/tray/traysortordermodel.cpp)
    dock_expose_visibility(trayservice_tests)
    target_include_directories(trayservice_tests PRIVATE ${CMAKE_SOURCE_DIR}/panels/dock/tray)
    target_link_libraries(trayservice_tests PRIVATE trayitem Dtk6::Core dde-shell-frame Qt6::Test Qt6::DBus)
    target_compile_definitions(trayservice_tests PRIVATE
        TRAY_CONFIG="${CMAKE_SOURCE_DIR}/panels/dock/dconfig/org.deepin.ds.dock.tray.json"
    )
    add_test(NAME dock_multiscreen_tray COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:trayservice_tests>)
set_tests_properties(dock_multiscreen_tray PROPERTIES ENVIRONMENT "DSG_DCONFIG_BACKEND_TYPE=FileBackend")
endif()

if(DBUS_RUN_SESSION AND TARGET dock-plugin)
    find_package(DdeTrayLoader REQUIRED)
    find_package(Qt6 REQUIRED COMPONENTS WaylandCompositor Widgets)
    find_program(DOCK_WAYLAND_SCANNER wayland-scanner REQUIRED)
    set(client_header "${CMAKE_CURRENT_BINARY_DIR}/dock-client.h")
    add_custom_command(OUTPUT "${client_header}"
        COMMAND ${DOCK_WAYLAND_SCANNER} client-header "${DDE_TRAY_LOADER_PROTOCOL}" "${client_header}"
        DEPENDS "${DDE_TRAY_LOADER_PROTOCOL}" VERBATIM)
    add_executable(dockprotocol_tests dockprotocoltests.cpp "${client_header}")
    target_include_directories(dockprotocol_tests PRIVATE
        "${CMAKE_SOURCE_DIR}/panels/dock" "${CMAKE_BINARY_DIR}/panels/dock" "${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(dockprotocol_tests dock-plugin)
    target_link_libraries(dockprotocol_tests PRIVATE "$<TARGET_FILE:dock-plugin>"
        Qt6::Test Qt6::WaylandCompositor Qt6::Widgets dde-shell-frame dde-shell-dock wayland-client wayland-server)
    add_test(NAME dock_multiscreen_protocol COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:dockprotocol_tests>)
    set_tests_properties(dock_multiscreen_protocol PROPERTIES TIMEOUT 20)
endif()
