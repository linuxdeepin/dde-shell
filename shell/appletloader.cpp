// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletloader.h"
#include "containment.h"
#include "pluginloader.h"
#include "qmlengine.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QScopeGuard>
#include <QTranslator>

#include <memory>
#include <optional>

DS_BEGIN_NAMESPACE

Q_LOGGING_CATEGORY(dsLoaderLog, "org.deepin.dde.shell.loader")

namespace
{
class Benchmark
{
public:
    explicit Benchmark(const QString &text)
        : m_text(text)
    {
        m_timer.start();
    }
    ~Benchmark()
    {
        const auto elapsed = m_timer.elapsed();
        if (elapsed >= m_timeout) {
            qCWarning(dsLoaderLog) << qPrintable(m_text) << ": elapsed time [" << elapsed << "].";
        }
    }

private:
    QString m_text;
    int m_timeout = 100;
    QElapsedTimer m_timer;
};
}

static bool isActive(DApplet *applet)
{
    auto parent = applet ? qobject_cast<DContainment *>(applet->parentApplet()) : nullptr;
    return parent && parent->applets().contains(applet);
}

void DAppletLoader::createRootObject(DApplet *applet)
{
    if (!isActive(applet) || applet->pluginMetaData().url().isEmpty())
        return;

    auto engine = new DQmlEngine(applet, applet);
    connect(engine, &DQmlEngine::createFinished, applet, [applet, engine] {
        if (!engine->rootObject()) {
            qCWarning(dsLoaderLog) << "Create root failed:" << applet->pluginId();
            removeInstance(applet);
            return;
        }
        applet->setRootObject(engine->rootObject());
        if (isActive(applet))
            engine->completeCreate();
    });
    QMetaObject::invokeMethod(engine, &DQmlEngine::create, Qt::QueuedConnection);
}

void DAppletLoader::init(QPointer<DApplet> applet)
{
    if (!isActive(applet))
        return;

    const auto id = applet->pluginId();
    Benchmark benchmark(QString("Init applet %1").arg(id));
    if (!applet->init()) {
        qCWarning(dsLoaderLog) << "Plugin init failed:" << id;
        removeInstance(applet);
    }
}

void DAppletLoader::destroyService(DAppletService *service)
{
    service->setRootObject(nullptr);
    service->destroy();
    delete service;
}

static std::unique_ptr<QTranslator> loadTranslation(const DPluginMetaData &metadata)
{
    const auto dir = metadata.pluginDir() + "/translations/";
    if (!QDir(dir).exists())
        return {};

    auto translator = std::make_unique<QTranslator>();
    if (!translator->load(QLocale::system(), metadata.pluginId(), QLatin1String("_"), dir)) {
        qCWarning(dsLoaderLog) << "Failed to load translation:" << dir << metadata.pluginId() << QLocale::system().uiLanguages();
        return {};
    }
    qApp->installTranslator(translator.get());
    return translator;
}

DAppletLoader::DAppletLoader(DContainment *rootContainment, const QString &rootPluginId, QObject *parent)
    : QObject(parent)
    , m_rootContainment(rootContainment)
    , m_rootPluginId(rootPluginId)
{
}

void DAppletLoader::addAppletConfig(const DAppletData &data)
{
    m_appletConfigs.append(data);
}

void DAppletLoader::prepare()
{
    connect(this, &DAppletLoader::targetsChanged, this, &DAppletLoader::onTargetsChanged, Qt::QueuedConnection);
    m_rootApplets = createChildren(m_rootContainment);
}

void DAppletLoader::exec()
{
    exec(m_rootApplets);
    m_rootApplets.clear();
}

void DAppletLoader::onTargetsChanged(const QString &pluginId)
{
    refresh(m_rootContainment, pluginId);
}

void DAppletLoader::setEnabled(const QString &pluginId, bool enabled)
{
    if (!m_rootContainment || enabled == !m_disabledPlugins.contains(pluginId))
        return;

    if (enabled)
        m_disabledPlugins.remove(pluginId);
    else
        m_disabledPlugins.insert(pluginId);
    Q_EMIT targetsChanged(pluginId);
}

DAppletService *DAppletLoader::service(const QString &pluginId) const
{
    return m_disabledPlugins.contains(pluginId) ? nullptr : m_services.value(pluginId);
}

DAppletService *DAppletLoader::loadService(const QString &pluginId)
{
    if (!m_rootContainment || m_disabledPlugins.contains(pluginId))
        return nullptr;
    if (m_services.contains(pluginId))
        return m_services.value(pluginId);

    auto loader = DPluginLoader::instance();
    const auto metadata = loader->plugin(pluginId);
    if (!metadata.isValid())
        return nullptr;

    // Reserve the ID before resolving Parent so a dependency cycle cannot recurse.
    m_services.insert(pluginId, nullptr);
    DAppletService *service = nullptr;
    auto rollback = qScopeGuard([&] {
        m_services.remove(pluginId);
        if (service)
            destroyService(service);
    });
    DAppletService *parentService = nullptr;
    const auto parentId = metadata.value("Parent").toString();
    if (parentId.isEmpty() && pluginId != m_rootPluginId)
        return nullptr;
    if (!parentId.isEmpty()) {
        parentService = loadService(parentId);
        if (!parentService)
            return nullptr;
    }

    auto translator = loadTranslation(metadata);
    service = loader->createService(metadata, this);
    if (!service)
        return nullptr;
    service->setParentService(parentService);
    if (translator)
        translator.release()->setParent(service);

    if (!service->load()) {
        qCWarning(dsLoaderLog) << "Service load failed:" << pluginId;
        return nullptr;
    }

    if (!service->init()) {
        qCWarning(dsLoaderLog) << "Service init failed:" << pluginId;
        return nullptr;
    }

    if (!service->createRootObject(QUrl::fromLocalFile(metadata.serviceUrl())))
        return nullptr;

    m_services.insert(pluginId, service);
    rollback.dismiss();
    connect(service, &DAppletService::targetsChanged, this, [this, pluginId] {
        if (this->service(pluginId))
            Q_EMIT targetsChanged(pluginId);
    });
    return service;
}

void DAppletLoader::destroy()
{
    m_rootContainment.clear();
    QMultiHash<DAppletService *, DAppletService *> children;
    for (auto service : std::as_const(m_services)) {
        if (service)
            children.insert(service->parentService(), service);
    }

    // A child can still use its parent service's QML root during shutdown.
    const auto destroyChildren = [&](auto &self, DAppletService *parent) -> void {
        for (auto service : children.values(parent)) {
            self(self, service);
            m_services.remove(service->pluginId());
            destroyService(service);
        }
    };
    destroyChildren(destroyChildren, nullptr);
}

void DAppletLoader::exec(const AppletList &applets)
{
    for (const auto &applet : applets) {
        AppletList batch;
        loadTree(applet, batch);
        for (const auto &item : std::as_const(batch))
            createRootObject(item);
        for (const auto &item : std::as_const(batch))
            init(item);
    }
}

void DAppletLoader::refresh(DContainment *parent, const QString &pluginId)
{
    if (!parent)
        return;

    const auto added = createChildren(parent, pluginId);
    exec(added);

    if (pluginId.isEmpty())
        return;

    const auto children = parent->applets();
    for (auto child : children) {
        // The host root is shared. Only descend into explicitly requested branches.
        if (parent == m_rootContainment && !m_services.contains(child->pluginId()))
            continue;
        if (!added.contains(child))
            refresh(qobject_cast<DContainment *>(child), pluginId);
    }
}

void DAppletLoader::loadTree(QPointer<DApplet> applet, AppletList &batch)
{
    if (!isActive(applet))
        return;

    const auto id = applet->pluginId();
    {
        Benchmark benchmark(QString("Load applet %1").arg(id));
        if (!applet->load()) {
            qCWarning(dsLoaderLog) << "Plugin load failed:" << id;
            removeInstance(applet);
            return;
        }
    }
    if (!isActive(applet))
        return;

    batch.append(applet);
    if (auto container = qobject_cast<DContainment *>(applet)) {
        const auto children = createChildren(container);
        for (const auto &child : children)
            loadTree(child, batch);
    }
}

DAppletLoader::AppletList DAppletLoader::createChildren(DContainment *parent, const QString &pluginId)
{
    const auto data = parent->appletData();
    auto configs = parent == m_rootContainment ? m_appletConfigs : data.groupList();
    const bool explicitGroup = parent != m_rootContainment && data.toMap().contains("Group");
    if (parent != m_rootContainment && !explicitGroup) {
        const auto children = DPluginLoader::instance()->childrenPlugin(parent->pluginId());
        for (const auto &child : children)
            configs.append(DAppletData::fromPluginMetaData(child));
    }

    QHash<QString, QList<DAppletData>> configsByPlugin;
    QStringList pluginOrder;
    for (const auto &item : std::as_const(configs)) {
        const auto id = item.pluginId();
        if (!pluginId.isEmpty() && id != pluginId)
            continue;
        if (explicitGroup && DPluginLoader::instance()->plugin(id).value("Parent").toString() != parent->pluginId())
            continue;
        auto &items = configsByPlugin[id];
        if (items.isEmpty())
            pluginOrder.append(id);
        if (!items.contains(item))
            items.append(item);
    }

    // Only a complete configuration list can retire a whole plugin from a container.
    if (parent != m_rootContainment && pluginId.isEmpty()) {
        const auto children = parent->applets();
        for (auto child : children) {
            if (!configsByPlugin.contains(child->pluginId()))
                removeInstance(child);
        }
    }

    AppletList added;
    for (const auto &id : std::as_const(pluginOrder))
        added.append(syncApplets(parent, configsByPlugin.value(id)));
    return added;
}

void DAppletLoader::removeInstance(DApplet *applet)
{
    auto parent = applet ? qobject_cast<DContainment *>(applet->parentApplet()) : nullptr;
    if (!parent || !parent->applets().contains(applet))
        return;

    Q_EMIT applet->aboutToRemove();
    if (auto container = qobject_cast<DContainment *>(applet)) {
        const auto children = container->applets();
        for (auto child : children)
            removeInstance(child);
    }
    parent->removeApplet(applet);
}

// Prepare a complete snapshot from values only, before touching any live objects.
struct InstancePlan {
    QStringList order;
    QHash<QString, QVariantMap> data;
};

static std::optional<InstancePlan>
prepareInstances(const QString &pluginId, const QList<QVariantMap> &appletConfigs, const QList<QVariantMap> &targets, const QString &defaultId)
{
    QHash<QString, QVariantMap> saved;
    for (const auto &item : appletConfigs)
        saved.insert(item.value("Id").toString(), item);

    InstancePlan plan;
    const bool useAppletConfigs = targets.size() == 1 && targets.first().value("Id").toString().isEmpty();
    const auto &instances = useAppletConfigs ? appletConfigs : targets;
    for (const auto &instance : instances) {
        const auto &target = useAppletConfigs ? targets.first() : instance;
        auto id = instance.value("Id").toString();
        if (target.value("PluginId").toString() != pluginId || (instances.size() > 1 && id.isEmpty()) || plan.data.contains(id))
            return std::nullopt;

        auto data = saved.value(id, saved.value(QString()));
        data.insert(target);
        if (id.isEmpty())
            id = defaultId;
        if (!id.isEmpty())
            data.insert("Id", id);
        plan.data.insert(id, data);
        plan.order.append(id);
    }
    return plan;
}

DAppletLoader::AppletList DAppletLoader::syncApplets(DContainment *parent, const QList<DAppletData> &appletConfigs)
{
    const auto id = appletConfigs.first().pluginId();
    DAppletService *service = nullptr;
    QList<QVariantMap> targets;
    if (!m_disabledPlugins.contains(id)) {
        service = loadService(id);
        if (!service)
            return {};
        const auto snapshot = service->targets();
        for (const auto &target : snapshot)
            targets.append(target.toMap());
    }

    QList<QVariantMap> saved;
    for (const auto &item : appletConfigs)
        saved.append(item.toMap());
    QList<DApplet *> existing;
    const auto children = parent->applets();
    for (auto child : children) {
        if (child->pluginId() == id)
            existing.append(child);
    }
    auto plan = prepareInstances(id, saved, targets, existing.isEmpty() ? QString() : existing.first()->id());
    if (!plan) {
        qCWarning(dsLoaderLog) << "Invalid target snapshot for" << id;
        return {};
    }

    for (auto applet : std::as_const(existing)) {
        const auto key = applet->id();
        if (!plan->data.contains(key)) {
            removeInstance(applet);
            continue;
        }
        const auto data = plan->data.take(key);
        const auto previous = applet->appletData().toMap();
        if (data == previous)
            continue;
        applet->setAppletData(DAppletData(data));
        if (previous.value("Group") != data.value("Group"))
            refresh(qobject_cast<DContainment *>(applet));
    }

    AppletList added;
    for (const auto &key : std::as_const(plan->order)) {
        if (!plan->data.contains(key))
            continue;
        if (auto child = parent->createApplet(DAppletData(plan->data.value(key)), service))
            added.append(child);
    }
    return added;
}

DS_END_NAMESPACE
