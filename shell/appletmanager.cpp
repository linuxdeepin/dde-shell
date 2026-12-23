// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletmanager.h"
#include "appletloader.h"
#include "pluginloader.h"

#include <QLoggingCategory>
#include <QSet>

DS_BEGIN_NAMESPACE

Q_DECLARE_LOGGING_CATEGORY(dsLoaderLog)

static QString rootPluginId(QString id)
{
    QSet<QString> visited;
    auto plugins = DPluginLoader::instance();
    while (!id.isEmpty()) {
        if (visited.contains(id)) {
            qCWarning(dsLoaderLog) << "Cyclic plugin dependency at" << id;
            return {};
        }
        const auto metadata = plugins->plugin(id);
        if (!metadata.isValid())
            return {};
        const auto parent = metadata.value("Parent").toString();
        if (parent.isEmpty())
            return id;
        visited.insert(id);
        id = parent;
    }
    return {};
}

DAppletManager::DAppletManager(DContainment *rootContainment, const QList<DAppletData> &appletConfigs)
{
    // A child selected explicitly shares its ancestor's loader, but only the
    // requested applets become entry points under the shell root.
    for (const auto &item : appletConfigs) {
        const auto id = rootPluginId(item.pluginId());
        if (id.isEmpty())
            continue;
        auto &tree = m_loaders[id];
        if (!tree)
            tree = new DAppletLoader(rootContainment, id, this);
        tree->addAppletConfig(item);
    }
}

DAppletLoader *DAppletManager::loader(const QString &pluginId) const
{
    return m_loaders.value(rootPluginId(pluginId));
}

void DAppletManager::start()
{
    // Applet init() may look up a peer from another tree through DAppletBridge.
    for (auto tree : std::as_const(m_loaders))
        tree->prepare();
    for (auto tree : std::as_const(m_loaders))
        tree->exec();
}

void DAppletManager::setEnabled(const QString &pluginId, bool enabled)
{
    if (auto tree = loader(pluginId))
        tree->setEnabled(pluginId, enabled);
}

void DAppletManager::destroy()
{
    // All trees share the root. Retire every view before stopping any service.
    DPluginLoader::instance()->destroy();
    for (auto tree : std::as_const(m_loaders))
        tree->destroy();
}

DS_END_NAMESPACE
