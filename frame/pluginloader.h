// SPDX-FileCopyrightText: 2023 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "dsglobal.h"
#include "pluginmetadata.h"
#include "appletservice.h"
#include <QObject>
#include <DObject>

DS_BEGIN_NAMESPACE

class DApplet;
class DContainment;
/**
 * @brief 插件加载，创建
 */
class DPluginLoaderPrivate;
class DS_SHARE DPluginLoader : public QObject, public DTK_CORE_NAMESPACE::DObject
{
    Q_OBJECT
    D_DECLARE_PRIVATE(DPluginLoader)
public:
    explicit DPluginLoader();
    virtual ~DPluginLoader() override;

    static DPluginLoader *instance();
    void destroy();

    QList<DPluginMetaData> plugins() const;
    QList<DPluginMetaData> rootPlugins() const;
    void addPackageDir(const QString &dir);
    void addPluginDir(const QString &dir);
    QStringList pluginDirs() const;
    void setPluginDirs(const QStringList &dirs);

    QStringList disabledApplets() const;
    void setDisabledApplets(const QStringList &pluginIds);

    DApplet *loadApplet(const DAppletData &data);
    DApplet *rootApplet() const;

    DAppletService *service(const QString &pluginId) const;
    bool isEnabled(const QString &pluginId) const;
    void setEnabled(const QString &pluginId, bool enabled);
    QList<DApplet *> reconcile(DContainment *parent, const DAppletData &declaration);
    void removeInstance(DApplet *applet);

    QList<DPluginMetaData> childrenPlugin(const QString &pluginId) const;
    DPluginMetaData parentPlugin(const QString &pluginId) const;
    DPluginMetaData plugin(const QString &pluginId) const;

Q_SIGNALS:
    void targetsChanged(const QString &pluginId);
    void serviceChanged(const QString &pluginId);

private:
    DAppletService *prepareService(const DPluginMetaData &metaData);
};

DS_END_NAMESPACE
