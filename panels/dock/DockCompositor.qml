// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

pragma Singleton

import QtQuick
import org.deepin.ds.dock 1.0

Item {
    id: dockCompositor

    // The shared QML engine outlives individual Dock services.
    property QtObject backend: null
    readonly property QtObject compositor: backend?.compositor ?? null
    readonly property QtObject pluginManager: backend?.pluginManager ?? null

    onBackendChanged: {
        quickPanelOwner = null
        quickEmbed = null
        trayPluginSurfaces.clear()
        quickPluginSurfaces.clear()
        fixedPluginSurfaces.clear()
        cardPluginSurfaces.clear()
        pluginSurfacesUpdated()
    }

    Connections {
        target: dockCompositor.pluginManager
        function onPluginSurfaceCreated(surface) { dockCompositor.updateSurface(surface, true) }
        function onPluginSurfaceDestroyed(surface) { dockCompositor.updateSurface(surface, false) }
    }

    property QtObject quickPanelOwner: null
    property QtObject quickEmbed: null

    function updateSurfaceGeometry(window, surface, rect, anchor) {
        if (!window || !surface)
            return
        if (anchor)
            surface.setAnchorWindow(anchor.Window.window)
        surface.updatePluginGeometry(rect, window)
    }

    function globalPosition(anchor, point) {
        const view = anchor.Window.window
        return view ? Qt.point(point.x + view.x, point.y + view.y) : Qt.point(0, 0)
    }

    function switchQuickPanel(window) {
        if (quickPanelOwner === window)
            return
        if (quickPanelOwner)
            pluginManager?.cancelQuickInput(quickPanelOwner)
        if (quickEmbed && !quickEmbed.moveToPanel(window)) {
            quickEmbed.close()
            quickEmbed = null
        }
        quickPanelOwner = window
    }

    function returnToQuickHome(window, embed) {
        if (window !== quickPanelOwner || embed !== quickEmbed)
            return
        pluginManager?.cancelQuickInput(window)
        quickEmbed = null
        if (embed)
            embed.close()
    }

    function releaseQuickPanel(window) {
        if (quickPanelOwner !== window) {
            pluginManager?.cancelQuickInput(window)
            return
        }
        returnToQuickHome(window, quickEmbed)
        quickPanelOwner = null
    }

    function sendRightClickForSurface() {
        pluginManager?.sendRightClickForSurface()
    }

    property ListModel trayPluginSurfaces: ListModel {}
    property ListModel quickPluginSurfaces: ListModel {}
    property ListModel fixedPluginSurfaces: ListModel {}
    property ListModel cardPluginSurfaces: ListModel {}

    signal pluginSurfacesUpdated()

    function registerDockPluginSurface(model, source) {
        for (let i = 0; i < model.count; ++i) {
            const old = model.get(i).shellSurface
            if (old && old.pluginId === source.pluginId && old.itemKey === source.itemKey) {
                model.setProperty(i, "shellSurface", source)
                return
            }
        }
        model.append({shellSurface: source})
    }

    function removeDockPluginSurface(model, object) {
        for (var i = 0; i < model.count; ++i) {
            if (object === model.get(i).shellSurface) {
                model.remove(i)
                break
            }
        }
    }

    function findSurfaceFromModel(model, surfaceId) {
        for (var i = 0; i < model.count; ++i) {
            let item = model.get(i).shellSurface
            if (item && surfaceId === `${item.pluginId}::${item.itemKey}`) {
                return item
            }
        }
        return null
    }

    function findSurface(surfaceId) {
        let ret = findSurfaceFromModel(trayPluginSurfaces, surfaceId)
        if (ret === null) ret = findSurfaceFromModel(quickPluginSurfaces, surfaceId)
        if (ret === null) ret = findSurfaceFromModel(fixedPluginSurfaces, surfaceId)
        if (ret === null) ret = findSurfaceFromModel(cardPluginSurfaces, surfaceId)
        return ret
    }

    function updatePopupMinHeight(height)
    {
        pluginManager?.setPopupMinHeight(height)
    }

    function modelFor(type) {
        switch (type) {
        case Dock.Tray: return trayPluginSurfaces
        case Dock.Quick: return quickPluginSurfaces
        case Dock.Fixed: return fixedPluginSurfaces
        case Dock.Card: return cardPluginSurfaces
        default: return null
        }
    }

    function updateSurface(surface, added) {
        const model = modelFor(surface.pluginType)
        if (!model)
            return
        if (added)
            registerDockPluginSurface(model, surface)
        else
            removeDockPluginSurface(model, surface)
        pluginSurfacesUpdated()
    }
}
