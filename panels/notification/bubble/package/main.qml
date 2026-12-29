// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Layouts

import org.deepin.ds 1.0
import org.deepin.ds.dock 1.0
import org.deepin.dtk 1.0

Window {
    id: root

    readonly property bool isWayland: Qt.platform.pluginName === "wayland"
    readonly property var dockMargins: {
        const dockApplet = DS.applet("org.deepin.ds.dock")
        if (!dockApplet || !root.screen || dockApplet.screenName !== root.screen.name)
            return null

        // The Wayland compositor already reserves space for an always-visible dock.
        if (root.isWayland && dockApplet.hideMode === Dock.KeepShowing)
            return null

        return dockApplet.visibleDockMargins
    }

    visible: Applet.visible
    width: 390
    height: root.screen.height
    DLayerShellWindow.layer: DLayerShellWindow.LayerOverlay
    DLayerShellWindow.anchors: DLayerShellWindow.AnchorBottom | DLayerShellWindow.AnchorRight
    DLayerShellWindow.rightMargin: root.dockMargins?.right ?? 0
    DLayerShellWindow.bottomMargin: root.dockMargins?.bottom ?? 0
    DLayerShellWindow.exclusionZone: root.isWayland ? 0 : -1
    flags: Qt.WindowDoesNotAcceptFocus
    palette: DTK.palette
    ColorSelector.family: Palette.CrystalColor
    // DWindow.windowEffect: PlatformHandle.EffectNoBorder | PlatformHandle.EffectNoShadow
    color: "transparent"
    // DWindow.windowRadius: 0
    // DWindow.enabled: false
    // DWindow.enableBlurWindow: true
    screen: Qt.application.screens[0]
    // TODO `Qt.application.screens[0]` maybe invalid, why screen is changed.
    onScreenChanged: {
        root.screen = Qt.binding(function () { return Qt.application.screens[0]})
    }

    ListView  {
        Accessible.id: "BubbleView"
        id: bubbleView
        // Close button overhang: half of 20px button height minus 2px visual offset
        // (see NotifyItemContent.qml closePlaceHolder topMargin: -height / 2 + 2)
        readonly property int closeButtonOverhang: 8
        width: root.width
        height: contentHeight
        anchors {
            right: parent.right
            bottom: parent.bottom
            rightMargin: 0
            bottomMargin: 10
        }

        // itemGeometryChanged() normally triggers forceLayoutPolish() to
        // re-layout with updated height, but it exits early when a transition
        // (add/remove/displaced) is running for the first visible item.
        // Toggle displayMarginBeginning to force forceLayoutPolish() directly,
        // bypassing the transition check.
        function requestLayoutFix() {
            var m = displayMarginBeginning
            displayMarginBeginning = m + 1
            displayMarginBeginning = m
        }

        function updateInputRegion() {
            root.DLayerShellWindow.setInputRegionRect(
                Math.ceil(bubbleView.x),
                Math.ceil(bubbleView.y - bubbleView.closeButtonOverhang),
                Math.ceil(root.width),
                Math.ceil(Math.max(10, bubbleView.contentHeight) + bubbleView.closeButtonOverhang)
            )
        }
        onContentHeightChanged: updateInputRegion()
        onHeightChanged: updateInputRegion()
        onYChanged: updateInputRegion()

        spacing: 10
        model: Applet.bubbles
        interactive: false
        verticalLayoutDirection: ListView.BottomToTop
        add: Transition {
            id: addTrans
            PropertyAnimation {
                target: addTrans.ViewTransition.item
                properties: "x"
                from: addTrans.ViewTransition.item.width
                to: 0
                duration: 600
                easing.type: Easing.OutExpo
            }
        }

        addDisplaced: Transition {
            id: addDisplacedTrans
            PropertyAnimation {
                target: addDisplacedTrans.ViewTransition.item
                properties: "x"
                to: 0
                duration: 600
                easing.type: Easing.OutExpo
            }
            PropertyAnimation {
                target: addDisplacedTrans.ViewTransition.item
                properties: "y"
                duration: 600
                easing.type: Easing.OutExpo
            }
        }

        remove: Transition {
            id: removeTrans
            ParallelAnimation {
                PropertyAnimation {
                    target: removeTrans.ViewTransition.item
                    property: "opacity"
                    to: 0
                    duration: 400
                    easing.type: Easing.OutCubic
                }
            }
        }

        removeDisplaced: Transition {
            PropertyAnimation {
                properties: "opacity,y"
                duration: 400
                easing.type: Easing.OutExpo
            }
        }

        delegate: BubbleDelegate {
            Accessible.role: Accessible.ListItem
            Accessible.id: "BubbleDelegate"
            maxCount: model.bubbleCount

            onHeightChanged: {
                if (index < 0) {
                    return
                }

                bubbleView.requestLayoutFix()
            }
        }
    }
}
