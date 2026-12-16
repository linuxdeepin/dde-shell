// SPDX-FileCopyrightText: 2025-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

import org.deepin.ds.dock.taskmanager 1.0
import org.deepin.dtk 1.0 as D

Item {
    id: root

    property bool active: titleLoader.active
    property string text: ""
    property color textColor: D.DTK.themeType === D.ApplicationHelper.DarkType ? "#FFFFFF" : "#000000"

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
        active: root.enabled && root.TextCalculator.elidedText.length > 0
        sourceComponent: Text {
            id: titleText

            text: root.TextCalculator.elidedText
            
            color: root.textColor            
            font: root.TextCalculator.calculator.font
            verticalAlignment: Text.AlignVCenter
                    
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
