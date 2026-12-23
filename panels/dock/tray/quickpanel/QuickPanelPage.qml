// SPDX-FileCopyrightText: 2024-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtWayland.Compositor

import org.deepin.ds.dock 1.0
import org.deepin.ds 1.0
import org.deepin.dtk 1.0

Item {
    id: root
    width: panelView.width
    height: panelView.height

    required property var model
    property int popupMinHeight: Math.max(360, panelPage.height)

    function resetPage() {
        if (panelView.depth > 1) {
            panelView.currentItem.shellSurface = null
            panelView.pop(null, StackView.Immediate)
        }
    }

    Connections {
        target: model
        function onRequestShowSubPlugin(pluginId, surface) {
            if (panelView.depth > 1 && panelView.currentItem.shellSurface === surface)
                return
            root.resetPage()
            console.log("show subplugin, plugin", pluginId)
            panelView.push(subPluginPageLoader,
                           {
                               pluginId: pluginId,
                               model: root.model,
                               shellSurface: surface,
                               subPluginMinHeight: root.popupMinHeight
                           },
                           StackView.PushTransition)
        }
    }

    StackView {
        id: panelView
        Accessible.id: "QuickPanelPage_StackView"
        property int contentHeight: currentItem ? currentItem.height : 10
        width: currentItem ? currentItem.width : 10
        height: panelView.contentHeight
        initialItem: PanelPluginPage {
            Accessible.id: "QuickPanelPage_Pane"
            Accessible.role: Accessible.Pane
            id: panelPage
            model: root.model
            StackView.onActivating: function () {
                panelView.contentHeight = Qt.binding(function() { return height })
            }
            StackView.onActivated: function () {
                panelPage.forceLayout()
            }
        }
    }

    Component {
        id: subPluginPageLoader
        SubPluginPage {
            id: subPage
            Accessible.id: "QuickPanelPage_Pane_3"
            Accessible.role: Accessible.Pane
            width: panelPage.width
            onRequestBack: {
                if (panelView.currentItem !== subPage)
                    return
                const embed = shellSurface
                root.resetPage()
                Panel.service.rootObject.returnToQuickHome(Panel.rootObject, embed)
            }
            StackView.onActivating: function () {
                panelView.contentHeight = Qt.binding(function() { return contentHeight})
            }
            StackView.onActivated: function () {
                takeFocus()
            }
        }
    }
}
