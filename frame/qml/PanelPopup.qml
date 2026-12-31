// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

import QtQuick 2.15
import QtQuick.Controls 2.15
import org.deepin.ds 1.0

Item {
    id: control
    visible: false
    default property alias popupContent: popup.children
    property alias popupVisible: popup.visible
    property var popupWindow: Panel.popupWindow
    property int popupX: 0
    property int popupY: 0
    property bool closeOnInactive: true
    property bool readyBinding: false
    property bool openPending: false
    property bool contentReady: true
    property bool contentOpenPending: false
    property bool revealAfterRender: false
    property bool revealPending: false
    property bool activatePending: false
    property bool grabInactivePending: false
    property int grabInactiveTimeout: 200
    // WM_NAME, used for kwin.
    property string windowTitle: "dde-shell/panelpopup"
    width: popup.childrenRect.width
    height: popup.childrenRect.height

    Binding {
        when: readyBinding
        target: popupWindow; property: "requestedWidth"
        value: popup.width
    }
    Binding {
        when: readyBinding
        target: popupWindow; property: "requestedHeight"
        value: popup.height
    }
    Binding {
        when: readyBinding
        target: popupWindow; property: "xOffset"
        value: control.popupX
    }
    Binding {
        when: readyBinding
        target: popupWindow; property: "yOffset"
        value: control.popupY
    }

    function open()
    {
        if (popup.visible) {
            close()
            return
        }

        if (!popupWindow)
            return

        if (!contentReady) {
            contentOpenPending = true
            return
        }
        contentOpenPending = false

        // The popup is being displayed. If you click on other plugin at this time,
        // the popup content of the previous plugin will be displayed first,
        // and the wrong popup size will cause the window size to change and flicker.
        if (popupWindow.visible) {
            popupWindow.currentItem = null
            popupWindow.hide()
            Qt.callLater(function () {
                if (!popup.visible) {
                    control.open()
                }
            })
            return
        }

        readyBinding = Qt.binding(function () {
            return popupWindow && popupWindow.currentItem === control
        })

        popupWindow.currentItem = control
        openPending = true
        Qt.callLater(function () {
            if (!popupWindow || !openPending || !readyBinding || popupWindow.currentItem !== control)
                return
            popupWindow.requestUpdateGeometry()
        })
    }

    function close()
    {
        openPending = false
        contentOpenPending = false
        revealPending = false
        activatePending = false
        grabInactivePending = false
        grabInactiveTimer.stop()
        if (!popupWindow)
            return

        if (popupWindow.currentItem === control && Qt.platform.pluginName !== "wayland")
            popupWindow.opacity = 1

        // avoid to closing window by other PanelPopup.
        if (!readyBinding)
            return

        // Shared panel windows are reused for their whole lifetime.  Closing a
        // QWindow destroys its QWaylandWindow, wl_surface, EGL surface and DTK
        // protocol objects; hiding keeps the same Wayland surface while the
        // popup content is detached.
        popupWindow.currentItem = null
        popupWindow.hide()
    }

    onCloseOnInactiveChanged: {
        if (!closeOnInactive) return
        Qt.callLater(function() {
            if (control.closeOnInactive && popupWindow && readyBinding
                    && popupWindow.currentItem === control && !popupWindow.active)
                control.close()
        })
    }

    onContentReadyChanged: {
        if (!contentReady || !contentOpenPending)
            return

        Qt.callLater(function () {
            if (contentReady && contentOpenPending)
                control.open()
        })
    }

    function finalizeOpen()
    {
        if (!popupWindow || !openPending || !readyBinding || popupWindow.currentItem !== control)
            return

        openPending = false
        popupWindow.title = windowTitle
        revealPending = revealAfterRender
        // popupWindow is shared by all PanelPopup instances. Always initialize
        // its opacity so a popup cannot inherit an interrupted reveal state.
        // The Wayland QPA does not support window opacity; writing it only
        // produces warnings and does not fade the surface.
        if (Qt.platform.pluginName !== "wayland")
            popupWindow.opacity = revealPending ? 0 : 1
        popupWindow.show()
        if (revealPending) {
            popupWindow.update()
        } else if (Qt.platform.pluginName === "wayland") {
            // The xdg surface is not mapped until the first buffer is
            // committed.  Activating an unmapped popup only produces an
            // activation error; wait for the first frame instead.
            activatePending = true
            popupWindow.update()
        } else {
            popupWindow.requestActivate()
        }
    }

    Timer {
        id: grabInactiveTimer
        interval: control.grabInactiveTimeout
        repeat: false
        onTriggered: {
            control.grabInactivePending = false
            if (!popupWindow || !readyBinding || popupWindow.currentItem !== control || !popup.visible) {
                return
            }
            if (control.closeOnInactive && !popupWindow.active) {
                control.close()
            }
        }
    }

    Connections {
        target: popupWindow
        function onVisibleChanged()
        {
            if (!popupWindow.visible && readyBinding && popupWindow.currentItem === control)
                control.close()
        }
        function onActiveChanged()
        {
            if (!popupWindow)
                return
            if (popupWindow.currentItem !== control || !popup.visible) {
                control.grabInactivePending = false
                grabInactiveTimer.stop()
                return
            }
            if (popupWindow.active) {
                control.grabInactivePending = false
                grabInactiveTimer.stop()
                return
            }
            if (control.grabInactivePending || popupWindow.x11GrabFocusTransition) {
                return
            }
            Qt.callLater(function() {
                if (!control.closeOnInactive || !popupWindow
                        || popupWindow.active) {
                    return
                }
                control.close()
            })
        }

        function onUpdateGeometryFinished()
        {
            control.finalizeOpen()
        }

        function onFrameSwapped()
        {
            if (!popupWindow || popupWindow.currentItem !== control)
                return
            if (!control.revealPending && !control.activatePending)
                return

            const reveal = control.revealPending
            control.revealPending = false
            control.activatePending = false
            if (reveal && Qt.platform.pluginName !== "wayland")
                popupWindow.opacity = 1
            popupWindow.requestActivate()
        }

        function onX11FocusOutByGrab()
        {
            if (!popupWindow || !readyBinding || !popup.visible || popupWindow.currentItem !== control) {
                return
            }
            control.grabInactivePending = true
            grabInactiveTimer.start()
        }

        function onX11FocusInByUngrab()
        {
            if (!popupWindow || popupWindow.currentItem !== control || !control.grabInactivePending) {
                return
            }
            control.grabInactivePending = false
            grabInactiveTimer.stop()

            Qt.callLater(function() {
                if (!popupWindow
                        || !readyBinding
                        || popupWindow.currentItem !== control
                        || !popup.visible
                        || control.grabInactivePending) {
                    return
                }
                if (control.closeOnInactive && !popupWindow.active) {
                    control.close()
                }
            })
        }
    }

    Item {
        id: popup
        visible: readyBinding
        width: control.width
        height: control.height
        parent: popupWindow ? popupWindow.contentItem : null
    }
    Component.onDestruction: {
        // Reparent the popup content back before the control goes away so it
        // does not outlive its owner inside popupWindow.contentItem.
        if (popup.parent !== control)
            popup.parent = control
        if (popup.visible)
            control.close()
    }
}
