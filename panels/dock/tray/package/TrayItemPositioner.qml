// SPDX-FileCopyrightText: 2024 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import org.deepin.ds 1.0
import QtQuick
import QtQuick.Controls
import org.deepin.ds.dock.tray 1.0 as DDT

Control {
    id: root
    readonly property int localIndex: Panel.showTray ? tray.visualOrder.indexOf(model.surfaceId) : index
    property bool itemVisible: {
        if (DDT.TraySortOrderModel.isUpdating) {
            return false
        }
        if (model.surfaceId === "internal/action-show-stash" || model.surfaceId === "internal/action-toggle-collapse")
            return localIndex >= 0
        if (model.sectionType === "collapsable") return !collapsed && model.visibility && model.dockVisible
        return model.sectionType !== "stashed" && model.visibility && model.dockVisible
    }
    property size visualSize: Qt.size(0, 0)

    property point visualPosition: DDT.TrayItemPositionRegister.visualPosition
    property bool isDragging: tray.actionsAlwaysVisible
    property bool animationEnable: true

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

    DDT.TrayItemPositionRegister.manager: trayLayout
    DDT.TrayItemPositionRegister.visualIndex: localIndex
    DDT.TrayItemPositionRegister.visualSize: (model.sectionType !== "stashed") ? Qt.size(width, height) : Qt.size(0, 0)
    DDT.TrayItemPositionRegister.surfaceId: model.surfaceId
    DDT.TrayItemPositionRegister.sectionType: model.sectionType

    width: visualSize.width !== 0 ? visualSize.width : trayLayout.itemVisualSize.width
    height: visualSize.height !== 0 ? visualSize.height : trayLayout.itemVisualSize.height

    x: visualPosition.x
    y: visualPosition.y
    Behavior on x {
        enabled: isHorizontal && animationEnable
        NumberAnimation { duration: 200; easing.type: collapsed || !tray.isCollapsing ? Easing.OutQuad : Easing.InQuad }
    }
    Behavior on y {
        enabled: !isHorizontal && animationEnable
        NumberAnimation { duration: 200; easing.type: collapsed || !tray.isCollapsing ? Easing.OutQuad : Easing.InQuad }
    }
    Rectangle {
        visible: dropHoverIndex >= 0 && localIndex === dropHoverIndex
            && model.sectionType !== "stashed" && model.sectionType !== "fixed"
        width: isHorizontal ? 2 : parent.width
        height: isHorizontal ? parent.height : 2
        x: isHorizontal && !dropBefore ? parent.width - width : 0
        y: !isHorizontal && !dropBefore ? parent.height - height : 0
        color: root.palette.highlight
        radius: 1
        z: 1
    }

    states: [
        State {
            when: root.itemVisible
            PropertyChanges { target: root; opacity: 1.0 }
            PropertyChanges { target: root; scale: 1.0 }
            PropertyChanges { target: root; visible: true }
        },
        State {
            name: "item-invisible"
            when: !root.itemVisible
            PropertyChanges { target: root; opacity: 0 }
            PropertyChanges { target: root; scale: 0.2 }
        }
    ]
    transitions: [
        Transition {
            to: "item-invisible"
            SequentialAnimation {
                NumberAnimation { properties: "opacity,scale"; easing.type: Easing.OutQuad; duration: 200 }
                PropertyAction { target: root; property: "visible"; value: false }
                PropertyAction { target: tray; property: "isCollapsing"; value: false }
            }
        },
        Transition {
            SequentialAnimation {
                NumberAnimation { properties: "opacity,scale"; easing.type: Easing.InQuad; duration: 200 }
                PropertyAction { target: tray; property: "isCollapsing"; value: false }
            }
        }
    ]
}
