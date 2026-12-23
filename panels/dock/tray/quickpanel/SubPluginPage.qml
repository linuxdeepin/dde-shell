// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import org.deepin.dtk 1.0
import org.deepin.ds.dock 1.0
import org.deepin.ds.dock.tray 1.0

Item {
    id: root
    implicitWidth: 330
    implicitHeight: contentHeight

    readonly property int contentHeight: Math.min(Math.max(subPluginMinHeight, subPluginView.height), 600 + titleLayer.height + headerMargin)
    required property var pluginId
    property alias shellSurface: surfaceLayer.shellSurface
    required property var model
    signal requestBack()
    property int subPluginMinHeight
    property int headerMargin: 10
    property bool backRequested: false

    function requestBackOnce() {
        if (backRequested)
            return
        backRequested = true
        requestBack()
    }

    function takeFocus() {
        surfaceLayer.takeFocus()
    }

    Component.onCompleted: {
        if (!shellSurface)
            return
        var surfaceMinHeight = subPluginMinHeight - titleLayer.height - headerMargin
        shellSurface.setEmbedPanelMinHeight(surfaceMinHeight)
    }

    ColumnLayout {
        id: subPluginView
        spacing: 0
        width: root.width

        // header
        RowLayout {
            id: titleLayer
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.topMargin: headerMargin
            Layout.rightMargin: 12
            ActionButton {
                id: actionBtn
                Accessible.id: "SubPluginPage_ActionButton"
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
                icon.name: "arrow_ordinary_left"
                icon.width: 12
                icon.height: 12
                Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                onClicked: {
                    console.log("request back:", pluginId)
                    requestBackOnce()
                }
                background: BoxPanel {
                    radius: actionBtn.width / 2
                    color1: Palette {
                        normal {
                            common: ("transparent")
                        }
                        hovered {
                            crystal:  Qt.rgba(16.0 / 255, 16.0 / 255, 16.0 / 255, 0.2)
                        }
                        pressed {
                            crystal: Qt.rgba(16.0 / 255, 16.0 / 255, 16.0 / 255, 0.15)
                        }
                    }
                    color2: color1
                    insideBorderColor: null
                    outsideBorderColor: null
                }
            }

            Item { Layout.fillWidth: true; Layout.preferredHeight: 1 }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: model.getTitle(pluginId)
            }

            Item { Layout.fillWidth: true; Layout.preferredHeight: 1 }
        }

        Item { Layout.fillHeight: true; Layout.preferredWidth: 1 }

        // content
        ShellSurfaceItemProxy {
            Accessible.id: "SubPluginPage_Pane"
            Accessible.role: Accessible.Pane
            id: surfaceLayer
            autoClose: true
            Layout.fillWidth: true

            onSurfaceDestroyed: {
                requestBackOnce()
            }
        }

        Item { Layout.fillHeight: true; Layout.preferredWidth: 1 }
    }

    Connections {
        target: surfaceLayer.shellSurface
        function onAboutToDestroy() {
            if (backRequested)
                return
            backRequested = true
            // Pop the subpage after the current signal emission completes.
            Qt.callLater(requestBack)
        }
    }
}
