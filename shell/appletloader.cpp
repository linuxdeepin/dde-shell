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

#include <QMap>
#include <QLoggingCategory>
#include <QElapsedTimer>
#include <QTranslator>
#include <QApplication>
#include <QFile>
#include <QDir>
#include <DWindowManagerHelper>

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
    bool init(DApplet *applet);

    void createChildren(DApplet *applet);
    void refresh(DContainment *parent, const QString &pluginId);
    QList<DAppletData> roots;

    void loadTranslation(const DPluginMetaData &pluginData);
    void removeTranslation(const QString &pluginId);
    void removeTranslations(const QString &pluginId);

    QPointer<DApplet> m_applet = nullptr;
    QPointer<AppletConfigManager> m_configManager = nullptr;
    QMap<QString, QTranslator *> m_pluginTranslators;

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

void DAppletLoader::exec(const QStringList &pluginIds)
{
    D_D(DAppletLoader);
    for (const auto &id : pluginIds)
        d->roots.append(DAppletData(id));
    // Re-read the latest snapshot outside the service callback. Even when
    // targets are empty the root scope remains subscribed for hotplug.
    connect(DPluginLoader::instance(), &DPluginLoader::targetsChanged, this, [this](const QString &id) {
        D_D(DAppletLoader);
        if (auto root = qobject_cast<DContainment *>(d->m_applet.data())) {
            d->refresh(root, id);
            if (!DPluginLoader::instance()->isEnabled(id))
                d->removeTranslations(id);
        }
    }, Qt::QueuedConnection);
    d->refresh(qobject_cast<DContainment *>(d->m_applet.data()), {});
}

void DAppletLoaderPrivate::refresh(DContainment *parent, const QString &pluginId)
{
    if (!parent)
        return;
    const auto groups = parent == m_applet.data() ? roots : groupList(parent, parent->appletData());
    QList<DApplet *> added;
    for (const auto &item : groups) {
        if (pluginId.isEmpty() || item.pluginId() == pluginId)
            added.append(DPluginLoader::instance()->reconcile(parent, item));
    }
    // Preload peers before running load/init so cross-plugin lookups work.
    for (auto child : std::as_const(added)) {
        loadTranslation(child->pluginMetaData());
        if (load(child)) {
            createRootObject(child);
            init(child);
        }
    }
    if (!pluginId.isEmpty()) {
        const auto children = parent->applets();
        for (auto child : children) {
            if (!added.contains(child))
                refresh(qobject_cast<DContainment *>(child), pluginId);
        }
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
    QObject::connect(applet, &DApplet::aboutToRemove, engine, [engine] {
        engine->disconnect();
        engine->setProperty("_ds_cancelled", true);
        engine->deleteLater();
    });
    QObject::connect(engine, &DQmlEngine::createFinished, applet, [this, applet, engine]() {
        auto rootObject = engine->rootObject();
        if (!rootObject) {
            D_Q(DAppletLoader);
            qCWarning(dsLoaderLog) << "Create root failed:" << applet->pluginId();
            DPluginLoader::instance()->removeInstance(applet);
            Q_EMIT q->failed(applet->pluginId());
            return;
        }
        applet->setRootObject(rootObject);
        engine->completeCreate();
    });
    qCDebug(dsLoaderLog) << "Begin to create rootObject the applet:" << applet->pluginId();
    QMetaObject::invokeMethod(engine, [engine]() {
        if (engine->property("_ds_cancelled").toBool())
            return;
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
        DPluginLoader::instance()->removeInstance(applet);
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
        DPluginLoader::instance()->removeInstance(applet);
        Q_EMIT q->failed(applet->pluginId());
        return false;
    }
    return true;
}

void DAppletLoaderPrivate::createChildren(DApplet *applet)
{
    if (auto containment = qobject_cast<DContainment *>(applet)) {
        const auto data = applet->appletData();
        auto groups = groupList(applet, data);
        for (const auto &item : std::as_const(groups)) {
            DPluginLoader::instance()->reconcile(containment, item);
        }
    }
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
    doCreateRootObject(applet);
    if (auto containment = qobject_cast<DContainment *>(applet)) {
        auto applets = containment->applets();
        for (const auto &child : std::as_const(applets)) {

            createRootObject(child);
        }
    }
}

bool DAppletLoaderPrivate::init(DApplet *applet)
{
    if (!doInit(applet))
        return false;

    if (auto containment = qobject_cast<DContainment *>(applet)) {
        QList<DApplet *> applets = containment->applets();
        for (const auto &child : std::as_const(applets)) {
            init(child);
        }
    }
    return true;
}

void DAppletLoaderPrivate::loadTranslation(const DPluginMetaData &pluginData)
{
    const QString baseDir = pluginData.pluginDir();
    const QString pluginId = pluginData.pluginId();

    if (!m_configManager->isAppletEnabled(pluginId) || m_pluginTranslators.contains(pluginId))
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
