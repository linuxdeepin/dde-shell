// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.deepin.ds.dock 1.0

Item {
    id: backend
    readonly property var compositor: DockCompositor.compositor
    property var panels: []
    readonly property var owner: panels.find(window => window && window.dockPanel.compatibility) || null

    function attach(window) {
        if (!panels.includes(window))
            panels = panels.concat([window])
    }

    function detach(window) {
        panels = panels.filter(other => other && other !== window)
    }

    function moveXEmbed(wid, dx, dy, anchor, source) {
        return panels.includes(source) && source.dockPanel.moveXEmbedWindow(wid, dx, dy, anchor)
    }

    Component.onCompleted: {
        DockCompositor.moveXEmbedWindowHandler = backend.moveXEmbed
        if (compositor.created)
            appletService.compositorReady()
    }
    Component.onDestruction: DockCompositor.moveXEmbedWindowHandler = null
    Connections {
        target: backend.compositor
        function onCreatedChanged() { if (backend.compositor.created) appletService.compositorReady() }
    }

    // Legacy clients receive a single geometry. Render shared buffers at the
    // highest participating output scale so secondary views stay sharp.
    Binding {
        target: DockCompositor
        property: "panelScale"
        value: backend.panels.reduce((scale, window) => Math.max(scale, window.dockPanel.devicePixelRatio), 1)
    }
    Binding {
        target: DockCompositor
        property: "dockColorTheme"
        when: !!backend.owner
        value: backend.owner?.dockPanel.colorTheme
    }
    Binding {
        target: DockCompositor
        property: "dockPosition"
        when: !!backend.owner
        value: backend.owner?.positionForAnimation
    }
    Binding {
        target: DockCompositor
        property: "dockSize"
        when: !!backend.owner
        value: backend.owner?.compositorSize
    }
    Binding {
        target: DockCompositor
        property: "fashionMode"
        when: !!backend.owner
        value: backend.owner?.fashionDock.enabled
    }
}
