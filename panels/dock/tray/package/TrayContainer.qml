// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/*
## Design Overview

The tray area follows the following design:
.___.
| O |
.___.
  v
_________________________________________
 [.] (@) (@) [>] (%) (%) [=] [%] [12:34]

[.]: Tray popup action (to show stashed icons)
(@): Collapsable tray icons
[>]: Collapse action icon
(%): Pinned tray icons
[=]: Quick settings panel action icon
[%]: Fixed tray plugins
[12:34]: Date-time plugin (one of the fixed tray plugins)

## Implementation Overview

Dock plugins are categorized as 4 types:

1. Stashed Trays
2. Collapsable Trays
3. Pinned Trays (can still drag to re-arrange or put to stased or collapsable area)
4. Fixed Trays (cannot drag, or declared as fixed)

We'll need a class (TraySortOrderModel) dedicated to load/save tray icon sort order.
Such model store the positions of all known tray items. The sort order is reflected
as a property instead of the item index of the model, and is intended to use together
with a/multple proxy model(s).

class TraySortOrderModel {
property:
    collapsed: bool, get, set
roles:
    pluginId: string
    visiblity: bool // can be used for filtering
    sectionType: enum {
        tray-action // sort not involved by section type
        stashed
        collapsable
        pinned
        fixed
    }
    visualIndex: int // global sort order, calculated by the model from C++ side, can be duplicated, cannot have gap number
    delegateType: enum { // for DelegateChooser
        legacy-tray-plugin
        action-show-stash
        action-toggle-collapse
        action-toggle-quick-settings
        dummy // test-only, id as icon name
    }
    // The panel owns its hover preview. Only a validated drop changes this model.
}
*/

import org.deepin.ds 1.0
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt.labs.platform 1.1 as LP
import org.deepin.ds.dock.tray 1.0 as DDT

Item {
    id: root
    Accessible.id: "TrayContainer_Item"

    required property var model

    property string color: "red"
    property bool collapsed: false
    property bool isHorizontal: true

    readonly property int itemVisualSize: trayLayout.itemVisualSize.width
    readonly property int itemSpacing: trayLayout.itemSpacing
    readonly property int itemPadding: trayLayout.itemPadding

    property int trayHeight: 50
    property size containerSize: trayLayout.visualSize
    property bool isDragging: tray.actionsAlwaysVisible
    property bool animationEnable: true
    readonly property bool sizeAnimationRunning: widthAnimation.running || heightAnimation.running
    // visiualIndex default value is -1
    property int dropHoverIndex: -1
    property bool dropBefore: false
    required property var surfaceAcceptor
    readonly property bool isDropping: dropArea.containsDrag
    // 拖拽成功移入 stash 时的回调（命中 action-show-stash），由 tray.qml 传入
    property var onStashDropSucceeded: null

    onIsDraggingChanged: {
        animationEnable = !isDragging
        animationEnableTimer.start()
    }

    Timer {
        id: animationEnableTimer
        interval: 10
        repeat: false
        onTriggered: {
            animationEnable = true
        }
    }

    implicitWidth: width
    width: containerSize.width
    implicitHeight: height
    height: containerSize.height

    Behavior on width {
        enabled: animationEnable
        NumberAnimation {
            id: widthAnimation
            duration: 200
            easing.type: collapsed || !tray.isCollapsing ? Easing.OutQuad : Easing.InQuad
        }
    }

    Behavior on height {
        enabled: animationEnable
        NumberAnimation {
            id: heightAnimation
            duration: 200
            easing.type: collapsed || !tray.isCollapsing ? Easing.OutQuad : Easing.InQuad
        }
    }

    // Delegates
    TrayItemDelegateChooser {
        Accessible.id: "TrayContainer_Pane"
        id: trayItemDelegateChooser
        isHorizontal: root.isHorizontal
        collapsed: root.collapsed
        itemPadding: root.itemPadding
        surfaceAcceptor: root.surfaceAcceptor
        disableInputEvents: root.isDropping
    }

    // debug
    Rectangle {
        color: root.color
        anchors.fill: parent
    }

    DropArea {
        enabled: Panel.showTray
        id: dropArea
        anchors.fill: parent
        keys: ["text/x-dde-shell-tray-dnd-surfaceId"]
        property string surfaceId
        property string originalSection
        property string targetId
        property string targetSection

        function clearHover() {
            dropHoverIndex = -1
            targetId = ""
            surfaceId = ""
            tray.actionsAlwaysVisible = false
        }

        function preview(event) {
            const hit = trayLayout.itemIndexByPoint(Qt.point(event.x, event.y))
            targetId = tray.visualOrder[hit.index] || ""
            targetSection = DDT.TraySortOrderModel.sectionForSurface(targetId)
            dropBefore = hit.isBefore
            dropHoverIndex = targetId ? hit.index : -1
        }

        onEntered: function (event) {
            surfaceId = event.getDataAsString("text/x-dde-shell-tray-dnd-surfaceId")
            originalSection = DDT.TraySortOrderModel.sectionForSurface(surfaceId)
            const quick = event.getDataAsString("text/x-dde-shell-tray-dnd-source") === "quickPanel"
            event.accepted = !!originalSection && originalSection !== "fixed"
                && (!quick || !DDT.TraySortOrderModel.isDisplayedSurface(surfaceId))
                && DDT.TraySortOrderModel.isDockVisible(surfaceId)
            if (event.accepted) {
                tray.actionsAlwaysVisible = true
                preview(event)
            }
        }

        onPositionChanged: function (event) {
            preview(event)
        }

        onDropped: function (event) {
            const hit = trayLayout.itemIndexByPoint(Qt.point(event.x, event.y))
            event.accepted = enabled && !!targetId && hit.index === dropHoverIndex
                && surfaceId === event.getDataAsString("text/x-dde-shell-tray-dnd-surfaceId")
                && targetId === tray.visualOrder[hit.index]
                && targetSection === DDT.TraySortOrderModel.sectionForSurface(targetId)
                && originalSection === DDT.TraySortOrderModel.sectionForSurface(surfaceId)
                && DDT.TraySortOrderModel.dropOnSurface(surfaceId, targetId, hit.isBefore)
            if (event.accepted && targetId === "internal/action-show-stash" && onStashDropSucceeded)
                onStashDropSucceeded()
            clearHover()
        }

        onExited: clearHover()
        onEnabledChanged: if (!enabled && surfaceId) clearHover()
        Component.onDestruction: if (surfaceId) clearHover()
    }

    readonly property int displayCount: items.count
    Repeater {
        id: items
        anchors.fill: parent
        model: root.model
        delegate: trayItemDelegateChooser
    }
}
