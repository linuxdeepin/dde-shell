// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0

ServiceItem {
    Binding {
        target: DockCompositor
        property: "pluginScale"
        value: Math.round(Service.outputScale * 120)
        restoreMode: Binding.RestoreNone
    }

    Connections {
        target: DockCompositor.compositor
        function onCreatedChanged() {
            if (target.created)
                Service.compositorReady()
        }

        // The singleton may already be listening when this service starts.
        Component.onCompleted: {
            if (target.created)
                Service.compositorReady()
        }
    }

    Connections {
        target: DockCompositor.pluginManager
        function onRequestShutdown(type) {
            const shutdown = DS.applet("org.deepin.ds.dde-shutdown")
            if (shutdown)
                shutdown.requestShutdown(type)
        }
    }
}
