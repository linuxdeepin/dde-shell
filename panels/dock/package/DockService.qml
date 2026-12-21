// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtWayland.Compositor
import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0

ServiceItem {
    id: backend
    property alias compositor: waylandCompositor
    property alias pluginManager: manager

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
        pluginManager?.cancelQuickInput(window)
        if (quickPanelOwner === window) {
            returnToQuickHome(window, quickEmbed)
            quickPanelOwner = null
        }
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

    WaylandCompositor {
        id: waylandCompositor
        socketName: "dockplugin"
        onCreatedChanged: if (created) Service.compositorReady()

        PluginManager {
            id: manager
            onPluginSurfaceCreated: surface => backend.updateSurface(surface, true)
            onPluginSurfaceDestroyed: surface => backend.updateSurface(surface, false)
            onRequestShutdown: type => {
                const shutdown = DS.applet("org.deepin.ds.dde-shutdown")
                if (shutdown)
                    shutdown.requestShutdown(type)
            }
        }

        PluginScaleManager {
            pluginScale: Math.round(Service.outputScale * 120)
        }
        XdgActivationManager {}
    }
}
