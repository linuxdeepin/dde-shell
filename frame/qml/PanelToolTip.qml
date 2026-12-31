// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Window 2.15
import org.deepin.ds 1.0
import org.deepin.dtk 1.0

Item {
    id: control

    default property alias toolTipContentItem: toolTip.contentItem
    property string text
    property alias toolTipVisible: toolTip.visible
    property var toolTipWindow: Panel.toolTipWindow
    property int toolTipX: 0
    property int toolTipY: 0
    // Set to 0 when the tooltip producer already handles the delay.
    property int showDelay: 300
    readonly property bool readyBinding: !!toolTipWindow && toolTipWindow.currentItem === control
    property bool openPending: false
    // WM_NAME, used for kwin.
    property string windowTitle: "dde-shell/paneltooltip"
    width: toolTip.width
    height: toolTip.height

    Binding {
        when: readyBinding
        target: toolTipWindow; property: "requestedWidth"
        value: toolTip.width + toolTip.leftPadding + toolTip.rightPadding
    }
    Binding {
        when: readyBinding
        target: toolTipWindow; property: "requestedHeight"
        value: toolTip.height
    }
    Binding {
        when: readyBinding
        target: toolTipWindow; property: "xOffset"
        value: control.toolTipX - (toolTip.leftPadding + toolTip.rightPadding) / 2
    }
    Binding {
        when: readyBinding
        target: toolTipWindow; property: "yOffset"
        value: control.toolTipY
    }

    function open()
    {
        if (!toolTipWindow)
            return

        if (showDelay > 0) {
            toolTipShowTimer.start()
        } else {
            toolTipShowTimer.stop()
            showToolTip()
        }
    }

    function showToolTip()
    {
        if (!toolTipWindow)
            return

        if (toolTipWindow.currentItem)
            toolTipWindow.currentItem.close()
        toolTipWindow.currentItem = control
        openPending = true
        toolTipWindow.requestUpdateGeometry()
    }

    function close()
    {
        toolTipShowTimer.stop()
        openPending = false
        if (!readyBinding)
            return

        // Keep the shared tooltip platform window and its Treeland tooltip
        // surface alive.  The tooltip role belongs to the wl_surface for its
        // entire lifetime, so destroying and recreating it is invalid.
        toolTipWindow.currentItem = null
        toolTipWindow.hide()
    }

    function hide()
    {
        close()
    }

    function finalizeOpen()
    {
        if (!toolTipWindow || !openPending || !readyBinding || toolTipWindow.currentItem !== control)
            return

        openPending = false
        toolTipWindow.title = windowTitle
        toolTipWindow.show()
    }

    onVisibleChanged: {
        if (!visible)
            close()
    }
    Component.onDestruction: {
        if (toolTip.parent !== control)
            toolTip.parent = control
        close()
    }

    Timer {
        id: toolTipShowTimer
        interval: control.showDelay
        onTriggered: control.showToolTip()
    }

    Connections {
        target: control.Window.window
        function onVisibleChanged() {
            if (!target.visible)
                control.close()
        }
    }

    Connections {
        target: toolTipWindow
        function onVisibleChanged()
        {
            if (!toolTipWindow.visible && readyBinding && toolTipWindow.currentItem === control)
                control.close()
        }
        function onUpdateGeometryFinished()
        {
            control.finalizeOpen()
        }
    }

    Control {
        id: toolTip
        visible: readyBinding
        anchors.centerIn: parent
        parent: readyBinding ? toolTipWindow.contentItem : control
        width: Math.min(implicitWidth, 400)
        font {
            family: DTK.fontManager.t8.family
            pixelSize: DTK.fontManager.t8.pixelSize
            capitalization: Font.Capitalize
        }
        contentItem: Text {
            topPadding: 4
            bottomPadding: 4
            leftPadding: 8
            rightPadding: 8

            horizontalAlignment: Text.AlignLeft
            verticalAlignment: Text.AlignVCenter
            font: toolTip.font
            wrapMode: Text.WordWrap
            text: control.text
            color: toolTip.palette.brightText
        }
    }
}
