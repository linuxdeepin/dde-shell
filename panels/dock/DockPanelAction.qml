// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0

// One action shared by panel-local entry points. Explicit invocations never
// fall back to another panel. Only a shortcut can use the last shown output.
Item {
    id: action
    property bool opened: false
    property Window target: null
    property bool fullscreen: false
    property int spacing: 0
    signal showRequested()
    signal hideRequested()

    property var entries: []
    property var selected: null
    property QtObject lastOutput: null
    readonly property QtObject currentPanel: selected?.panel ?? null
    readonly property Item anchor: selected?.anchor ?? null
    readonly property Window host: currentPanel?.rootObject ?? null
    readonly property string outputName: host?.screen?.name ?? ""
    readonly property bool vertical: currentPanel?.position === Dock.Left || currentPanel?.position === Dock.Right
    readonly property real thickness: host ? (vertical ? host.width : host.height) : 0

    function attach(panel, anchorItem) {
        if (panel && anchorItem && !entries.some(entry => entry.anchor === anchorItem))
            entries = entries.concat([{panel: panel, anchor: anchorItem}])
    }

    function detach(anchorItem) {
        entries = entries.filter(entry => entry.anchor && entry.anchor !== anchorItem)
        if (selected && selected.anchor === anchorItem) {
            selected = null
            hideRequested()
        }
    }

    function select(panel) {
        const live = entries.filter(entry => entry.anchor && entry.panel?.dockScreen && entry.panel.rootObject)
        const next = panel ? live.find(entry => entry.panel === panel)
                           : live.find(entry => entry.panel.dockScreen === lastOutput)
                             || live.find(entry => entry.panel.primary) || live[0]
        if (!next)
            return false
        selected = next
        showRequested()
        Qt.callLater(activate)
        return true
    }

    function toggle(panel) {
        if (!panel)
            return
        if (opened && panel === currentPanel)
            hideRequested()
        else
            select(panel)
    }

    onOpenedChanged: {
        if (!opened)
            selected = null
        else if (!selected && !select(null))
            hideRequested()
    }

    // The applet supplies its own content. Only Dock maps an anchor to an
    // output, accounts for the reserved edge and positions native windows.
    function place() {
        if (!host || !anchor || !target || !host.screen || !currentPanel.dockScreen)
            return
        const output = host.screen
        target.screen = output
        const wayland = Qt.platform.pluginName === "wayland"
        if (fullscreen) {
            if (!wayland) {
                target.x = output.virtualX
                target.y = output.virtualY
                target.width = output.width
                target.height = output.height
            }
            return
        }
        const layer = host.DLayerShellWindow
        const margin = vertical ? layer.leftMargin + layer.rightMargin : layer.topMargin + layer.bottomMargin
        const clearance = spacing + Math.max(0, thickness + margin - (wayland ? layer.exclusionZone : 0))
        const point = anchor.mapToItem(null, 0, 0)
        const length = vertical ? output.height : output.width
        const offset = (length - (vertical ? host.height : host.width)) / 2 + (vertical ? point.y : point.x)
        const along = Math.max(spacing, Math.min(offset, length - (vertical ? target.height : target.width) - spacing))
        const edge = currentPanel.position
        if (wayland) {
            const shell = target.DLayerShellWindow
            shell.anchors = (edge === Dock.Right ? DLayerShellWindow.AnchorRight : DLayerShellWindow.AnchorLeft)
                          | (edge === Dock.Bottom ? DLayerShellWindow.AnchorBottom : DLayerShellWindow.AnchorTop)
            shell.topMargin = vertical ? along : (edge === Dock.Top ? clearance : 0)
            shell.leftMargin = vertical ? (edge === Dock.Left ? clearance : 0) : along
            shell.rightMargin = edge === Dock.Right ? clearance : 0
            shell.bottomMargin = edge === Dock.Bottom ? clearance : 0
        } else {
            target.x = output.virtualX + (vertical ? (edge === Dock.Right ? output.width - target.width - clearance : clearance) : along)
            target.y = output.virtualY + (vertical ? along : (edge === Dock.Bottom ? output.height - target.height - clearance : clearance))
        }
    }

    function activate() {
        if (!opened || !currentPanel || !target || !target.visible)
            return
        place()
        target.requestActivate()
        remember()
    }
    function remember() {
        if (opened && target?.visible && host?.screen && target.screen
                && target.screen.name === host.screen.name
                && target.screen.virtualX === host.screen.virtualX && target.screen.virtualY === host.screen.virtualY)
            lastOutput = currentPanel.dockScreen
    }

    onTargetChanged: if (target) place()
    onHostChanged: if (host) place()
    Connections {
        target: action.target
        function onVisibleChanged() { if (action.target.visible) Qt.callLater(action.activate) }
        function onScreenChanged() { Qt.callLater(action.remember) }
    }
    Connections {
        target: action.host
        ignoreUnknownSignals: true
        function onDockCenterPartPosChanged() { Qt.callLater(action.place) }
        function onWidthChanged() { Qt.callLater(action.place) }
        function onHeightChanged() { Qt.callLater(action.place) }
        function onScreenChanged() { Qt.callLater(action.activate) }
    }
    Connections {
        target: action.anchor
        function onXChanged() { Qt.callLater(action.place) }
        function onYChanged() { Qt.callLater(action.place) }
    }
    Connections {
        target: action.currentPanel
        function onPositionChanged() { Qt.callLater(action.place) }
    }
}
