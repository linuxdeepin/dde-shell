// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.deepin.dtk 1.0
import org.deepin.dtk.style 1.0 as DStyle
import org.deepin.ds 1.0
import org.deepin.ds.notification
import org.deepin.ds.notificationcenter

Window {
    id: root
    
    // 获取dock所在的屏幕
    function getDockScreen() {
        let dockApplet = DS.applet("org.deepin.ds.dock")
        if (!dockApplet) {
            return Qt.application.screens[0]
        }
        
        let dockScreenName = dockApplet.screenName
        
        // 遍历所有屏幕，找到与dock屏幕名称匹配的屏幕
        for (let i = 0; i < Qt.application.screens.length; i++) {
            if (Qt.application.screens[i].name === dockScreenName) {
                return Qt.application.screens[i]
            }
        }
        
        // 如果没有找到匹配的屏幕，返回默认屏幕
        return Qt.application.screens[0]
    }
    
    function windowMargin(position) {
        let dockApplet = DS.applet("org.deepin.ds.dock")
        if (!dockApplet)
            return 0

        const output = root.screen
        if (!output || dockApplet.screenName !== output.name || dockApplet.position !== position)
            return 0

        // Only the offset relative to the screen origin is in device pixels.
        const rect = dockApplet.frontendWindowRect
        const dpr = output.devicePixelRatio
        const x = (rect.x - output.virtualX) / dpr
        const y = (rect.y - output.virtualY) / dpr
        const width = rect.width / dpr
        const height = rect.height / dpr
        if (width <= 0 || height <= 0 || x >= output.width || y >= output.height
                || x + width <= 0 || y + height <= 0)
            return 0

        // The position can change before the rectangle leaves the previous edge.
        switch (position) {
        case 0: // Top
            return width >= height && y < output.height / 2 ? Math.round(y + height) : 0
        case 1: // Right
            return height >= width && x > output.width / 2 ? Math.round(output.width - x) : 0
        case 2: // Bottom
            return width >= height && y > output.height / 2 ? Math.round(output.height - y) : 0
        }
        return 0
    }

    function layerShellMargin(position) {
        if (Qt.platform.pluginName === "wayland")
            return 0

        return windowMargin(position)
    }

    // visible: true
    visible: Panel.visible
    flags: Qt.Window | Qt.FramelessWindowHint

    property int contentPadding: 10
    width: NotifyStyle.contentItem.width + contentPadding * 2
    // height: 800
    DLayerShellWindow.layer: DLayerShellWindow.LayerOverlay
    DLayerShellWindow.anchors: DLayerShellWindow.AnchorRight | DLayerShellWindow.AnchorTop | DLayerShellWindow.AnchorBottom
    DLayerShellWindow.topMargin: layerShellMargin(0) + contentPadding
    DLayerShellWindow.rightMargin: layerShellMargin(1) + contentPadding
    DLayerShellWindow.bottomMargin: layerShellMargin(2) + contentPadding
    DLayerShellWindow.exclusionZone: Qt.platform.pluginName === "wayland" ? 0 : -1
    DLayerShellWindow.keyboardInteractivity: DLayerShellWindow.KeyboardInteractivityOnDemand
    palette: DTK.palette
    ColorSelector.family: Palette.CrystalColor
    // DWindow.windowEffect: PlatformHandle.EffectNoBorder | PlatformHandle.EffectNoShadow
    DWindow.windowRadius: DTK.platformTheme.windowRadius
    DWindow.enableSystemResize: false
    DWindow.enableSystemMove: false
    DWindow.enabled: true
    color: "transparent"
    DWindow.enableBlurWindow: true
    DWindow.borderColor: DTK.themeType === ApplicationHelper.DarkType ? Qt.rgba(0, 0, 0, 0.8) : Qt.rgba(0, 0, 0, 0.06)

    // 修复：通知中心屏幕跟随任务栏屏幕，而不是硬编码为第一个屏幕
    screen: getDockScreen()
    // TODO `Qt.application.screens[0]` maybe invalid, why screen is changed.
    onScreenChanged: {
        // 修复：屏幕变化时重新获取dock所在的屏幕
        root.screen = Qt.binding(function () { return getDockScreen() })
    }

    onVisibleChanged: function (v) {
        if (v) {
            requestActivate()
        }
    }

    onActiveChanged: function () {
        if (!root.active) {
            Panel.close()
        }
    }

    // Keep the QML module's accessor state synchronized with the panel.
    Binding {
        target: NotifyAccessor
        property: "enabled"
        value: Panel.visible
    }

    Binding {
        target: NotifyAccessor
        property: "dataUpdater"
        value: DS.applet("org.deepin.ds.notificationserver")
    }

    // Notification state belongs to the QML module.  Keeping this connection
    // here avoids a binary dependency from the dde-shell applet to the QML
    // plugin.
    Connections {
        target: DS.applet("org.deepin.ds.notificationserver")
        function onNotificationStateChanged(id, processedType) {
            NotifyAccessor.onNotificationStateChanged(id, processedType)
        }
    }

    // close Panel when click dock.
    Connections {
        target: DS.applet("org.deepin.ds.dock")
        function onRequestClosePopup() {
            Panel.close()
        }
        // 修复：监听dock屏幕变化，同步更新通知中心屏幕
        function onScreenNameChanged() {
            root.screen = getDockScreen()
        }
    }


    function blendColorAlpha(fallback) {
        var appearance = DS.applet("org.deepin.ds.dde-appearance")
        if (!appearance || appearance.opacity < 0)
            return fallback
        return Math.max(appearance.opacity, 0.4)
    }

    // only add blendColor effect when DWindow.enableBlurWindow is true,
    // avoid to updating blur area frequently.--
    StyledBehindWindowBlur {
        InsideBoxBorder {
            anchors.fill: parent
            radius: DTK.platformTheme.windowRadius
            color: DTK.themeType === ApplicationHelper.DarkType ?
                Qt.rgba(1, 1, 1, 0.1) :
                Qt.rgba(0, 0, 0, 0.1)
        }
        control: parent
        anchors.fill: parent
        cornerRadius: 0
        blendColor: {
            if (valid) {
                return DStyle.Style.control.selectColor(undefined,
                                                    Qt.rgba(238 / 255.0, 238 / 255.0, 238 / 255.0, blendColorAlpha(0.8)),
                                                    Qt.rgba(20 / 255, 20 / 255, 20 /255, blendColorAlpha(0.8)))
            }
            return DStyle.Style.control.selectColor(undefined,
                                                DStyle.Style.behindWindowBlur.lightNoBlurColor,
                                                DStyle.Style.behindWindowBlur.darkNoBlurColor)
        }
    }

    Item {
        id: view
        // clear focus when NotificationCenter is closed.
        focus: root.visible
        anchors {
            top: parent.top
            topMargin: contentPadding
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }

        NotifyStaging {
            Accessible.role: Accessible.Pane
            Accessible.id: "NotifyStaging"
            id: notifyStaging
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
            }
            // Tab navigation: staging -> header
            onGotoHeaderFirst: notifyCenter.focusHeaderFirst()
            onGotoHeaderLast: notifyCenter.focusHeaderLast()
            Connections {
                target: Panel
                function onVisibleChanged() {
                    if (Panel.visible) {
                        notifyStaging.model.open()
                        DS.singleShot(100, function() {
                            notifyCenter.viewPanelShown = true
                        })
                    } else {
                        notifyStaging.model.close()
                        notifyCenter.viewPanelShown = false
                    }
                }
            }
        }

        NotifyCenter {
            Accessible.role: Accessible.Pane
            Accessible.id: "NotifyCenter"
            id: notifyCenter
            anchors {
                top: notifyStaging.bottom
                topMargin: notifyStaging.viewCount > 0 ? contentPadding : 0
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            // Shift+Tab navigation: header -> staging (or view last item if no staging)
            onGotoStagingLast: {
                if (notifyStaging.viewCount > 0) {
                    notifyStaging.focusLastButton()
                } else if (notifyCenter.viewCount > 0) {
                    notifyCenter.focusViewLastItem()
                } else {
                    notifyCenter.focusHeaderLast()
                }
            }
            // Tab cycle: view last item -> staging first item
            onGotoStagingFirst: {
                if (notifyStaging.viewCount > 0) {
                    notifyStaging.focusFirstItem()
                } else {
                    notifyCenter.focusHeaderFirst()
                }
            }

            Connections {
                target: Panel
                function onVisibleChanged() {
                    if (Panel.visible) {
                        notifyCenter.model.open()
                        DS.singleShot(100, function() {
                            notifyCenter.viewPanelShown = true
                        })
                    } else {
                        notifyCenter.model.close()
                        notifyCenter.viewPanelShown = false
                    }
                }
            }

            maxViewHeight: root.height
            stagingViewCount: notifyStaging.viewCount
        }
    }
}
