// SPDX-FileCopyrightText: 2025-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

import org.deepin.ds 1.0
import org.deepin.ds.dock.taskmanager 1.0
import org.deepin.dtk 1.0 as D

Item {
    id: root

    property bool active: titleLoader.active
    property string text: ""
    property color textColor: D.DTK.themeType === D.ApplicationHelper.DarkType ? "#FFFFFF" : "#000000"

    readonly property real devicePixelRatio: Panel.devicePixelRatio

    // Position in the window. Walking up the parents, unlike mapToItem(),
    // updates the binding when any of them moves.
    readonly property point scenePosition: {
        let x = 0, y = 0
        for (let item = root; item.parent; item = item.parent) {
            x += item.x
            y += item.y
        }
        return Qt.point(x, y)
    }

    function alignToPixel(value) {
        return Math.round(value * devicePixelRatio) / devicePixelRatio
    }

    // An elided title must keep the calculator's fixed width: following the
    // visible prefix would reflow the whole taskbar whenever a long title
    // changes.
    implicitWidth: {
        if (!titleLoader.active)
            return 0

        const calculator = root.TextCalculator.calculator
        if (calculator && root.TextCalculator.ellipsisWidth > 0)
            return calculator.optimalSingleTextWidth

        return titleLoader.width
    }
    implicitHeight: titleLoader.height

    TextCalculator.text: root.enabled ? root.text : ""

    Loader {
        id: titleLoader
        // With a fractional scale the title may start between two pixels. The
        // layer below would be resampled, and even text without a layer loses
        // a column of pixels half way between two.
        x: root.alignToPixel(root.scenePosition.x) - root.scenePosition.x
        y: root.alignToPixel(root.scenePosition.y) - root.scenePosition.y
        active: root.enabled && root.TextCalculator.elidedText.length > 0
        sourceComponent: Text {
            id: titleText

            text: root.TextCalculator.elidedText
            
            color: root.textColor            
            font: root.TextCalculator.calculator.font
            verticalAlignment: Text.AlignVCenter

            // The layer has to map its texture to the screen one to one.
            readonly property size pixelSize: Qt.size(Math.ceil(implicitWidth * root.devicePixelRatio),
                                                      Math.ceil(implicitHeight * root.devicePixelRatio))
            width: layer.enabled ? pixelSize.width / root.devicePixelRatio : implicitWidth
            height: layer.enabled ? pixelSize.height / root.devicePixelRatio : implicitHeight
            layer.textureSize: pixelSize
            layer.enabled: root.TextCalculator.ellipsisWidth > 0
            layer.effect: OpacityMask {
                maskSource: Rectangle {
                    id: maskRect
                    width: root.TextCalculator.ellipsisWidth
                    height: titleText.height
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 1; color: "#00FFFFFF" }
                        GradientStop { position: 0.6; color: "#FFFFFFFF" }
                    }
                }
            }
            opacity: visible ? 1.0 : 0.0
            
            Behavior on opacity {
                NumberAnimation { duration: 150 }
            }
        }
    }
}
