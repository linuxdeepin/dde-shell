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
    property alias manager: pluginManager

    Binding {
        target: DockCompositor
        property: "backend"
        value: backend
    }

    WaylandCompositor {
        id: waylandCompositor
        socketName: "dockplugin-v2"
        onCreatedChanged: if (created) Service.compositorReady()

        PluginManager {
            id: pluginManager
            onPluginSurfaceCreated: surface => DockCompositor.updateSurface(surface, true)
            onPluginSurfaceDestroyed: surface => DockCompositor.updateSurface(surface, false)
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
