// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

pragma Singleton
import QtQuick
import Qt.labs.platform

Item {
    property Menu activeMenu: null
    
    signal menuClosed()
    Connections {
        target: activeMenu
        function onAboutToHide() {
            activeMenu = null
            menuClosed()
        }
    }
    function openMenu(menu: Menu, targetItem) {
        if (!menu)
            return
        if (activeMenu) {
            activeMenu.close()
        }
        activeMenu = menu
        // A Menu created inside a view delegate has no QObject parent chain
        // leading to the panel window.  Passing the anchor item lets
        // QQuickLabsPlatformMenu::findWindow() use its window() directly.
        if (targetItem)
            menu.open(targetItem)
        else
            menu.open()
    }
    function closeMenu(menu: Menu) {
        if (menu)
            menu.close()
    }
    function closeCurrent() {
        if (activeMenu) {
           closeMenu(activeMenu)
        }
    }
}
