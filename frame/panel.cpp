// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "panel.h"
#include "private/panel_p.h"
#include "containmentitem.h"
#include "popupwindow.h"

#include <DIconTheme>
#include <QDir>

DS_BEGIN_NAMESPACE

DPanel::DPanel(QObject *parent)
    : DContainment(*new DPanelPrivate(this), parent)
{
    QObject::connect(this, &DPanel::rootObjectChanged, this, [this]() {

        D_D(DPanel);
        if (auto window = qobject_cast<QWindow *>(d->m_rootObject)) {
            // set a default title if not set
            if (window->title().isEmpty()) {
                window->setTitle(pluginId());
            }
        }
        // Bindings evaluated before the root window was available must read again.
        for (auto *child : {d->m_popupWindow.data(), d->m_toolTipWindow.data(), d->m_menuWindow.data()}) {
            if (!child)
                continue;
            child->setTransientParent(window());
            if (auto *popup = qobject_cast<PopupWindow *>(child))
                popup->setAnchorWindow(window());
        }
        Q_EMIT popupWindowChanged();
        Q_EMIT toolTipWindowChanged();
        Q_EMIT menuWindowChanged();
    });
}

DPanel::~DPanel()
{

}

QQuickWindow *DPanel::window() const
{
    D_DC(DPanel);
    return qobject_cast<QQuickWindow *>(d->m_rootObject);
}

bool DPanel::load()
{
    D_D(DPanel);
    return DContainment::load();
}

bool DPanel::init()
{
    D_D(DPanel);
    d->initDciSearchPaths();

    return DContainment::init();
}

DPanel *DPanel::qmlAttachedProperties(QObject *object)
{
    auto applet = qobject_cast<DApplet *>(DContainmentItem::qmlAttachedProperties(object));
    while (applet) {
        if (auto panel = qobject_cast<DPanel *>(applet)) {
            return panel;
        }
        applet = applet->parentApplet();
    }
    return nullptr;
}

QQuickWindow *DPanel::popupWindow() const
{
    D_DC(DPanel);
    if (!d->m_popupWindow && window()) {
        d->m_popupWindow = d->createWindow(QUrl("qrc:/ddeshell/qml/PanelPopupWindow.qml"), QStringLiteral("PanelPopupWidow"));
    }
    return d->m_popupWindow;
}

QQuickWindow *DPanel::toolTipWindow() const
{
    D_DC(DPanel);
    if (!d->m_toolTipWindow && window()) {
        d->m_toolTipWindow = d->createWindow(QUrl("qrc:/ddeshell/qml/PanelToolTipWindow.qml"), QStringLiteral("PanelToolTipWidow"));
    }
    return d->m_toolTipWindow;
}

QQuickWindow *DPanel::menuWindow() const
{
    D_DC(DPanel);
    if (!d->m_menuWindow && window()) {
        d->m_menuWindow = d->createWindow(QUrl("qrc:/ddeshell/qml/PanelMenuWindow.qml"), QStringLiteral("PanelMenuWidow"));
        if (d->m_menuWindow) {
            connect(d->m_menuWindow, &QWindow::visibleChanged, this, [d](bool visible) {
                if (visible && d->m_popupWindow && d->m_popupWindow->isVisible())
                    d->m_popupWindow->close();
            });
        }
    }
    return d->m_menuWindow;
}

void DPanelPrivate::initDciSearchPaths()
{
    D_Q(DPanel);
    DGUI_USE_NAMESPACE;
    auto dciPaths = DIconTheme::dciThemeSearchPaths();
    QList<DApplet *> list = m_applets;
    list.append(q);
    for (const auto &item : list) {
        QDir root(item->pluginMetaData().pluginDir());
        if (root.exists("icons")) {
            dciPaths.push_back(root.absoluteFilePath("icons"));
        }
    }
    DIconTheme::setDciThemeSearchPaths(dciPaths);
}

QQuickWindow *DPanelPrivate::createWindow(const QUrl &url, const QString &name) const
{
    D_QC(DPanel);
    auto *object = DQmlEngine::createObject(url);
    auto *window = qobject_cast<QQuickWindow *>(object);
    if (!window) {
        delete object;
        return nullptr;
    }

    window->setObjectName(name);
    window->setTransientParent(q->window());
    if (auto *popup = qobject_cast<PopupWindow *>(window))
        popup->setAnchorWindow(q->window());
    QObject::connect(q, &QObject::destroyed, window, &QObject::deleteLater);
    return window;
}

DS_END_NAMESPACE
