// SPDX-FileCopyrightText: 2023 -2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletloader.h"
#include "appletconfigmanager.h"
#include "pluginloader.h"
#include "applet.h"
#include "containment.h"
#include "appletdata.h"
#include "qmlengine.h"

#include <dobject_p.h>

#include <DWindowManagerHelper>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLoggingCategory>
#include <QMap>
#include <QSet>
#include <QTranslator>

DS_BEGIN_NAMESPACE
DCORE_USE_NAMESPACE;
DGUI_USE_NAMESPACE

Q_LOGGING_CATEGORY(dsLoaderLog, "org.deepin.dde.shell.loader")

namespace {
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
            const auto elasped = m_timer.elapsed();
            if (elasped >= m_timeout) {
                qCWarning(dsLoaderLog) << qPrintable(m_text) << ": elasped time [" << elasped << "].";
            }
        }
    private:
        QString m_text;
        int m_timeout = 100;
        QElapsedTimer m_timer;
    };
}

class DAppletLoaderPrivate : public DObjectPrivate
{
public:
    explicit DAppletLoaderPrivate(DAppletLoader *qq)
        : DTK_CORE_NAMESPACE::DObjectPrivate(qq)
    {
    }
    QList<DAppletData> groupList(DApplet *applet, const DAppletData &data) const
    {
        if (!data.groupList().isEmpty())
            return data.groupList();

        QList<DAppletData> groups;
        const auto children = DPluginLoader::instance()->childrenPlugin(applet->pluginMetaData().pluginId());
        for (const auto &item : children) {
            groups << DAppletData::fromPluginMetaData(item);
        }
        return groups;
    }

    ~DAppletLoaderPrivate()
    {
        for (const auto &tl : std::as_const(m_pluginTranslators)) {
            tl->deleteLater();
        }
    }

    bool doLoad(DApplet *applet);
    void doCreateRootObject(DApplet *applet);
    bool doInit(DApplet *applet);

    bool load(DApplet *applet);
    void createRootObject(DApplet *applet);
    void init(DApplet *applet);
    void initialize(DApplet *applet);
    void start(DApplet *applet);
    void cancel(DApplet *applet);

    void createChildren(DApplet *applet);
    DApplet *findApplet(DApplet *applet, const QString &pluginId) const;
    DApplet *parentApplet(const QString &pluginId) const;
    void fail(const QString &pluginId, const QString &reason);

    void loadTranslation(const DPluginMetaData &pluginData);
    void removeTranslation(const QString &pluginId);
    void removeTranslations(const QString &pluginId);

    QPointer<DApplet> m_applet = nullptr;
    QPointer<AppletConfigManager> m_configManager = nullptr;
    QString m_pluginId;
    QMap<QString, QTranslator *> m_pluginTranslators;
    QHash<QString, QList<DAppletData>> m_dependents;
    QSet<DApplet *> m_queued;

    D_DECLARE_PUBLIC(DAppletLoader);
};

DAppletLoader::DAppletLoader(DApplet *applet, AppletConfigManager *configManager, QObject *parent)
    : QObject(parent)
    , DObject(*new DAppletLoaderPrivate(this))
{
    D_D(DAppletLoader);
    d->m_applet = applet;
    d->m_configManager = configManager;
    Q_ASSERT(configManager);
}

DAppletLoader::~DAppletLoader()
{

}

void DAppletLoader::setPluginId(const QString &pluginId)
{
    D_D(DAppletLoader);
    d->m_pluginId = pluginId;
}

void DAppletLoader::exec()
{
    D_D(DAppletLoader);
    auto applet = d->m_applet.data();

    if (!applet || (d->m_pluginId.isEmpty() && !d->m_queued.isEmpty()))
        return;

    if (!d->m_pluginId.isEmpty()) {
        applet = d->findApplet(applet, d->m_pluginId);
        if (applet) {
            return;
        }
        auto containment = qobject_cast<DContainment *>(d->parentApplet(d->m_pluginId));
        if (!containment) {
            d->fail(d->m_pluginId, QStringLiteral("Parent containment was not found."));
            return;
        }

        DAppletData data(d->m_pluginId);
        const auto after = DPluginLoader::instance()->plugin(d->m_pluginId).value("InitAfter").toString();
        if (!after.isEmpty()) {
            auto dependency = d->findApplet(containment, after);
            if (!dependency || dependency->parentApplet() != containment || d->m_queued.contains(dependency))
                return;
            for (const auto &item : d->m_dependents.value(after)) {
                if (item.pluginId() == d->m_pluginId)
                    data = item;
            }
        }
        applet = containment->createApplet(data);
        if (!applet) {
            d->fail(d->m_pluginId, QStringLiteral("Failed to create applet in its parent containment."));
            return;
        }
    }

    d->start(applet);
}

void DAppletLoaderPrivate::start(DApplet *applet)
{
    loadTranslation(applet->pluginMetaData());
    if (!load(applet))
        return;

    for (auto parent = applet->parentApplet(); parent; parent = parent->parentApplet()) {
        if (m_queued.contains(parent))
            return;
    }
    createRootObject(applet);
    init(applet);
}

void DAppletLoaderPrivate::cancel(DApplet *applet)
{
    m_queued.remove(applet);
    if (auto containment = qobject_cast<DContainment *>(applet)) {
        for (auto child : containment->applets())
            cancel(child);
    }
}

void DAppletLoader::remove(const QString &pluginId)
{
    D_D(DAppletLoader);
    auto applet = d->findApplet(d->m_applet, pluginId);
    if (auto containment = applet ? qobject_cast<DContainment *>(applet->parentApplet()) : nullptr) {
        for (const auto &item : d->m_dependents.value(pluginId))
            remove(item.pluginId());
        d->cancel(applet);
        containment->removeApplet(applet);
        d->removeTranslations(pluginId);
    }
}

DApplet *DAppletLoader::applet() const
{
    D_DC(DAppletLoader);
    return d->m_applet;
}

void DAppletLoaderPrivate::doCreateRootObject(DApplet *applet)
{
    if (applet->pluginMetaData().url().isEmpty())
        return;

    DQmlEngine *engine = new DQmlEngine(applet, applet);
    QObject::connect(engine, &DQmlEngine::createFinished, applet, [this, applet, engine]() {
        auto rootObject = engine->rootObject();
        applet->setRootObject(rootObject);
        engine->completeCreate();
        if (!rootObject) {
            D_Q(DAppletLoader);
            qCWarning(dsLoaderLog) << "Create root failed:" << applet->pluginId();
            Q_EMIT q->failed(applet->pluginId());
        } else {
            qCDebug(dsLoaderLog) << "Created rootObject for the applet:" << applet->pluginId();
        }
    });
    qCDebug(dsLoaderLog) << "Begin to create rootObject the applet:" << applet->pluginId();
    QMetaObject::invokeMethod(engine, [engine]() {
        if (!engine->create()) {
            engine->deleteLater();
        }
    }, Qt::QueuedConnection);
}

bool DAppletLoaderPrivate::doLoad(DApplet *applet)
{
    D_Q(DAppletLoader);
    Benchmark benchmark(QString("Load applet %1").arg(applet->pluginId()));
    Q_UNUSED(benchmark);
    if (!applet->load()) {
        qCWarning(dsLoaderLog) << "Plugin load failed:" << applet->pluginId();
        if (auto containment = qobject_cast<DContainment *>(applet->parentApplet())) {
            containment->removeApplet(applet);
        }
        Q_EMIT q->failed(applet->pluginId());
        return false;
    }
    return true;
}

bool DAppletLoaderPrivate::doInit(DApplet *applet)
{
    D_Q(DAppletLoader);
    Benchmark benchmark(QString("Init applet %1").arg(applet->pluginId()));
    Q_UNUSED(benchmark);
    if (!applet->init()) {
        qCWarning(dsLoaderLog) << "Plugin init failed:" << applet->pluginId();
        if (auto containment = qobject_cast<DContainment *>(applet->parentApplet())) {
            containment->removeApplet(applet);
        }
        Q_EMIT q->failed(applet->pluginId());
        return false;
    }
    return true;
}

void DAppletLoaderPrivate::createChildren(DApplet *applet)
{
    auto containment = qobject_cast<DContainment *>(applet);
    if (!containment)
        return;

    const auto groups = groupList(applet, applet->appletData());
    QHash<QString, QString> after;
    for (const auto &item : groups) {
        const auto id = item.pluginId();
        m_dependents.remove(id);
        after.insert(id, DPluginLoader::instance()->plugin(id).value("InitAfter").toString());
    }

    for (const auto &item : groups) {
        const auto id = item.pluginId();
        if (!after.value(id).isEmpty()) {
            // Limit dependencies to this configured sibling group. Never load a missing prerequisite.
            QSet<QString> visited;
            auto current = id;
            while (!current.isEmpty() && after.contains(current) && !visited.contains(current)) {
                visited.insert(current);
                current = after.value(current);
            }
            if (!current.isEmpty()) {
                fail(id, visited.contains(current) ? QStringLiteral("Cyclic InitAfter dependency.") : QStringLiteral("Missing InitAfter sibling: ") + current);
                continue;
            }
            // Do not create the consumer yet: its QML can access the prerequisite before init().
            m_dependents[after.value(id)].append(item);
            continue;
        }
        if (m_configManager->isAppletEnabled(id) && !findApplet(m_applet, id))
            containment->createApplet(item);
    }
}

DApplet *DAppletLoaderPrivate::findApplet(DApplet *applet, const QString &pluginId) const
{
    if (!applet)
        return nullptr;
    if (applet->pluginId() == pluginId)
        return applet;

    auto containment = qobject_cast<DContainment *>(applet);
    if (!containment)
        return nullptr;

    const auto children = containment->applets();
    for (const auto &child : children) {
        if (auto result = findApplet(child, pluginId))
            return result;
    }
    return nullptr;
}

DApplet *DAppletLoaderPrivate::parentApplet(const QString &pluginId) const
{
    const auto parentPlugin = DPluginLoader::instance()->parentPlugin(pluginId);
    if (!parentPlugin.isValid())
        return m_applet;

    return findApplet(m_applet, parentPlugin.pluginId());
}

void DAppletLoaderPrivate::fail(const QString &pluginId, const QString &reason)
{
    D_Q(DAppletLoader);
    qCWarning(dsLoaderLog) << reason << pluginId;
    Q_EMIT q->failed(pluginId);
}

bool DAppletLoaderPrivate::load(DApplet *applet)
{
    if (!doLoad(applet)) {
        return false;
    }

    createChildren(applet);

    if (auto containment = qobject_cast<DContainment *>(applet)) {
        auto applets = containment->applets();
        for (const auto &child : std::as_const(applets)) {

            load(child);
        }
    }
    return true;
}

void DAppletLoaderPrivate::createRootObject(DApplet *applet)
{
    if (applet->pluginMetaData().value("AsyncInit").toBool())
        return;
    doCreateRootObject(applet);
    if (auto containment = qobject_cast<DContainment *>(applet)) {
        auto applets = containment->applets();
        for (const auto &child : std::as_const(applets)) {

            createRootObject(child);
        }
    }
}

void DAppletLoaderPrivate::init(DApplet *applet)
{
    D_Q(DAppletLoader);
    if (!applet->pluginMetaData().value("AsyncInit").toBool()) {
        initialize(applet);
        return;
    }

    if (m_queued.contains(applet))
        return;
    m_queued.insert(applet);
    QObject::connect(applet, &QObject::destroyed, q, [this, applet] {
        m_queued.remove(applet);
    });
    // Keep QObject and QML access on the GUI thread. Removal precedes deleteLater().
    QMetaObject::invokeMethod(
        q,
        [this, guard = QPointer<DApplet>(applet)] {
            if (guard && m_queued.remove(guard))
                initialize(guard);
        },
        Qt::QueuedConnection);
}

void DAppletLoaderPrivate::initialize(DApplet *applet)
{
    if (!doInit(applet))
        return;

    const bool queued = applet->pluginMetaData().value("AsyncInit").toBool();
    if (queued)
        doCreateRootObject(applet);
    if (auto containment = qobject_cast<DContainment *>(applet)) {
        for (auto child : containment->applets()) {
            if (queued)
                createRootObject(child);
            init(child);
        }
    }

    const auto dependents = m_dependents.value(applet->pluginId());
    auto parent = qobject_cast<DContainment *>(applet->parentApplet());
    if (!parent)
        return;
    for (const auto &item : dependents) {
        const auto id = item.pluginId();
        if (!m_configManager->isAppletEnabled(id) || findApplet(parent, id))
            continue;
        if (auto child = parent->createApplet(item))
            start(child);
        else
            fail(id, QStringLiteral("Failed to create dependent applet."));
    }
}

void DAppletLoaderPrivate::loadTranslation(const DPluginMetaData &pluginData)
{
    const QString baseDir = pluginData.pluginDir();
    const QString pluginId = pluginData.pluginId();

    if (m_pluginTranslators.contains(pluginId) || !m_configManager->isAppletEnabled(pluginId))
        return;

    const QString pluginTranslationDir(baseDir + "/translations/");
    // Not every plugin ships translations; a missing directory is expected,
    // only warn when the directory exists but no matching qm can be loaded.
    if (!QDir(pluginTranslationDir).exists()) {
        qCDebug(dsLoaderLog) << "Skip translation loading, directory does not exist:" << pluginTranslationDir
                             << "plugin id:" << pluginId;
    } else {
        auto translator = new QTranslator(qApp);
        if (translator->load(QLocale::system(), pluginId, QLatin1String("_"), pluginTranslationDir)) {
            m_pluginTranslators[pluginId] = translator;
            qApp->installTranslator(translator);
            qInfo(dsLoaderLog) << "Loaded translation:" << translator->filePath();
        } else {
            qCWarning(dsLoaderLog) << "Failed to load translation:" << pluginTranslationDir << "plugin id:" << pluginId
                                   << "locale:" << QLocale::system().uiLanguages();
            translator->deleteLater();
        }
    }

    const auto children = DPluginLoader::instance()->childrenPlugin(pluginId);
    for (const auto &childPluginData : children) {
        loadTranslation(childPluginData);
    }
}

void DAppletLoaderPrivate::removeTranslation(const QString &pluginId)
{
    if (m_pluginTranslators.contains(pluginId)) {
        qApp->removeTranslator(m_pluginTranslators.value(pluginId));
        m_pluginTranslators.value(pluginId)->deleteLater();
        m_pluginTranslators.remove(pluginId);
    }
}

void DAppletLoaderPrivate::removeTranslations(const QString &pluginId)
{
    const auto children = DPluginLoader::instance()->childrenPlugin(pluginId);
    for (const auto &child : children)
        removeTranslations(child.pluginId());
    removeTranslation(pluginId);
}

DS_END_NAMESPACE
