// SPDX-FileCopyrightText: 2024-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtWayland.Compositor

import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0
import org.deepin.ds.dock.tray 1.0

Item {
    id: root

    property var surfaceAcceptor: function (surfaceId) {
        return true
    }
    property var surfaceFilter: function (surfaceId) {
        return false
    }
    readonly property bool isOpened: popup.popupVisible

    function close() {
        popup.close()
        popupMenu.close()
        toolTip.close()
    }

    function closeTooltip() {
        if (toolTip.toolTipVisible) {
            toolTip.close()
        }
    }

    PanelPopup {
        Accessible.id: "TrayItemSurfacePopup_Dialog"
        Accessible.role: Accessible.Dialog
        id: popup
        property alias shellSurface: popupContent.shellSurface
        width: popupContent.width
        height: popupContent.height
        popupX: DockPanelPositioner.x
        popupY: DockPanelPositioner.y
        contentReady: popupContent.hasSurfaceContent
        revealAfterRender: true

        Item {
            anchors.fill: parent
            ShellSurfaceItemProxy {
                Accessible.id: "TrayItemSurfacePopup_Pane"
                Accessible.role: Accessible.Pane
                id: popupContent
                anchors.centerIn: parent
                autoClose: true
                onSurfaceDestroyed: function () {
                    popup.close()
                }
            }
        }
    }

    PanelMenu {
        Accessible.id: "TrayItemSurfacePopup_Menu"
        Accessible.role: Accessible.PopupMenu
        id: popupMenu
        property alias shellSurface: popupMenuContent.shellSurface
        width: popupMenuContent.width
        height: popupMenuContent.height
        menuX: DockPositioner.x
        menuY: DockPositioner.y

        onMenuVisibleChanged: {
            if (menuVisible) {
                subMenuLoaderDelayTimer.stop()
                subMenuLoader.active = true
            } else {
                subMenuLoaderDelayTimer.start()
            }
        }

        Item {
            anchors.fill: parent
            ShellSurfaceItemProxy {
                Accessible.id: "TrayItemSurfacePopup_Pane_4"
                Accessible.role: Accessible.Pane
                id: popupMenuContent
                anchors.centerIn: parent
                autoClose: true
                onSurfaceDestroyed: function () {
                    popupMenu.close()
                }
            }

            // Avoid protocol errors caused by frequent creation and destruction of WaylandOutput.
            Timer {
                id: subMenuLoaderDelayTimer
                interval: 1000
                repeat: false
                running: false
                onTriggered: function () {
                    subMenuLoader.active = false
                }
            }
            Loader {
                id: subMenuLoader
                active: false
                sourceComponent: SurfaceSubPopup {
                    Accessible.id: "TrayItemSurfacePopup_Dialog_3"
                    Accessible.role: Accessible.Dialog
                    objectName: "tray's subPopup"
                    transientParent: popupMenu.menuWindow
                    surfaceAcceptor: function (surfaceId) {
                        if (root.surfaceAcceptor && !root.surfaceAcceptor(surfaceId))
                            return false
                        return true
                    }
                }
            }

            Connections {
                target: popupMenu.menuWindow
                enabled: popupMenu.readyBinding
                function onUpdateGeometryFinished() {
                    if (!popupMenu.shellSurface)
                        return

                    popupMenu.shellSurface.updatePluginGeometry(Qt.rect(popupMenu.menuWindow.x, popupMenu.menuWindow.y, 0, 0))
                }
            }
        }
    }

    PanelToolTip {
        Accessible.id: "TrayItemSurfacePopup_Pane_7"
        Accessible.role: Accessible.ToolTip
        id: toolTip
        // tray-loader already delays tooltip creation.
        showDelay: 0
        property alias shellSurface: toolTipContent.shellSurface
        toolTipX: DockPanelPositioner.x
        toolTipY: DockPanelPositioner.y

        ShellSurfaceItemProxy {
            Accessible.id: "TrayItemSurfacePopup_Pane_6"
            Accessible.role: Accessible.Pane
            id: toolTipContent
            anchors.centerIn: parent
            autoClose: true
            onSurfaceDestroyed: function () {
                toolTip.close()
            }
        }
    }

    // PluginPopup.aboutToDestroy is the authoritative teardown signal for a
    // plugin popup.  ShellSurfaceItemProxy.onSurfaceDestroyed is not emitted
    // for this path, so the hosts would otherwise stay visible with no content.
    Connections {
        target: popup.shellSurface
        function onAboutToDestroy() {
            popup.close()
        }
    }

    Connections {
        target: popupMenu.shellSurface
        function onAboutToDestroy() {
            popupMenu.close()
        }
    }

    Connections {
        target: toolTip.shellSurface
        function onAboutToDestroy() {
            toolTip.close()
        }
    }

    Connections {
        target: DockCompositor
        function onPopupCreated(popupSurface) {
            let surfaceId = `${popupSurface.pluginId}::${popupSurface.itemKey}`
            if (surfaceAcceptor && !surfaceAcceptor(surfaceId))
                return

            if (surfaceFilter && surfaceFilter(surfaceId))
                return

            if (popupSurface.popupType === Dock.TrayPopupTypeTooltip) {
                console.log("tray's tooltip created", popupSurface.pluginId, popupSurface.itemKey)
                toolTip.shellSurface = popupSurface
                toolTip.DockPanelPositioner.bounding = Qt.binding(function () {
                    var point = Qt.point(toolTip.shellSurface.x, toolTip.shellSurface.y)
                    return Qt.rect(point.x, point.y, toolTip.width, toolTip.height)
                })
                toolTip.open()
            } else if (popupSurface.popupType === Dock.TrayPopupTypePanel) {
                console.log("tray's popup created", popupSurface.pluginId, popupSurface.itemKey)
                popup.shellSurface = popupSurface
                popup.DockPanelPositioner.bounding = Qt.binding(function () {
                    var point = Qt.point(popup.shellSurface.x, popup.shellSurface.y)
                    return Qt.rect(point.x, point.y, popup.width, popup.height)
                })
                popup.open()
            } else if (popupSurface.popupType === Dock.TrayPopupTypeMenu) {
                console.log("tray's menu created", popupSurface.pluginId, popupSurface.itemKey)
                popupMenu.shellSurface = popupSurface
                popupMenu.DockPositioner.bounding = Qt.binding(function () {
                    var point = Qt.point(popupMenu.shellSurface.x, popupMenu.shellSurface.y)
                    return Qt.rect(point.x, point.y, popupMenu.width, popupMenu.height)
                })
                Panel.requestClosePopup()
                popupMenu.open()
                // TODO: 解决自定义右键菜单上下键无法切换的问题
                popupMenuContent.takeFocus()
            }
        }
    }

    Component.onDestruction: close()
}
