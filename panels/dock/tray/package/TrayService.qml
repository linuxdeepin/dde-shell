// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0
import org.deepin.ds.dock.tray 1.0 as DDT

ServiceItem {
    id: backend
    readonly property var dockService: DS.service("org.deepin.ds.dock")?.rootObject ?? null
    readonly property string quickpanelTrayItemPluginId: "sound"
    readonly property var filterTrayPlugins: [quickpanelTrayItemPluginId]

    Component.onCompleted: {
        Service.orderModel = DDT.TraySortOrderModel
        if (!dockService)
            return
        Service.trayPluginModel = dockService.trayPluginSurfaces
        Service.quickPluginModel = dockService.quickPluginSurfaces
        Service.fixedPluginModel = dockService.fixedPluginSurfaces
        refreshSurfaces()
    }

    function refreshSurfaces() {
        let surfacesData = []
        for (let i = 0; i < dockService.trayPluginSurfaces.count; i++) {
            let item = dockService.trayPluginSurfaces.get(i).shellSurface
            if (!item || filterTrayPlugins.indexOf(item.pluginId) >= 0)
                continue;
            let surfaceId = `${item.pluginId}::${item.itemKey}`
            let forbiddenSections = ["fixed"]
            let preferredSection = item.pluginId === "application-tray" ? "stashed" : "collapsable"
            if (item.pluginSizePolicy === Dock.Custom) {
                forbiddenSections = ["stashed", "fixed"]
                preferredSection = "pinned"
            }
            if (item.pluginFlags & 0x1000) { // force dock.
                forbiddenSections = ["stashed", "collapsable", "fixed"]
                preferredSection = "pinned"
            }
            surfacesData.push({"surfaceId": surfaceId, "delegateType": "legacy-tray-plugin", "sectionType": preferredSection, "forbiddenSections": forbiddenSections, "pluginFlags": item.pluginFlags})
        }
        // actually only for datetime plugin currently
        for (let i = 0; i < dockService.fixedPluginSurfaces.count; i++) {
            let item = dockService.fixedPluginSurfaces.get(i).shellSurface
            if (!item)
                continue
            let surfaceId = `${item.pluginId}::${item.itemKey}`
            let forbiddenSections = ["stashed", "collapsable", "pinned"]
            let preferredSection = "fixed"
            surfacesData.push({"surfaceId": surfaceId, "delegateType": "legacy-tray-plugin", "sectionType": preferredSection, "forbiddenSections": forbiddenSections, "pluginFlags": item.pluginFlags})
        }
        DDT.TraySortOrderModel.availableSurfaces = surfacesData
        Service.emitPluginsChanged()
    }
    Connections {
        target: dockService
        function onPluginSurfacesUpdated() {
            backend.refreshSurfaces()
        }
    }
}
