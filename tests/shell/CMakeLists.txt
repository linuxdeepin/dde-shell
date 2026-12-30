# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Test Widgets)
add_library(loader_fixture MODULE fixture.cpp)
target_link_libraries(loader_fixture PRIVATE dde-shell-frame)
set_property(TARGET loader_fixture APPEND PROPERTY AUTOMOC_MACRO_NAMES D_APPLET_CLASS)
set(fixture_dir "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
set_target_properties(loader_fixture PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${fixture_dir}")
function(loader_applet name parent options)
    set(id "org.test.${name}")
    file(WRITE "${fixture_dir}/${id}/metadata.json"
        "{\"Plugin\":{\"Id\":\"${id}\",\"Parent\":\"${parent}\"${options}}}")
    add_custom_command(TARGET loader_fixture POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E create_symlink "$<TARGET_FILE:loader_fixture>" "${fixture_dir}/${id}.so")
endfunction()

loader_applet(root "" "")
loader_applet(provider org.test.root ",\"AsyncInit\":true")
loader_applet(consumer org.test.root ",\"InitAfter\":\"org.test.provider\"")
loader_applet(last org.test.root ",\"InitAfter\":\"org.test.consumer\"")
loader_applet(independent org.test.root "")
loader_applet(missing org.test.root ",\"InitAfter\":\"org.test.unknown\"")
loader_applet(a org.test.root ",\"InitAfter\":\"org.test.b\"")
loader_applet(b org.test.root ",\"InitAfter\":\"org.test.a\"")
loader_applet(nested org.test.provider "")
loader_applet(foreign org.test.root ",\"InitAfter\":\"org.test.nested\"")

add_executable(appletloader_tests appletloadertests.cpp
    ${CMAKE_SOURCE_DIR}/shell/appletloader.cpp
    ${CMAKE_SOURCE_DIR}/shell/appletconfigmanager.cpp)
target_include_directories(appletloader_tests PRIVATE ${CMAKE_SOURCE_DIR}/shell)
target_link_libraries(appletloader_tests PRIVATE dde-shell-frame Qt${QT_VERSION_MAJOR}::Test
    Qt${QT_VERSION_MAJOR}::Widgets Dtk${DTK_VERSION_MAJOR}::Gui)
add_dependencies(appletloader_tests loader_fixture)
add_test(NAME appletloader_tests COMMAND appletloader_tests)
set_tests_properties(appletloader_tests PROPERTIES ENVIRONMENT
    "DDE_SHELL_PACKAGE_PATH=${fixture_dir};DDE_SHELL_PLUGIN_PATH=${fixture_dir};XDG_DATA_DIRS=${fixture_dir}")
