// SPDX-FileCopyrightText: 2024 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "trayitem.h"

#include "pluginfactory.h"
#include "docksettings.h"
#include "traysettings.h"

#include <constants.h>

DGUI_USE_NAMESPACE

const QString DockQuickPlugins = "Dock_Quick_Plugins";

namespace dock {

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

    DockItemInfos itemInfos;
    for (int i = 0; i < model->rowCount(); i++) {
        const auto index = model->index(i, 0);
        const auto item = index.data(modelDataRole).value<QObject *>();
        if (!item)
            return true;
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
        itemInfo.visible = TraySettings::instance()->trayItemIsOnDock(itemInfo.name + "::" + itemInfo.itemKey);

        if (!cb(itemInfo)) {
            return false;
        }
    }

    return true;
}

DockItemInfos TrayService::dockItemInfos()
{
    DockItemInfos itemInfos;

    auto cb = [&itemInfos](const DockItemInfo &itemInfo) {
        itemInfos << itemInfo;
        return true;
    };
    loopDockItemInfosModel(m_trayPluginModel, cb);
    loopDockItemInfosModel(m_fixedPluginModel, cb);

    return itemInfos;
}

void TrayService::setItemOnDock(const QString &settingKey, const QString &itemKey, bool visible)
{
    Q_UNUSED(settingKey)
    QString pluginId;
    auto cb = [&pluginId, &itemKey](const DockItemInfo &itemInfo) {
        if (itemInfo.itemKey == itemKey) {
            pluginId = itemInfo.name;
            return false;
        }

        return true;
    };
    loopDockItemInfosModel(m_trayPluginModel, cb) && loopDockItemInfosModel(m_fixedPluginModel, cb);

    if (pluginId.isEmpty()) {
        return;
    }

    visible ? TraySettings::instance()->addTrayItemOnDock(pluginId + "::" + itemKey) :
              TraySettings::instance()->removeTrayItemOnDock(pluginId + "::" + itemKey);
}

void TrayService::emitPluginsChanged()
{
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
