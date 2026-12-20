// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0
import org.deepin.ds.dock.tray 1.0 as DDT

Item {
    id: backend
    readonly property string quickpanelTrayItemPluginId: "sound"
    readonly property var filterTrayPlugins: [quickpanelTrayItemPluginId]

    Component.onCompleted: {
        appletService.orderModel = DDT.TraySortOrderModel
        appletService.trayPluginModel = DockCompositor.trayPluginSurfaces
        appletService.quickPluginModel = DockCompositor.quickPluginSurfaces
        appletService.fixedPluginModel = DockCompositor.fixedPluginSurfaces
        refreshSurfaces()
    }

    function refreshSurfaces() {
        let surfacesData = []
        for (let i = 0; i < DockCompositor.trayPluginSurfaces.count; i++) {
            let item = DockCompositor.trayPluginSurfaces.get(i).shellSurface
            if (filterTrayPlugins.indexOf(item.pluginId) >= 0)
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
        for (let i = 0; i < DockCompositor.fixedPluginSurfaces.count; i++) {
            let item = DockCompositor.fixedPluginSurfaces.get(i).shellSurface
            let surfaceId = `${item.pluginId}::${item.itemKey}`
            let forbiddenSections = ["stashed", "collapsable", "pinned"]
            let preferredSection = "fixed"
            surfacesData.push({"surfaceId": surfaceId, "delegateType": "legacy-tray-plugin", "sectionType": preferredSection, "forbiddenSections": forbiddenSections, "pluginFlags": item.pluginFlags})
        }
        DDT.TraySortOrderModel.availableSurfaces = surfacesData
        appletService.emitPluginsChanged()
    }
    Connections {
        target: DockCompositor
        function onPluginSurfacesUpdated() {
            backend.refreshSurfaces()
        }

        function onRequestShutdown(type) {
            var shutdown = DS.applet("org.deepin.ds.dde-shutdown")
            if (shutdown) {
                shutdown.requestShutdown(type)
            } else {
                console.warn("shutdown applet not found")
            }
        }
    }
}
