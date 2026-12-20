// SPDX-FileCopyrightText: 2024-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import QtQml

import org.deepin.ds 1.0
import org.deepin.dtk 1.0
import org.deepin.ds.dock 1.0
import org.deepin.ds.dock.tray 1.0 as DDT
import org.deepin.ds.dock.tray.quickpanel 1.0

Item {
    id: root
    implicitWidth: {
        return panelTrayItem.width
    }
    implicitHeight: {
        return panelTrayItem.height
    }
    property alias useColumnLayout: panelTrayItem.useColumnLayout
    property string trayItemPluginId: "sound"
    property int trayItemMargins: 4
    readonly property bool isOpened: panelTrayItem.isOpened

    function isTrayItemPopup(surfaceId)
    {
        if (pluginIdBySurfaceId(surfaceId) !== trayItemPluginId)
            return false

        let pluginId = pluginIdBySurfaceId(surfaceId)
        let itemKey = itemKeyBySurfaceId(surfaceId)
        return !quickpanelModel.isQuickPanelPopup(pluginId, itemKey)
    }
    function pluginIdBySurfaceId(surfaceId)
    {
        let tmp = surfaceId.split("::")
        if (tmp.length !== 2) {
            return ""
        }
        return tmp[0]
    }
    function itemKeyBySurfaceId(surfaceId)
    {
        let tmp = surfaceId.split("::")
        if (tmp.length !== 2) {
            return ""
        }
        return tmp[1]
    }

    function updatePopupMinHeight(value)
    {
        DockCompositor.updatePopupMinHeight(value)
    }

    PanelTrayItem {
        Accessible.id: "QuickPanel_Pane"
        Accessible.role: Accessible.Button
        id: panelTrayItem
        shellSurface: quickpanelModel.trayItemSurface
        isOpened: popup.popupVisible
        itemMargins: root.trayItemMargins
        onClicked: function () {
            if (!Panel.showTray) return
            DockCompositor.switchQuickPanel(Panel.rootObject)
            if (!popup.popupVisible && DockCompositor.quickEmbed)
                quickpanelModel.requestShowSubPlugin(DockCompositor.quickEmbed.pluginId, DockCompositor.quickEmbed)
            console.log("show quickpanel")
            popup.DockPanelPositioner.bounding = Qt.binding(function () {
                var point = panelTrayItem.mapToItem(null, panelTrayItem.width / 2, panelTrayItem.height / 2)
                return Qt.rect(point.x, point.y, popup.width, popup.height)
            })
            popup.open()
        }
    }

    PanelPopup {
        Accessible.id: "QuickPanel_Dialog"
        Accessible.role: Accessible.Dialog
        id: popup
        onPopupVisibleChanged: {
            if (!popupVisible) {
                popupContent.resetPage()
                DockCompositor.releaseQuickPanel(Panel.rootObject)
            } else if (DockCompositor.quickPanelOwner === Panel.rootObject) {
                root.updatePopupMinHeight(popupContent.popupMinHeight)
            }
        }
        width: popupContent.width
        height: popupContent.height
        popupX: DockPanelPositioner.x
        popupY: DockPanelPositioner.y

        QuickPanelPage {
            Accessible.id: "QuickPanel_Pane_2"
            Accessible.role: Accessible.Pane
            id: popupContent
            model: quickpanelModel

            DDT.SurfacePopup {
                Accessible.id: "QuickPanel_Dialog_3"
                Accessible.role: Accessible.Dialog
                objectName: "quickpanel"
                surfaceAcceptor: function (surfaceId) {
                    let pluginId = pluginIdBySurfaceId(surfaceId)
                    let itemKey = itemKeyBySurfaceId(surfaceId)
                    return quickpanelModel.isQuickPanelPopup(pluginId, itemKey)
                }
            }

            onPopupMinHeightChanged: function () {
                if (popup.popupVisible && DockCompositor.quickPanelOwner === Panel.rootObject)
                    root.updatePopupMinHeight(popupContent.popupMinHeight)
            }
        }
    }

    // trayItem's popup
    DDT.TrayItemSurfacePopup {
        Accessible.id: "QuickPanel_Dialog_6"
        Accessible.role: Accessible.Dialog
        id: trayItemSurfacePopup
        surfaceAcceptor: isTrayItemPopup
        surfaceFilter: function (surfaceId) {
            return isOpened
        }
    }
    onIsOpenedChanged: function () {
        if (isOpened) {
            trayItemSurfacePopup.closeTooltip()
        }
    }

    readonly property QtObject panelWindow: Panel.rootObject
    Component.onDestruction: if (panelWindow) DockCompositor.releaseQuickPanel(panelWindow)

    QuickPanelModel {
        id: quickpanelModel
        sourceModel: DockCompositor.quickPluginSurfaces
        trayPluginModel: DockCompositor.trayPluginSurfaces
        trayItemPluginId: root.trayItemPluginId
    }

    Connections {
        target: DockCompositor
        function onQuickPanelOwnerChanged() {
            if (DockCompositor.quickPanelOwner !== Panel.rootObject) {
                popupContent.resetPage()
                popup.close()
            }
        }
        function onPopupCreated(popupSurface)
        {
            if (!DockCompositor.acceptsPopup(Panel.rootObject, Panel.compatibility))
                return
            if (popupSurface.popupType === Dock.TrayPopupTypeEmbed) {
                console.log("popup created", popupSurface.popupType, popupSurface.pluginId)
                if (!Panel.showTray || (popupSurface.panelWindow && DockCompositor.quickPanelOwner !== Panel.rootObject)) {
                    popupSurface.close()
                    return
                }
                if (!popup.popupVisible && !popup.openPending)
                    panelTrayItem.clicked()
                if (DockCompositor.quickEmbed && DockCompositor.quickEmbed !== popupSurface)
                    DockCompositor.quickEmbed.close()
                DockCompositor.quickEmbed = popupSurface
                quickpanelModel.requestShowSubPlugin(popupSurface.pluginId, popupSurface)
            }
        }

        function onPopupClosed() {
            if (DockCompositor.quickPanelOwner === Panel.rootObject) popup.close()
        }
    }
}
