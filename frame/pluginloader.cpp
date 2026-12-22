// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pluginloader.h"

#include "applet.h"
#include "containment.h"
#include "panel.h"
#include "pluginfactory.h"
#include "pluginmetadata.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFuture>
#include <QLoggingCategory>
#include <QPluginLoader>
#include <QSet>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>
#include <QtConcurrent>
#include <dobject_p.h>

#include <memory>

DS_BEGIN_NAMESPACE;

DCORE_USE_NAMESPACE

static constexpr auto MetaDataFileName{"metadata.json"};
static constexpr auto PluginSuffix{".so"};

Q_DECLARE_LOGGING_CATEGORY(dsLog)

Q_APPLICATION_STATIC(DPluginLoader, g_instance)

class DPluginLoaderPrivate : public DObjectPrivate
{
public:
    explicit DPluginLoaderPrivate(DPluginLoader *qq)
        : DObjectPrivate(qq)
    {
        m_pluginDirs = builtinPackagePaths();
    }
    void init()
    {
        D_Q(DPluginLoader);
        auto dirs = q->pluginDirs();
        // high priority for builtin plugin.
        auto builtinDirs = builtinPluginPaths();
        std::reverse(builtinDirs.begin(), builtinDirs.end());
        for (const auto &item : builtinDirs) {
            dirs.prepend(item);
        }
        q->setPluginDirs(dirs);

        // The scan can outlive this loader, including during X11 shutdown.
        m_plugins = QtConcurrent::run(scanPlugins, m_pluginDirs, m_disabledPlugins);
    }

    using PluginMap = QMap<QString, DPluginMetaData>;
    static PluginMap scanPlugins(const QStringList &pluginDirs, const QStringList &disabledPlugins)
    {
        PluginMap plugins;
        for (const auto &item : pluginDirs) {
            const QDirIterator::IteratorFlags flags = QDirIterator::Subdirectories | QDirIterator::FollowSymlinks;
            const QStringList nameFilters = {MetaDataFileName};

            QDirIterator it(item, nameFilters, QDir::Files, flags);
            QSet<QString> dirs;
            while (it.hasNext()) {
                it.next();

                const QString dir = it.fileInfo().absoluteDir().path();
                if (dirs.contains(dir)) {
                    continue;
                }
                dirs << dir;

                const QString metadataPath = it.fileInfo().absoluteFilePath();
                DPluginMetaData info = DPluginMetaData::fromJsonFile(metadataPath);
                if (!info.isValid())
                    continue;

                if (disabledPlugins.contains(info.pluginId())) {
                    qCDebug(dsLog()) << "Don't load disabled applet." << info.pluginId();
                    continue;
                }

                if (plugins.contains(info.pluginId()))
                    continue;

                plugins[info.pluginId()] = info;
            }
        }
        return plugins;
    }

    QStringList builtinPackagePaths()
    {
        QStringList result;
        // 'DDE_SHELL_PACKAGE_PATH' directory.
        const auto dtkPluginPath = qEnvironmentVariable("DDE_SHELL_PACKAGE_PATH");
        if (!dtkPluginPath.isEmpty())
            result << dtkPluginPath.split(QDir::listSeparator());

        const QString packageDir = buildingDir("packages");
        if (!packageDir.isEmpty())
            result << packageDir;

        for (const auto &item : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)) {
            result << item + "/dde-shell";
        }
        qCDebug(dsLog()) << "Builtin package paths" << result;

        return result;
    }

    QStringList builtinPluginPaths()
    {
        QStringList result;
        // 'DDE_SHELL_PACKAGE_PATH' directory.
        const auto dtkPluginPath = qEnvironmentVariable("DDE_SHELL_PLUGIN_PATH");
        if (!dtkPluginPath.isEmpty())
            result << dtkPluginPath.split(QDir::listSeparator());

        const QString pluginsDir = buildingDir("plugins");
        if (!pluginsDir.isEmpty())
            result << pluginsDir;

        result <<  DDE_SHELL_PLUGIN_INSTALL_DIR;

        qCDebug(dsLog()) << "Builtin plugin paths" << result;
        return result;
    }

    static QString pluginPath(const QString &pluginId, const QStringList &dirs)
    {
        const QString fileName = pluginId + PluginSuffix;
        for (const auto &item : dirs) {
            const QDir dir(item);
            if (dir.exists(fileName))
                return dir.absoluteFilePath(fileName);
        }
        return {};
    }

    // A successful lookup with no factory denotes a QML-only plugin.
    bool resolveFactory(const QString &pluginId, DAppletFactory *&factory)
    {
        Q_ASSERT(QThread::currentThread() == QCoreApplication::instance()->thread());
        factory = m_factories.value(pluginId);
        if (factory)
            return true;

        D_Q(DPluginLoader);
        const auto path = pluginPath(pluginId, q->pluginDirs());
        if (path.isEmpty())
            return true;

        QPluginLoader loader(path);
        if (!loader.load()) {
            qCWarning(dsLog) << "Failed to load plugin" << path << loader.errorString();
            return false;
        }
        if (loader.metaData().value("IID").toString() != DAppletFactory_iid) {
            qCWarning(dsLog) << "Unexpected plugin IID" << path;
            return false;
        }
        factory = qobject_cast<DAppletFactory *>(loader.instance());
        if (!factory) {
            qCWarning(dsLog) << "Invalid applet factory" << path << loader.errorString();
            return false;
        }
        m_factories.insert(pluginId, factory);
        return true;
    }

    DPluginMetaData pluginMetaData(const QString &pluginId) const
    {
        const auto plugins = m_plugins.result();
        const auto it = plugins.constFind(pluginId);
        if (it == plugins.constEnd()) {
            if (DPluginMetaData::isRootPlugin(pluginId))
                return DPluginMetaData::rootPluginMetaData();
            return DPluginMetaData();
        }
        return it.value();
    }

    inline QString buildingDir(const QString &subdir)
    {
        QDir dir(QCoreApplication::applicationDirPath());
        dir.cdUp();
        if (dir.exists() && dir.exists(subdir))
            return dir.absoluteFilePath(subdir);

        return QString();
    }

    QHash<QString, DAppletFactory *> m_factories;
    QStringList m_pluginDirs;
    QStringList m_disabledPlugins;
    QFuture<PluginMap> m_plugins;
    std::unique_ptr<DApplet> m_rootApplet;

    D_DECLARE_PUBLIC(DPluginLoader)
};

DPluginLoader::DPluginLoader()
    : DObject(*new DPluginLoaderPrivate(this))
{
    D_D(DPluginLoader);
    d->init();
}

DPluginLoader::~DPluginLoader()
{
    D_D(DPluginLoader);
    // XIO can bypass aboutToQuit. Never tear down live QML during static destruction.
    d->m_rootApplet.release();
}

DPluginLoader *DPluginLoader::instance()
{
    return g_instance;
}

QList<DPluginMetaData> DPluginLoader::plugins() const
{
    D_DC(DPluginLoader);
    return d->m_plugins.result().values();
}

QList<DPluginMetaData> DPluginLoader::rootPlugins() const
{
    QList<DPluginMetaData> rootPlugins;
    for (const auto &item : plugins()) {
        auto parent = parentPlugin(item.pluginId());

        // root plugin can't has parent.
        if (parent.isValid())
            continue;

        if (rootPlugins.contains(item))
            continue;

        rootPlugins << item;
    }
    return rootPlugins;
}

void DPluginLoader::addPackageDir(const QString &dir)
{
    D_D(DPluginLoader);
    d->m_pluginDirs.prepend(dir);
    d->init();
}

void DPluginLoader::addPluginDir(const QString &dir)
{
    if (QCoreApplication::libraryPaths().contains(dir))
        return;
    QCoreApplication::addLibraryPath(dir);
}

QStringList DPluginLoader::pluginDirs() const
{
    return QCoreApplication::libraryPaths();
}

void DPluginLoader::setPluginDirs(const QStringList &dirs)
{
    QCoreApplication::setLibraryPaths(dirs);
}

QStringList DPluginLoader::disabledApplets() const
{
    D_DC(DPluginLoader);
    return d->m_disabledPlugins;
}

void DPluginLoader::setDisabledApplets(const QStringList &pluginIds)
{
    D_D(DPluginLoader);
    if (pluginIds.isEmpty() || d->m_disabledPlugins == pluginIds)
        return;
    for (const auto &item : pluginIds) {
        if (item.isEmpty() || d->m_disabledPlugins.contains(item))
            continue;
        d->m_disabledPlugins << item;
    }
    d->init();
}

DAppletService *DPluginLoader::createService(const DPluginMetaData &metadata, QObject *parent)
{
    D_D(DPluginLoader);
    DAppletFactory *factory = nullptr;
    if (!metadata.isValid() || !d->resolveFactory(metadata.pluginId(), factory))
        return nullptr;

    auto service = factory ? factory->createService(parent) : new DAppletService(parent);
    if (service)
        service->setPluginId(metadata.pluginId());
    return service;
}

DApplet *DPluginLoader::loadApplet(const DAppletData &data)
{
    return loadApplet(data, nullptr);
}

DApplet *DPluginLoader::loadApplet(const DAppletData &data, DAppletService *service)
{
    D_D(DPluginLoader);
    const auto pluginId = data.pluginId();
    if (service && service->pluginId() != pluginId)
        return nullptr;

    const auto metaData = d->pluginMetaData(pluginId);
    DAppletFactory *factory = nullptr;
    if (!metaData.isValid() || !d->resolveFactory(pluginId, factory))
        return nullptr;

    DApplet *applet = nullptr;
    if (factory) {
        applet = factory->create();
        if (!applet)
            return nullptr;
    } else {
        const auto type = metaData.value("ContainmentType");
        if (!type.isValid())
            applet = new DApplet();
        else if (type == "Panel" || type == "Root")
            applet = new DPanel();
        else
            applet = new DContainment();
    }

    applet->setMetaData(metaData);
    applet->setService(service);
    DAppletData dt(data);
    if (dt.id().isEmpty())
        dt.setId(QUuid::createUuid().toString());
    applet->setAppletData(dt);
    return applet;
}

DApplet *DPluginLoader::rootApplet() const
{
    D_DC(DPluginLoader);
    if (!d->m_rootApplet) {
        const auto data = DAppletData::fromPluginMetaData(DPluginMetaData::rootPluginMetaData());
        const_cast<DPluginLoaderPrivate *>(d)->m_rootApplet.reset(const_cast<DPluginLoader *>(this)->loadApplet(data));
    }

    return d->m_rootApplet.get();
}

QList<DPluginMetaData> DPluginLoader::childrenPlugin(const QString &pluginId) const
{
    D_DC(DPluginLoader);
    DPluginMetaData metaData = d->pluginMetaData(pluginId);
    if (!metaData.isValid())
        return {};

    if (DPluginMetaData::isRootPlugin(pluginId))
        return rootPlugins();

    const DPluginMetaData target(metaData);
    QList<DPluginMetaData> result;
    const auto plugins = d->m_plugins.result();
    for (const auto &md : plugins) {
        const QString parentId(md.value("Parent").toString());
        if (parentId == target.pluginId()) {
            result << md;
        }
    }
    return result;
}

DPluginMetaData DPluginLoader::parentPlugin(const QString &pluginId) const
{
    D_DC(DPluginLoader);
    DPluginMetaData metaData = d->pluginMetaData(pluginId);
    if (!metaData.isValid())
        return DPluginMetaData();

    const QString parentId(metaData.value("Parent").toString());
    return d->pluginMetaData(parentId);
}

DPluginMetaData DPluginLoader::plugin(const QString &pluginId) const
{
    D_DC(DPluginLoader);
    return d->pluginMetaData(pluginId);
}

void DPluginLoader::destroy()
{
    D_D(DPluginLoader);
    d->m_rootApplet.reset();
}

DS_END_NAMESPACE
