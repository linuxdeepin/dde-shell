// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick 2.15
import org.deepin.ds.dock 1.0

Item {
    id: root

    required property int targetAlignment
    required property real windowContentWidth
    required property Item dockContent
    required property Item contentLayout
    required property Item iconContainer
    property bool animationAllowed: false
    // The layout may keep an intermediate alignment until the transition finishes.
    property int effectiveAlignment: targetAlignment
    property bool transitionActive: false
    property bool involvesCenteredMode: false
    property real iconMovementProgress: 0
    property real widthExpansionProgress: 0
    property bool componentInitialized: false
    property real windowProgress: 0
    property bool waitingForResize: false

    property real expandedDockWidth: 0
    property real fashionDockWidth: 0
    property real trailingAreaWidth: 0
    property real leftAlignedIconX: 0
    property real initialContentWidth: 0
    property real initialLayoutWidth: 0
    property real initialIconX: 0
    readonly property real compactDockWidth: targetAlignment === Dock.FashionAlignment
        ? fashionDockWidth : initialContentWidth
    readonly property real transitionLayoutWidth: targetAlignment === Dock.CenterAlignment ? expandedDockWidth
        : (targetAlignment === Dock.FashionAlignment
            ? Math.max(0, compactDockWidth - trailingAreaWidth) : initialLayoutWidth)
    readonly property int animatedDockWidth: Math.max(1, Math.round(compactDockWidth
        + (expandedDockWidth - compactDockWidth) * widthExpansionProgress))
    // Match the integer centering used by the X11 layer shell for odd widths.
    function centeredX(width) {
        return Math.floor((expandedDockWidth - width) / 2)
    }
    readonly property real iconTranslationX: {
        if (!transitionActive)
            return 0
        // Compensate for the moving left edge of the centered content.
        const contentOriginOffset = centeredX(compactDockWidth) - centeredX(dockContent.width)
        // Leaving fashion mode can remove the leading applet before the first frame.
        const fashionIconX = targetAlignment === Dock.FashionAlignment ? iconContainer.x : initialIconX
        const centeredIconX = involvesCenteredMode && targetAlignment === Dock.FashionAlignment
            ? initialIconX : iconContainer.x
        const iconTravelDistance = (involvesCenteredMode ? centeredIconX : leftAlignedIconX)
            - fashionIconX - centeredX(compactDockWidth)
        const layoutOriginOffset = fashionIconX - iconContainer.x
        return contentOriginOffset + layoutOriginOffset
            + iconTravelDistance * (involvesCenteredMode ? widthExpansionProgress : iconMovementProgress)
    }
    // Expand the X11 surface during the first 400 ms, shrink it during the
    // last 400 ms. Leave room for the old frame until the next one is painted.
    readonly property int animatedWindowWidth: Math.max(animatedDockWidth, Math.round(compactDockWidth
        + (expandedDockWidth - compactDockWidth) * windowProgress))
    readonly property bool contentWidthSettled: Math.abs(windowContentWidth - animatedDockWidth) <= 1

    // Capture the current geometry before changing any visual bindings.
    signal transitionPreparing()

    function finishTransition() {
        modeSwitchAnimation.stop()
        effectiveAlignment = targetAlignment
        transitionActive = false
        waitingForResize = false
    }

    function finishAfterResize() {
        if (waitingForResize && contentWidthSettled)
            finishTransition()
    }

    onContentWidthSettledChanged: {
        // Do not change the requested window width from inside its own resize notification.
        if (waitingForResize && contentWidthSettled)
            Qt.callLater(finishAfterResize)
    }

    onTargetAlignmentChanged: {
        if (!componentInitialized)
            return

        const leavingFashionMode = effectiveAlignment === Dock.FashionAlignment
            && (targetAlignment === Dock.LeftAlignment || targetAlignment === Dock.CenterAlignment)
        const enteringFashionMode = (effectiveAlignment === Dock.LeftAlignment || effectiveAlignment === Dock.CenterAlignment)
            && targetAlignment === Dock.FashionAlignment
        if (!transitionActive && animationAllowed && (leavingFashionMode || enteringFashionMode)) {
            involvesCenteredMode = (enteringFashionMode ? effectiveAlignment : targetAlignment) === Dock.CenterAlignment
            transitionPreparing()
            initialContentWidth = dockContent.width
            initialLayoutWidth = contentLayout.width
            initialIconX = iconContainer.x
            iconMovementProgress = enteringFashionMode ? 1 : 0
            widthExpansionProgress = enteringFashionMode ? 1 : 0
            windowProgress = widthExpansionProgress
            transitionActive = true
            // Use the normal destination layout for centered mode, and the
            // compact layout for transitions involving classic mode.
            effectiveAlignment = targetAlignment === Dock.CenterAlignment ? Dock.CenterAlignment : Dock.FashionAlignment
            modeSwitchAnimation.start()
        } else {
            finishTransition()
        }
    }

    onAnimationAllowedChanged: {
        if (!animationAllowed && transitionActive)
            finishTransition()
    }

    Component.onCompleted: {
        effectiveAlignment = targetAlignment
        componentInitialized = true
    }

    ParallelAnimation {
        id: modeSwitchAnimation
        SequentialAnimation {
            PauseAnimation { duration: root.targetAlignment === Dock.FashionAlignment ? 200 : 0 }
            NumberAnimation {
                target: root
                property: "windowProgress"
                to: root.targetAlignment === Dock.FashionAlignment ? 0 : 1
                duration: 400
                easing.type: Easing.InOutSine
            }
        }
        NumberAnimation {
            target: root
            property: "widthExpansionProgress"
            to: root.targetAlignment === Dock.FashionAlignment ? 0 : 1
            duration: 600
            easing.type: Easing.InOutCubic
        }
        SequentialAnimation {
            // Classic icons follow expansion after 200 ms; contraction starts together.
            PauseAnimation {
                duration: root.targetAlignment === Dock.FashionAlignment || root.involvesCenteredMode ? 0 : 200
            }
            NumberAnimation {
                target: root
                property: "iconMovementProgress"
                to: root.targetAlignment === Dock.FashionAlignment || root.targetAlignment === Dock.CenterAlignment ? 0 : 1
                duration: root.involvesCenteredMode ? 0 : 400
                easing.type: Easing.InOutCubic
            }
        }
        // Keep coordinate compensation until the window reaches the final width.
        onFinished: {
            root.waitingForResize = true
            root.finishAfterResize()
        }
    }
}
