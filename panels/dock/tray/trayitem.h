// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "applet.h"
#include "dsglobal.h"
#include "../frame/dockiteminfo.h"

#include <QAbstractItemModel>
#include <QPointer>

namespace dock {

class TrayService : public DS_NAMESPACE::DAppletService
{
    Q_OBJECT
    Q_PROPERTY(QObject *orderModel READ orderModel WRITE setOrderModel NOTIFY orderModelChanged FINAL)
    Q_PROPERTY(QAbstractItemModel* trayPluginModel READ trayPluginModel WRITE setTrayPluginModel NOTIFY trayPluginModelChanged FINAL)
    Q_PROPERTY(QAbstractItemModel* quickPluginModel READ quickPluginModel WRITE setQuickPluginModel NOTIFY quickPluginModelChanged FINAL)
    Q_PROPERTY(QAbstractItemModel* fixedPluginModel READ fixedPluginModel WRITE setFixedPluginModel NOTIFY fixedPluginModelChanged FINAL)
public:
    using DAppletService::DAppletService;
    QObject *orderModel() const { return m_orderModel; }
    void setOrderModel(QObject *model);


    QAbstractItemModel *trayPluginModel() const;
    void setTrayPluginModel(QAbstractItemModel *newTrayPluginModel);

    QAbstractItemModel *quickPluginModel() const;
    void setQuickPluginModel(QAbstractItemModel *newQuickPluginModel);

    QAbstractItemModel *fixedPluginModel() const;
    void setFixedPluginModel(QAbstractItemModel *newFixedPluginModel);

    Q_INVOKABLE DockItemInfos dockItemInfos();
    Q_INVOKABLE void setItemOnDock(const QString &settingKey, const QString &itemKey, bool visible);
    Q_INVOKABLE void emitPluginsChanged();

Q_SIGNALS:
    void orderModelChanged();
    void pluginVisibleChanged(const QString &key, bool visible);
    void trayPluginModelChanged();
    void quickPluginModelChanged();
    void fixedPluginModelChanged();

    void pluginsChanged();

private Q_SLOTS:
    void onVisibilityChanged(const QString &id, bool visible);

private:
    QPointer<QObject> m_orderModel;
    QList<QStringList> m_snapshot;
    bool loopDockItemInfosModel(QAbstractItemModel *model, const std::function<bool (const DockItemInfo &)> &cb);

private:
    QPointer<QAbstractItemModel> m_trayPluginModel = nullptr;
    QPointer<QAbstractItemModel> m_quickPluginModel = nullptr;
    QPointer<QAbstractItemModel> m_fixedPluginModel = nullptr;
};

class TrayItem : public DS_NAMESPACE::DApplet
{
    Q_OBJECT
public:
    using DApplet::DApplet;
    bool load() override;
    Q_INVOKABLE DockItemInfos dockItemInfos();
    Q_INVOKABLE void setItemOnDock(const QString &settingKey, const QString &itemKey, bool visible);
Q_SIGNALS:
    void pluginsChanged();
};

}
