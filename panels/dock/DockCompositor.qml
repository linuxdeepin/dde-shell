// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

pragma Singleton

import QtQuick
import org.deepin.ds.dock 1.0

Item {
    id: dockCompositor

    // Views use this shared surface index without creating a Wayland server.
    property QtObject backend: null
    readonly property var compositor: backend?.compositor ?? null
    readonly property var pluginManager: backend?.manager ?? null

    property QtObject quickPanelOwner: null
    property QtObject quickEmbed: null

    function updateSurfaceGeometry(panel, surface, rect, anchor) {
        if (!panel?.rootObject || !surface)
            return
        if (anchor)
            surface.setAnchorWindow(anchor.Window.window)
        surface.updatePluginGeometry(rect, panel.rootObject)
    }

    function globalPosition(anchor, point) {
        const view = anchor.Window.window
        return view ? Qt.point(point.x + view.x, point.y + view.y) : Qt.point(0, 0)
    }

    function switchQuickPanel(panel) {
        if (quickPanelOwner === panel)
            return
        if (quickPanelOwner)
            pluginManager?.cancelQuickInput(quickPanelOwner.rootObject)
        if (quickEmbed && !quickEmbed.moveToPanel(panel.rootObject)) {
            quickEmbed.close()
            quickEmbed = null
        }
        quickPanelOwner = panel
    }

    function returnToQuickHome(panel, embed) {
        if (panel !== quickPanelOwner || embed !== quickEmbed)
            return
        pluginManager?.cancelQuickInput(panel.rootObject)
        quickEmbed = null
        if (embed)
            embed.close()
    }

    function releaseQuickPanel(panel) {
        pluginManager?.cancelQuickInput(panel.rootObject)
        if (quickPanelOwner === panel) {
            returnToQuickHome(panel, quickEmbed)
            quickPanelOwner = null
        }
    }

    function notifyXEmbedWindowMoveResult(wid, success) {
        pluginManager?.notifyXEmbedWindowMoveResult(wid, success)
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
            if (surfaceId === `${item.pluginId}::${item.itemKey}`) {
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

    function closeShellSurface(shellSurface)
    {
        if (shellSurface) {
            shellSurface.close()
        }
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
