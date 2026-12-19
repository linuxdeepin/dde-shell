// SPDX-FileCopyrightText: 2024 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "trayitem.h"

#include "pluginfactory.h"
#include <dde-dock/constants.h>
#include <QSet>

const QString DockQuickPlugins = "Dock_Quick_Plugins";

namespace dock {

void TrayService::setOrderModel(QObject *model)
{
    if (model == m_orderModel)
        return;
    if (m_orderModel)
        disconnect(m_orderModel, nullptr, this, nullptr);
    m_orderModel = model;
    if (model)
        connect(model, SIGNAL(surfaceVisibilityChanged(QString,bool)), this, SLOT(onVisibilityChanged(QString,bool)));
    Q_EMIT orderModelChanged();
}

void TrayService::onVisibilityChanged(const QString &id, bool visible)
{
    const auto items = dockItemInfos();
    for (const auto &item : items) {
        if (item.name + "::" + item.itemKey == id) {
            Q_EMIT pluginVisibleChanged(item.itemKey, visible);
            emitPluginsChanged();
            break;
        }
    }
}

QAbstractItemModel *TrayService::trayPluginModel() const
{
    return m_trayPluginModel;
}

void TrayService::setTrayPluginModel(QAbstractItemModel *newTrayPluginModel)
{
    if (m_trayPluginModel == newTrayPluginModel)
        return;
    m_trayPluginModel = newTrayPluginModel;
    emit trayPluginModelChanged();
}

QAbstractItemModel *TrayService::quickPluginModel() const
{
    return m_quickPluginModel;
}

void TrayService::setQuickPluginModel(QAbstractItemModel *newQuickPluginModel)
{
    if (m_quickPluginModel == newQuickPluginModel)
        return;
    m_quickPluginModel = newQuickPluginModel;
    emit quickPluginModelChanged();
}

QAbstractItemModel *TrayService::fixedPluginModel() const
{
    return m_fixedPluginModel;
}

void TrayService::setFixedPluginModel(QAbstractItemModel *newFixedPluginModel)
{
    if (m_fixedPluginModel == newFixedPluginModel)
        return;
    m_fixedPluginModel = newFixedPluginModel;
    emit fixedPluginModelChanged();
}

bool TrayService::loopDockItemInfosModel(QAbstractItemModel *model, const std::function<bool (const DockItemInfo &)> &cb)
{
    if (!model) {
        return true;
    }

    const auto roleNames = model->roleNames();
    const auto modelDataRole = roleNames.key("shellSurface", -1);
    if (modelDataRole < 0)
        return true;

    for (int i = 0; i < model->rowCount(); i++) {
        const auto index = model->index(i, 0);
        const auto item = index.data(modelDataRole).value<QObject *>();
        if (!item)
            continue;
        int flags = item->property("pluginFlags").toInt();
        if (!(flags & Dock::Attribute_CanSetting) || flags & Dock::Attribute_ForceDock) {
            continue;
        }

        DockItemInfo itemInfo;
        itemInfo.name = item->property("pluginId").toString();
        itemInfo.displayName = item->property("displayName").toString();
        itemInfo.itemKey = item->property("itemKey").toString();
        itemInfo.settingKey = DockQuickPlugins;
        itemInfo.dccIcon = item->property("dccIcon").toString();
        if (itemInfo.name.isEmpty() || itemInfo.itemKey.isEmpty() || !m_orderModel)
            continue;
        const QString id = itemInfo.name + "::" + itemInfo.itemKey;
        if (!QMetaObject::invokeMethod(m_orderModel, "isDisplayedSurface", Q_RETURN_ARG(bool, itemInfo.visible),
                                       Q_ARG(QString, id)))
            continue;

        if (!cb(itemInfo)) {
            return false;
        }
    }

    return true;
}

DockItemInfos TrayService::dockItemInfos()
{
    DockItemInfos itemInfos;

    QSet<QString> seen;
    auto cb = [&](const DockItemInfo &itemInfo) {
        const auto id = itemInfo.name + "::" + itemInfo.itemKey;
        if (!seen.contains(id)) {
            seen.insert(id);
            itemInfos << itemInfo;
        }
        return true;
    };
    loopDockItemInfosModel(m_trayPluginModel, cb);
    loopDockItemInfosModel(m_fixedPluginModel, cb);

    return itemInfos;
}

void TrayService::setItemOnDock(const QString &settingKey, const QString &itemKey, bool visible)
{
    if (!m_orderModel || settingKey != DockQuickPlugins || itemKey.isEmpty())
        return;
    QString id;
    const auto items = dockItemInfos();
    for (const auto &item : items) {
        if (item.itemKey != itemKey)
            continue;
        if (!id.isEmpty() || item.visible == visible)
            return;
        id = item.name + "::" + itemKey;
    }
    if (!id.isEmpty())
        QMetaObject::invokeMethod(m_orderModel, "setSurfaceVisible", Q_ARG(QString, id), Q_ARG(bool, visible));
}

void TrayService::emitPluginsChanged()
{
    QList<QStringList> snapshot;
    const auto items = dockItemInfos();
    for (const auto &item : items)
        snapshot.append(QStringList{item.name, item.itemKey, item.displayName, item.dccIcon, QString::number(item.visible)});
    if (snapshot == m_snapshot)
        return;
    m_snapshot = snapshot;
    Q_EMIT pluginsChanged();
}

bool TrayItem::load()
{
    auto shared = qobject_cast<TrayService *>(service());
    if (!shared)
        return false;
    connect(shared, &TrayService::pluginsChanged, this, &TrayItem::pluginsChanged);
    return DApplet::load();
}

DockItemInfos TrayItem::dockItemInfos()
{
    return static_cast<TrayService *>(service())->dockItemInfos();
}

void TrayItem::setItemOnDock(const QString &settingKey, const QString &itemKey, bool visible)
{
    static_cast<TrayService *>(service())->setItemOnDock(settingKey, itemKey, visible);
}

D_APPLET_SERVICE(TrayService, TrayItem)
}


#include "trayitem.moc"
