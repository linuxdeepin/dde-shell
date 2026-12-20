// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtWayland.Compositor
import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0

Item {
    id: backend
    property alias compositor: waylandCompositor
    property alias manager: pluginManager
    property var panels: []
    readonly property var owner: panels.find(window => window && window.dockPanel.compatibility) || null

    function attach(window) {
        if (!panels.includes(window))
            panels = panels.concat([window])
    }

    function detach(window) {
        panels = panels.filter(other => other && other !== window)
    }

    Binding {
        target: DockCompositor
        property: "backend"
        value: backend
    }

    WaylandCompositor {
        id: waylandCompositor
        socketName: "dockplugin-v2"
        onCreatedChanged: if (created) appletService.compositorReady()

        PluginManager {
            id: pluginManager
            onPluginSurfaceCreated: surface => DockCompositor.updateSurface(surface, true)
            onPluginSurfaceDestroyed: surface => DockCompositor.updateSurface(surface, false)
            onPluginPopupCreated: popup => {
                // Only origin-less external activation may use the compatibility panel.
                const target = popup.panelWindow || backend.owner
                if (!target || !backend.panels.includes(target)
                        || (popup.popupType === Dock.TrayPopupTypeEmbed && popup.panelWindow
                            && DockCompositor.quickPanelOwner !== target.dockPanel)) {
                    popup.close()
                    return
                }
                target.dockPanel.popupCreated(popup)
            }
            onRequestShutdown: type => {
                const shutdown = DS.applet("org.deepin.ds.dde-shutdown")
                if (shutdown)
                    shutdown.requestShutdown(type)
            }
            onPluginCloseQuickPanelPopup: panel => {
                if (panel && backend.panels.includes(panel) && DockCompositor.quickPanelOwner === panel.dockPanel)
                    panel.dockPanel.popupClosed()
            }
            onMoveXEmbedWindowRequested: (wid, pluginId, itemKey, dx, dy, anchor, source) => {
                if (!backend.panels.includes(source) || !source.dockPanel.moveXEmbedWindow(wid, dx, dy, anchor))
                    pluginManager.notifyXEmbedWindowMoveResult(wid, false)
            }
        }

        PluginScaleManager {
            pluginScale: Math.round(backend.panelScale * 120)
        }
        XdgActivationManager {}
    }

    // Legacy clients receive a single geometry. Render shared buffers at the
    // highest participating output scale so secondary views stay sharp.
    readonly property real panelScale: panels.reduce((scale, window) => Math.max(scale, window.dockPanel.devicePixelRatio), 1)
    // A replacement panel can take a frame to attach. Do not publish default
    // color, edge or dimensions during that handoff.
    Binding {
        target: pluginManager
        property: "dockColorTheme"
        when: !!backend.owner
        restoreMode: Binding.RestoreNone
        value: backend.owner?.dockPanel.colorTheme
    }
    Binding {
        target: pluginManager
        property: "dockPosition"
        when: !!backend.owner
        restoreMode: Binding.RestoreNone
        value: backend.owner?.positionForAnimation
    }
    Binding {
        target: pluginManager
        property: "dockSize"
        when: !!backend.owner
        restoreMode: Binding.RestoreNone
        value: backend.owner?.compositorSize
    }
    Binding {
        target: pluginManager
        property: "fashionMode"
        when: !!backend.owner
        restoreMode: Binding.RestoreNone
        value: backend.owner?.fashionDock.enabled
    }
}
