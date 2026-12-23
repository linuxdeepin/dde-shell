// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletservice.h"
#include "dsglobal.h"
#include "pluginmetadata.h"
#include <DObject>
#include <QObject>

DS_BEGIN_NAMESPACE

class DApplet;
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
    // Call while the application and its QML engine are still alive.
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
    DApplet *loadApplet(const DAppletData &data, DAppletService *service);
    DApplet *rootApplet() const;

    DAppletService *createService(const DPluginMetaData &metadata, QObject *parent);

    QList<DPluginMetaData> childrenPlugin(const QString &pluginId) const;
    DPluginMetaData parentPlugin(const QString &pluginId) const;
    DPluginMetaData plugin(const QString &pluginId) const;
};

DS_END_NAMESPACE
