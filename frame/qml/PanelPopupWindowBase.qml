// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

import QtQuick 2.15
import QtQuick.Window 2.15
import org.deepin.ds 1.0
import org.deepin.dtk 1.0 as D
import org.deepin.dtk.style 1.0 as DStyle

PanelPopupWindowBase {
    id: root

    property real xOffset: 0
    property real yOffset: 0
    property int margins: 10
    property Item currentItem
    property int requestedWidth: 10
    property int requestedHeight: 10
    property bool enableDWindow: true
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

        // follow the positioning anchor's screen.
        root.screen = anchor.screen

        let bounding = Qt.rect(root.screen.virtualX + margins, root.screen.virtualY + margins,
                               root.screen.width - margins * 2, root.screen.height - margins * 2)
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
    D.DWindow.enabled: enableDWindow
    D.DWindow.windowRadius: D.DTK.platformTheme.windowRadius < 0 ? 4 : D.DTK.platformTheme.windowRadius
    D.DWindow.enableSystemResize: false
    D.DWindow.enableSystemMove: false
    D.DWindow.enableBlurWindow: enableDWindow
    // TODO set shadowOffset maunally.
    D.DWindow.shadowOffset: Qt.platform.pluginName === "xcb" ? Qt.point(0, 25) : Qt.point(0, 5)
    D.DWindow.shadowColor: D.DTK.themeType === D.ApplicationHelper.DarkType ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(0, 0, 0, 0.2)
    D.ColorSelector.family: D.Palette.CrystalColor
    color: "transparent"

    onVisibleChanged: {
        if (visible)
            resetTimer.stop()
        else
            resetTimer.restart()
    }

    Timer {
        id: resetTimer
        interval: 200
        onTriggered: {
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

    D.StyledBehindWindowBlur {
        control: parent
        anchors.fill: parent
        visible: root.enableDWindow
        function blendColorAlpha(fallback) {
            var appearance = DS.applet("org.deepin.ds.dde-appearance")
            if (!appearance || appearance.opacity < 0)
                return fallback
            return appearance.opacity
        }
        blendColor: {
            if (valid) {
                return DStyle.Style.control.selectColor(undefined,
                                                    Qt.rgba(235 / 255.0, 235 / 255.0, 235 / 255.0, blendColorAlpha(0.6)),
                                                    Qt.rgba(0, 0, 0, blendColorAlpha(85 / 255)))
            }
            return DStyle.Style.control.selectColor(undefined,
                                                DStyle.Style.behindWindowBlur.lightNoBlurColor,
                                                DStyle.Style.behindWindowBlur.darkNoBlurColor)
        }
    }
}
