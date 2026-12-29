# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(GTest REQUIRED)
find_package(Qt${QT_VERSION_MAJOR} ${REQUIRED_QT_VERSION} REQUIRED COMPONENTS Test DBus)

set(bubble_dir ${CMAKE_SOURCE_DIR}/panels/notification/bubble)
add_executable(bubblemodel_tests
    ${bubble_dir}/bubbleitem.cpp
    ${bubble_dir}/bubblemodel.cpp
    bubblemodel_test.cpp
)
target_include_directories(bubblemodel_tests PRIVATE ${bubble_dir} ${CMAKE_SOURCE_DIR}/frame)
target_link_libraries(bubblemodel_tests PRIVATE
    GTest::GTest
    ds-notification-shared
    Dtk${DTK_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::DBus
    Qt${QT_VERSION_MAJOR}::Test
)
add_test(NAME bubblemodel_tests COMMAND ${CMAKE_COMMAND} -E env
    LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}/panels/notification
    $<TARGET_FILE:bubblemodel_tests>
)
