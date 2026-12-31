// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

import QtQuick 2.15
import QtQuick.Window 2.15
import org.deepin.ds 1.0
import org.deepin.dtk 1.0 as D

PopupWindow {
    id: root

    property real xOffset: 0
    property real yOffset: 0
    property int margins: 10
    property Item currentItem
    property int requestedWidth: 10
    property int requestedHeight: 10
    property bool reusePlatformWindow: true
    property bool geometryUpdatePending: false
    property bool geometryUpdateQueued: false
    readonly property var positionAnchor: root.anchorWindow ? root.anchorWindow : root.transientParent
    signal requestUpdateGeometry()
    signal updateGeometryFinished()

    // order to update screen and (x,y)
    property var updateGeometryer : function updateGeometry()
    {
        if (root.requestedWidth <= 10 || root.requestedHeight <= 10) {
            root.width = root.requestedWidth;
            root.height = root.requestedHeight;
            return;
        }

        const anchor = root.positionAnchor
        if (!anchor)
            return

        const targetScreen = anchor.screen
        if (!targetScreen)
            return

        // A platform window must keep the same screen while it is visible.
        // Changing QWindow::screen on a mapped Wayland window destroys and
        // recreates the platform window.  The compositor positions popups via
        // xdg-shell/layer-shell geometry updates, so only select the screen
        // while the shared window is hidden.
        if (!root.visible && root.screen !== targetScreen)
            root.screen = targetScreen

        let bounding = Qt.rect(targetScreen.virtualX + margins, targetScreen.virtualY + margins,
                               targetScreen.width - margins * 2, targetScreen.height - margins * 2)
        let pos = Qt.point(anchor.x + xOffset, anchor.y + yOffset)
        let newX = selectValue(pos.x, bounding.left, bounding.right - root.requestedWidth)
        let newY = selectValue(pos.y, bounding.top, bounding.bottom - root.requestedHeight)

        root.setWindowGeometry(newX, newY, root.requestedWidth, root.requestedHeight)
    }

    function selectValue(value, min, max) {
        // wayland do not need to be limitted in the screen, this has been done by compositor
        if (Qt.platform.pluginName === "wayland")
            return value

        if (value < min)
            return min
        if (value > max)
            return max

        return value
    }

    // FIXME: The contentItem of QQuickWindow originally maintains the same size as the Window in the resizeEvent of QQuickWindow,
    // but there will be inconsistencies under Wayland. Maybe it is a bug of QtWayland.
    Binding {
        target: root.contentItem
        property: "width"
        value: root.width
    }

    Binding {
        target: root.contentItem
        property: "height"
        value: root.height
    }

    width: 10
    height: 10
    flags: (Qt.platform.pluginName === "xcb" ?  (Qt.Tool | Qt.WindowStaysOnTopHint | Qt.X11BypassWindowManagerHint) : Qt.Popup)
    font: D.DTK.fontManager.t6
    D.ColorSelector.family: D.Palette.CrystalColor
    color: "transparent"

    onVisibleChanged: {
        if (visible)
            resetTimer.stop()
        else
            resetTimer.restart()
    }
    onCurrentItemChanged: {
        // A new open request can arrive while the previous hide reset timer
        // is still pending.  Do not let that stale timer clear the new item.
        if (root.currentItem)
            resetTimer.stop()
    }

    Timer {
        id: resetTimer
        interval: 200
        onTriggered: {
            if (root.visible)
                return
            root.currentItem = null
            root.requestedWidth = 10
            root.requestedHeight = 10
            root.width = 10
            root.height = 10
            DS.closeChildrenWindows(root)
        }
    }

    Connections {
        target: root.positionAnchor
        function onScreenChanged()
        {
            requestUpdateGeometry()
        }
        function onYChanged()
        {
            requestUpdateGeometry()
        }
        function onXChanged()
        {
            requestUpdateGeometry()
        }
    }

    Connections {
        target: root.Screen
        function onDesktopAvailableHeightChanged()
        {
            requestUpdateGeometry()
        }
        function onDesktopAvailableWidthChanged()
        {
            requestUpdateGeometry()
        }
    }

    onRequestedHeightChanged: {
        requestUpdateGeometry()
    }
    onRequestedWidthChanged: {
        requestUpdateGeometry()
    }
    onXOffsetChanged: requestUpdateGeometry()
    onYOffsetChanged: requestUpdateGeometry()

    onRequestUpdateGeometry: {
        if (!updateGeometryer)
            return
        if (geometryUpdatePending) {
            geometryUpdateQueued = true
            return
        }

        geometryUpdatePending = true
        Qt.callLater(function () {
            geometryUpdatePending = false
            try {
                updateGeometryer()
            } finally {
                updateGeometryFinished()
            }
            if (geometryUpdateQueued) {
                geometryUpdateQueued = false
                requestUpdateGeometry()
            }
        })
    }
}
