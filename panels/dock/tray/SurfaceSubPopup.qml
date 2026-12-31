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
    property alias transientParent: menuWindow.transientParent

    WaylandOutput {
        compositor: DockCompositor.compositor
        sizeFollowsWindow: false
        window: PanelMenuWindow {
            id: menuWindow
            objectName: "subMenu"
            mainMenuWindow: Panel.menuWindow
            updateGeometryer : function () {
                if (menuWindow.requestedWidth <= 10 || menuWindow.requestedHeight <= 10) {
                    menuWindow.width = menuWindow.requestedWidth
                    menuWindow.height = menuWindow.requestedHeight
                    return
                }

                // follow the anchor's screen, but never change QWindow::screen
                // while the popup platform window is visible.
                const anchor = menuWindow.positionAnchor
                if (!anchor || !anchor.screen)
                    return
                const targetScreen = anchor.screen
                if (!menuWindow.visible && menuWindow.screen !== targetScreen)
                    menuWindow.screen = targetScreen

                let bounding = Qt.rect(targetScreen.virtualX + margins, targetScreen.virtualY + margins,
                                       targetScreen.width - margins * 2, targetScreen.height - margins * 2)
                let leftOfParent = xOffset - menuWindow.transientParent.width - menuWindow.requestedWidth
                let preferredX = xOffset
                if (xOffset + menuWindow.requestedWidth > bounding.right && leftOfParent >= bounding.left)
                    preferredX = leftOfParent

                let newX = selectValue(preferredX, bounding.left, bounding.right - menuWindow.requestedWidth)
                let newY = selectValue(yOffset, bounding.top, bounding.bottom - menuWindow.requestedHeight)
                menuWindow.setWindowGeometry(newX, newY, menuWindow.requestedWidth, menuWindow.requestedHeight)
            }
            onUpdateGeometryFinished: function () {
                if (!popup.shellSurface)
                    return
                popup.shellSurface.updatePluginGeometry(Qt.rect(popup.menuWindow.x, popup.menuWindow.y, 0, 0))
            }

            PanelMenu {
                Accessible.id: "SurfaceSubPopup_Menu_2"
                Accessible.role: Accessible.PopupMenu
                id: popup
                width: popupSurfaceLayer.width
                height: popupSurfaceLayer.height
                menuWindow: menuWindow

                property alias shellSurface: popupSurfaceLayer.shellSurface
                ShellSurfaceItemProxy {
                    Accessible.role: Accessible.Pane
                    Accessible.id: "PopupSurfaceLayer"
                    id: popupSurfaceLayer
                    anchors.centerIn: parent
                    autoClose: true
                    onSurfaceDestroyed: function () {
                        popup.close()
                    }
                }
            }
        }
    }

    Connections {
        target: popup.shellSurface
        function onAboutToDestroy() {
            popup.close()
        }
    }

    Connections {
        target: DockCompositor
        function onPopupCreated(popupSurface) {
            let surfaceId = `${popupSurface.pluginId}::${popupSurface.itemKey}`
            if (surfaceAcceptor && !surfaceAcceptor(surfaceId))
                return

            if (popupSurface.popupType === Dock.TrayPopupTypeSubPopup) {

                popup.shellSurface = popupSurface
                popup.menuX = Qt.binding(function () {
                    return popup.shellSurface.x
                })
                popup.menuY = Qt.binding(function () {
                    return popup.shellSurface.y
                })
                popup.open()
            }
        }
    }
}
