# SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(TreelandProtocols REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_get_variable(WLR_PROTOCOLS_DATADIR wlr-protocols pkgdatadir)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)

add_library(osd-displaymode SHARED
    displaymodeapplet.cpp
    displaymodeapplet.h
    displaymodecontroller.cpp
    displaymodecontroller.h
    outputgroup.cpp
    outputgroup.h
    outputgroupmanager.cpp
    outputgroupmanager.h
    outputuuid.cpp
    outputuuid.h
    wlroutputmanager.cpp
    wlroutputmanager.h
)

qt_generate_wayland_protocol_client_sources(osd-displaymode
    NO_INCLUDE_CORE_ONLY
    FILES
        ${TREELAND_PROTOCOLS_DATA_DIR}/treeland-output-group-manager-unstable-v1.xml
        ${TREELAND_PROTOCOLS_DATA_DIR}/treeland-output-uuid-unstable-v1.xml
        ${TREELAND_PROTOCOLS_DATA_DIR}/treeland-output-uuid-head-unstable-v1.xml
        ${WLR_PROTOCOLS_DATADIR}/unstable/wlr-output-management-unstable-v1.xml
)

# The head protocol creates treeland_output_uuid_v1 objects, but defines neither
# that interface nor treeland_output_uuid_v1_interface. The generated wrapper for
# it is compiled on its own, so it needs the uuid protocol header force-included
# to get the missing declaration.
set_source_files_properties(
    ${CMAKE_CURRENT_BINARY_DIR}/qwayland-treeland-output-uuid-head-unstable-v1.cpp
    PROPERTIES
        COMPILE_OPTIONS "-include;wayland-treeland-output-uuid-unstable-v1-client-protocol.h"
)

target_link_libraries(osd-displaymode PRIVATE
    dde-shell-frame
    Qt${QT_MAJOR_VERSION}::DBus
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::WaylandClient
    PkgConfig::WaylandClient
)

ds_install_package(PACKAGE org.deepin.ds.osd.displaymode TARGET osd-displaymode)
ds_handle_package_translation(PACKAGE org.deepin.ds.osd.displaymode)
