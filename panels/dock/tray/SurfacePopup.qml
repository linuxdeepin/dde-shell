// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtWayland.Compositor
import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0

Item {
    id: root

    property var surfaceAcceptor: function (surfaceId) {
        return true
    }
    property int toolTipVOffset: 0
    property var popupWindow: Panel.popupWindow
    signal popupCreated(var surfaceId)

    PanelToolTip {
        Accessible.role: Accessible.ToolTip
        Accessible.id: "ToolTip"
        id: toolTip
        // tray-loader already delays tooltip creation.
        showDelay: 0
        onToolTipVisibleChanged: function (visible) {
            if (visible && menuWindow.visible)
                menuWindow.close()
        }

        property alias shellSurface: surfaceLayer.shellSurface
        ShellSurfaceItemProxy {
            Accessible.role: Accessible.Pane
            Accessible.id: "SurfaceLayer"
            id: surfaceLayer
            anchors.centerIn: parent
            autoClose: true
            onSurfaceDestroyed: function () {
                toolTip.close()
            }
        }
    }

    PanelMenuWindow {
        id: menuWindow
        onVisibleChanged: function (visible) {
            if (visible) {
                if (toolTip.toolTipVisible)
                    toolTip.close()
                return
            }

            if (Qt.platform.pluginName !== "xcb")
                return

            let popup = root.popupWindow
            if (!popup)
                return

            Qt.callLater(function() {
                if (!popup)
                    return
                if (menuWindow.visible || root.popupWindow !== popup || !popup.visible)
                    return
                popup.requestActivate()
            })
        }
        onUpdateGeometryFinished: function () {
            if (!menu.shellSurface)
                return
            menu.shellSurface.updatePluginGeometry(Qt.rect(menu.menuWindow.x, menu.menuWindow.y, 0, 0))
        }
    }
    PanelMenu {
        Accessible.id: "SurfacePopup_Menu"
        Accessible.role: Accessible.PopupMenu
        id: menu
        width: menuSurfaceLayer.width
        height: menuSurfaceLayer.height
        menuWindow: menuWindow

        property alias shellSurface: menuSurfaceLayer.shellSurface
        ShellSurfaceItemProxy {
            Accessible.role: Accessible.Pane
            Accessible.id: "MenuSurfaceLayer"
            id: menuSurfaceLayer
            anchors.centerIn: parent
            autoClose: true
            onSurfaceDestroyed: function () {
                menu.close()
            }
        }

        onMenuVisibleChanged: {
            if (menuVisible) {
                subMenuLoaderDelayTimer.stop()
                subMenuLoader.active = true
            } else {
                subMenuLoaderDelayTimer.start()
            }
        }

        Loader {
            id: subMenuLoader
            active: false
            sourceComponent: SurfaceSubPopup {
                Accessible.role: Accessible.Dialog
                Accessible.id: "SurfaceSubPopup"
                objectName: "stashed's subPopup"
                transientParent: menuWindow
                surfaceAcceptor: function (surfaceId) {
                    if (root.surfaceAcceptor && !root.surfaceAcceptor(surfaceId))
                        return false
                    return true
                }
            }

            // Avoid protocol errors caused by d
            Timer {
                id: subMenuLoaderDelayTimer
                interval: 1000
                repeat: false
                running: false
                onTriggered: function () {
                    subMenuLoader.active = false
                }
            }
        }
    }

    WaylandOutput {
        compositor: DockCompositor.compositor
        window: menu.menuWindow
        sizeFollowsWindow: false
    }

    Connections {
        target: toolTip.shellSurface
        function onAboutToDestroy() {
            toolTip.close()
        }
    }

    Connections {
        target: menu.shellSurface
        function onAboutToDestroy() {
            menu.close()
        }
    }

    Connections {
        target: DockCompositor
        function onPopupCreated(popupSurface) {
            let surfaceId = `${popupSurface.pluginId}::${popupSurface.itemKey}`
            if (surfaceAcceptor && !surfaceAcceptor(surfaceId))
                return

            popupCreated(surfaceId)

            if (popupSurface.popupType === Dock.TrayPopupTypeTooltip) {
                console.log(root.objectName, ": tooltip created", popupSurface.popupType, popupSurface.pluginId)

                toolTip.shellSurface = popupSurface
                toolTip.toolTipX = Qt.binding(function () {
                    return toolTip.shellSurface ? Panel.popupWindow.xOffset + toolTip.shellSurface.x - toolTip.width / 2 : 0
                })
                toolTip.toolTipY = Qt.binding(function () {
                    return toolTip.shellSurface ? Panel.popupWindow.yOffset + toolTip.shellSurface.y - toolTip.height - toolTipVOffset : 0
                })
                toolTip.open()
            } else if (popupSurface.popupType === Dock.TrayPopupTypeMenu) {
                console.log(root.objectName, ": menu created", popupSurface.popupType, popupSurface.pluginId)

                menu.shellSurface = popupSurface
                menu.menuX = Qt.binding(function () {
                    return menu.shellSurface.x
                })
                menu.menuY = Qt.binding(function () {
                    return menu.shellSurface.y
                })
                menu.open()
            }
        }
    }
}
