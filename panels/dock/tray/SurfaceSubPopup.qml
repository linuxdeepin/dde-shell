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
    property var parentSurface
    property var mainMenuWindow: transientParent
    property Component popupFactory
    property var childPopup

    function showPopup(surface) {
        if (popup.shellSurface && popup.shellSurface !== surface && popup.menuVisible)
            popup.shellSurface.close()
        popup.shellSurface = surface
        if (!popup.menuVisible)
            popup.open()
    }

    WaylandOutput {
        compositor: DockCompositor.compositor
        sizeFollowsWindow: false
        window: PanelMenuWindow {
            id: menuWindow
            objectName: "subMenu"
            mainMenuWindow: root.mainMenuWindow
            updateGeometryer : function () {
                if (menuWindow.requestedWidth <= 10 || menuWindow.requestedHeight <= 10) {
                    menuWindow.width = menuWindow.requestedWidth
                    menuWindow.height = menuWindow.requestedHeight
                    return
                }

                // following transientParent's screen.
                menuWindow.screen = menuWindow.transientParent.screen

                let bounding = Qt.rect(menuWindow.screen.virtualX + margins, menuWindow.screen.virtualY + margins,
                                       menuWindow.screen.width - margins * 2, menuWindow.screen.height - margins * 2)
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
                Accessible.role: Accessible.PopupMenu
                Component.onCompleted: { Accessible.id = "Popup" }
                id: popup
                width: popupSurfaceLayer.width
                height: popupSurfaceLayer.height
                menuWindow: menuWindow

                property alias shellSurface: popupSurfaceLayer.shellSurface
                menuX: shellSurface ? shellSurface.x : 0
                menuY: shellSurface ? shellSurface.y : 0
                onMenuVisibleChanged: {
                    if (!menuVisible && shellSurface)
                        shellSurface.close()
                }

                ShellSurfaceItemProxy {
                    Accessible.role: Accessible.Pane
                    Component.onCompleted: { Accessible.id = "PopupSurfaceLayer" }
                    id: popupSurfaceLayer
                    anchors.centerIn: parent
                    onSurfaceDestroyed: function () {
                        popup.shellSurface = null
                        popup.close()
                    }
                }
            }
        }
    }

    Connections {
        target: DockCompositor
        function onPopupCreated(popupSurface) {
            if (popupSurface.popupType !== Dock.TrayPopupTypeSubPopup)
                return

            if (popupSurface.parentPopup) {
                if (popupSurface.parentPopup === parentSurface) {
                    showPopup(popupSurface)
                } else if (popup.menuVisible && popupSurface.parentPopup === popup.shellSurface) {
                    if (!childPopup) {
                        childPopup = popupFactory.createObject(root, {
                            transientParent: menuWindow,
                            mainMenuWindow: root.mainMenuWindow,
                            popupFactory: root.popupFactory
                        })
                        childPopup.parentSurface = Qt.binding(() => popup.shellSurface)
                    }
                    childPopup.showPopup(popupSurface)
                }
            } else if (transientParent === mainMenuWindow && parentSurface
                       && surfaceAcceptor(`${popupSurface.pluginId}::${popupSurface.itemKey}`)) {
                showPopup(popupSurface)
            }
        }
    }
}
