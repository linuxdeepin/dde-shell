// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletdata.h"

#include <QHash>
#include <QPointer>
#include <QSet>

DS_BEGIN_NAMESPACE

class DApplet;
class DAppletService;
class DContainment;

class DAppletLoader : public QObject
{
    Q_OBJECT
public:
    DAppletLoader(DContainment *rootContainment, const QString &rootPluginId, QObject *parent = nullptr);
    void addAppletConfig(const DAppletData &data);
    void prepare();
    void exec();
    void destroy();

    DAppletService *loadService(const QString &pluginId);
    DAppletService *service(const QString &pluginId) const;
    void setEnabled(const QString &pluginId, bool enabled);

Q_SIGNALS:
    void targetsChanged(const QString &pluginId);

private:
    // An applet can be removed between preparation and initialization.
    using AppletList = QList<QPointer<DApplet>>;

    static void destroyService(DAppletService *service);
    void createRootObject(DApplet *applet);
    void init(QPointer<DApplet> applet);
    void onTargetsChanged(const QString &pluginId);
    void exec(const AppletList &applets);
    void refresh(DContainment *parent, const QString &pluginId = {});
    AppletList createChildren(DContainment *parent, const QString &pluginId = {});
    AppletList syncApplets(DContainment *parent, const QList<DAppletData> &appletConfigs);
    void loadTree(QPointer<DApplet> applet, AppletList &batch);
    static void removeInstance(DApplet *applet);

    QPointer<DContainment> m_rootContainment;
    const QString m_rootPluginId;
    QList<DAppletData> m_appletConfigs;
    AppletList m_rootApplets;
    QHash<QString, DAppletService *> m_services;
    QSet<QString> m_disabledPlugins;
};

DS_END_NAMESPACE
