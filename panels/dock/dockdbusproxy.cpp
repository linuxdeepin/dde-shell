// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "docksettings.h"
#include "dsglobal.h"
#include "constants.h"
#include "dockpanel.h"
#include "dockservice.h"
#include "dockdbusproxy.h"

#include <QJsonObject>
#include <QObject>
#include <QQuickWindow>
#include <pluginloader.h>

#ifdef HAVE_DDE_API_EVENTLOGGER
#include <dde-api/eventlogger.hpp>
#endif

#include <DWindowManagerHelper>
#include <appletbridge.h>

DGUI_USE_NAMESPACE
DS_USE_NAMESPACE
namespace {
constexpr auto DockVersionV1 = "1.0";
constexpr qint64 EVENT_LOGGER_TRAY_PLUGIN_LIST = 1000610007;

QList<DS_NAMESPACE::DAppletDock *> dockApplets(dock::DockPanel *panel)
{
    QList<DS_NAMESPACE::DAppletDock *> list;
    if (!panel) return list;

    for (auto *applet : panel->applets()) {
        if (applet->pluginMetaData().value("dock").toMap().value("version").toString() == DockVersionV1) {
            if (auto dockApplet = qobject_cast<DS_NAMESPACE::DAppletDock *>(applet)) {
                list.append(dockApplet);
            }
        }
    }
    return list;
}
}
namespace dock {
DockDBusProxy::DockDBusProxy(DockService *service)
    : QObject(service)
    , m_service(service)
    , m_oldDockApplet(nullptr)
    , m_trayApplet(nullptr)
{
    registerPluginInfoMetaType();
    connect(
        service,
        &DockService::outputsChanged,
        this,
        [this] {
            Q_EMIT frontendChanged(frontendWindowRect());
        },
        Qt::QueuedConnection);
    // TODO: DQmlGlobal maybe missing a  signal which named `appletListChanged`?
    QTimer *timer = new QTimer(this);
    timer->setInterval(1000);
    connect(timer, &QTimer::timeout, this, [this, timer] {
        if (trayApplet()) {
            timer->stop();
            timer->deleteLater();
            // Log the initial plugin list after 30s delay to ensure the list has fully loaded
            QTimer::singleShot(30000, this, [this]() {
                logInitialPluginState();
            });
        }
    });
    timer->start();
}

DockPanel *DockDBusProxy::compatibilityPanel() const
{
    auto root = qobject_cast<DContainment *>(DPluginLoader::instance()->rootApplet());
    if (!root)
        return nullptr;
    const auto children = root->applets();
    for (auto child : children) {
        if (auto panel = qobject_cast<DockPanel *>(child);
            panel && panel->compatibility() && panel->dockScreen() && panel->window() && panel->dockScreen() == panel->window()->screen())
            return panel;
    }
    return nullptr;
}

void DockDBusProxy::observe(DockPanel *panel)
{
    connect(panel, &DockPanel::frontendWindowRectChanged, this, [this, panel](const QRect &rect) {
        if (compatibilityPanel() == panel)
            Q_EMIT frontendChanged(rect);
    });
    auto refresh = [this, panel] {
        updateDockPluginsVisible(panel, DockSettings::instance()->pluginsVisible());
    };
    connect(DockSettings::instance(), &DockSettings::pluginsVisibleChanged, panel, refresh);
    connect(panel, &DockPanel::rootObjectChanged, panel, refresh);
    for (auto *item : dockApplets(panel)) {
        connect(item, &DAppletDock::supportedChanged, panel, [this, panel, refresh] {
            refresh();
            if (compatibilityPanel() == panel)
                Q_EMIT pluginsChanged();
        });
    }
}

QObject *DockDBusProxy::trayApplet()
{
    DAppletBridge bridge("org.deepin.ds.dock.tray");
    QObject *currentApplet = bridge.service();
    if (m_trayApplet.data() == currentApplet) {
        return m_trayApplet.data();
    }

    if (m_trayApplet) {
        QObject::disconnect(m_trayApplet.data(), SIGNAL(pluginsChanged()), this, SIGNAL(pluginsChanged()));
        QObject::disconnect(m_trayApplet.data(), SIGNAL(pluginVisibleChanged(QString,bool)), this, SIGNAL(pluginVisibleChanged(QString,bool)));
    }

    m_trayApplet = currentApplet;
    if (m_trayApplet) {
        QObject::connect(m_trayApplet.data(), SIGNAL(pluginsChanged()), this, SIGNAL(pluginsChanged()), Qt::UniqueConnection);
        QObject::connect(m_trayApplet.data(), SIGNAL(pluginVisibleChanged(QString,bool)), this, SIGNAL(pluginVisibleChanged(QString,bool)), Qt::UniqueConnection);
    }
    return m_trayApplet.data();
}

QString DockDBusProxy::getAppID(const QString &desktopfile)
{
    if (desktopfile.startsWith("internal/folders/")) return desktopfile;
    const QString desktopLeft = "/applications/";
    const QString desktopSuffix = ".desktop";
    return desktopfile.mid(desktopfile.lastIndexOf(desktopLeft) + desktopLeft.size(), desktopfile.lastIndexOf(desktopSuffix) - desktopfile.lastIndexOf(desktopLeft) - desktopLeft.size());
}

QRect DockDBusProxy::windowGeometry() const
{
    auto panel = compatibilityPanel();
    return panel ? panel->geometry() : QRect();
}

QRect DockDBusProxy::geometry()
{
    auto panel = compatibilityPanel();
    return panel ? panel->contentRectOnScreen() : QRect();
}

void DockDBusProxy::updateDockPluginsVisible(DockPanel *panel, const QVariantMap &pluginsVisible)
{
    for (auto *dockApplet : dockApplets(panel)) {
        if (!dockApplet->isSupported()) {
            continue;
        }
        DockItemInfo itemInfo = dockApplet->dockItemInfo();
        QString itemKey = itemInfo.itemKey;
        if (pluginsVisible.contains(itemKey)) {
           dockApplet->setVisible(pluginsVisible[itemKey].toBool());
        } else {
            auto settingPluginsVisible = DockSettings::instance()->pluginsVisible();
            settingPluginsVisible[itemKey] = true;
            DockSettings::instance()->setPluginsVisible(settingPluginsVisible);
        }
    }
}

QRect DockDBusProxy::frontendWindowRect()
{
    auto panel = compatibilityPanel();
    return panel ? panel->frontendWindowRect() : QRect();
}

Position DockDBusProxy::position()
{
    return DockSettings::instance()->position();
}

void DockDBusProxy::setPosition(Position position)
{
    DockSettings::instance()->setPosition(position);
}

HideMode DockDBusProxy::hideMode()
{
    return DockSettings::instance()->hideMode();
}

void DockDBusProxy::setHideMode(HideMode mode)
{
    DockSettings::instance()->setHideMode(mode);
}

HideState DockDBusProxy::hideState()
{
    auto panel = compatibilityPanel();
    return panel ? panel->hideState() : Hide;
}

uint DockDBusProxy::windowSizeEfficient()
{
    return DockSettings::instance()->dockSize();
}

void DockDBusProxy::setWindowSizeEfficient(uint size)
{
    qDebug() << size;
    if (size >= MIN_DOCK_SIZE && size <= MAX_DOCK_SIZE)
        DockSettings::instance()->setDockSize(size);
}

uint DockDBusProxy::windowSizeFashion()
{
    return DockSettings::instance()->dockSize();
}

void DockDBusProxy::setWindowSizeFashion(uint size)
{
    if (size >= MIN_DOCK_SIZE && size <= MAX_DOCK_SIZE)
        DockSettings::instance()->setDockSize(size);
}

int DockDBusProxy::displayMode()
{
    return DockSettings::instance()->itemAlignment();
}

void DockDBusProxy::setDisplayMode(int displayMode)
{
    DockSettings::instance()->setItemAlignment(static_cast<ItemAlignment>(displayMode));
}

bool DockDBusProxy::RequestDock(const QString &desktopFile, int index) {
    Q_UNUSED(index);
    QString id = getAppID(desktopFile);
    if (id.isEmpty())
        return false;

    DAppletBridge bridge("org.deepin.ds.dock.taskmanager");
    auto appletItem = bridge.applet();
    if (nullptr == appletItem)
        return false;
    bool res = true;
    QMetaObject::invokeMethod(appletItem, "RequestDock", Qt::DirectConnection, Q_RETURN_ARG(bool, res), Q_ARG(QString, id));
    return res;
}

bool DockDBusProxy::IsDocked(const QString &desktopFile)
{
    QString id = getAppID(desktopFile);
    if (id.isEmpty())
        return false;

    DAppletBridge bridge("org.deepin.ds.dock.taskmanager");
    auto appletItem = bridge.applet();
    if (nullptr == appletItem)
        return false;
    bool res = true;
    QMetaObject::invokeMethod(appletItem, "IsDocked", Qt::DirectConnection, Q_RETURN_ARG(bool, res), Q_ARG(QString, id));
    return res;
}

bool DockDBusProxy::RequestUndock(const QString &desktopFile)
{
    QString id = getAppID(desktopFile);
    DAppletBridge bridge("org.deepin.ds.dock.taskmanager");
    auto appletItem = bridge.applet();
    if (nullptr == appletItem)
        return false;
    bool res = true;
    QMetaObject::invokeMethod(appletItem, "RequestUndock", Qt::DirectConnection, Q_RETURN_ARG(bool, res), Q_ARG(QString, id));
    return res;
}

void DockDBusProxy::ActivateWindow(uint32_t win)
{
    qDebug() << "ActivateWindow" << win;
    
    // 通过 taskmanager 来激活窗口，避免直接依赖 X11Utils
    DAppletBridge bridge("org.deepin.ds.dock.taskmanager");
    auto appletItem = bridge.applet();
    if (appletItem) {
        QMetaObject::invokeMethod(appletItem, "activateWindow", Qt::QueuedConnection, Q_ARG(uint32_t, win));
    } else {
        qWarning() << "Cannot activate window: taskmanager applet not available";
    }
}

QStringList DockDBusProxy::GetLoadedPlugins()
{
    // TODO: implement this function
    return QStringList();
}

DockItemInfos DockDBusProxy::plugins()
{
    DockItemInfos iteminfos;
    if (auto *tray = trayApplet()) {
        QMetaObject::invokeMethod(tray, "dockItemInfos", Qt::DirectConnection, qReturnArg(iteminfos));
    }

    for (auto *dockApplet : dockApplets(compatibilityPanel())) {
        if (!dockApplet->isSupported()) {
            continue;
        }
        iteminfos.append(dockApplet->dockItemInfo());
    }

    return iteminfos;
}

void DockDBusProxy::logInitialPluginState()
{
    QStringList visibleItemKeys;
    for (const auto &info : plugins()) {
        if (info.visible) {
            visibleItemKeys.append(info.itemKey);
        }
    }

#ifdef HAVE_DDE_API_EVENTLOGGER
    DDE_EventLogger::EventLogger::instance().writeEventLog(
        DDE_EventLogger::EventLoggerData(EVENT_LOGGER_TRAY_PLUGIN_LIST, QStringLiteral("dock_init"), {
            {QStringLiteral("tray_plugin_list"), visibleItemKeys.join(QStringLiteral(","))}
        }));
#endif
}

void DockDBusProxy::logCurrentVisiblePluginList(const QString &changedItemKey, bool changedVisible)
{
    QStringList visibleItemKeys;
    for (const auto &info : plugins()) {
        if (info.itemKey == changedItemKey) {
            if (changedVisible)
                visibleItemKeys.append(info.itemKey);
        } else if (info.visible) {
            visibleItemKeys.append(info.itemKey);
        }
    }

#ifdef HAVE_DDE_API_EVENTLOGGER
    DDE_EventLogger::EventLogger::instance().writeEventLog(
        DDE_EventLogger::EventLoggerData(EVENT_LOGGER_TRAY_PLUGIN_LIST, QStringLiteral("dock_plugins_changed"), {
            {QStringLiteral("tray_plugin_list"), visibleItemKeys.join(QStringLiteral(","))}
        }));
#endif
}

void DockDBusProxy::ReloadPlugins()
{
    m_service->ReloadPlugins();
}

void DockDBusProxy::callShow()
{
    m_service->callShow();
}

void DockDBusProxy::setItemOnDock(const QString &settingKey, const QString &itemKey, bool visible)
{
    for (auto *dockApplet : dockApplets(compatibilityPanel())) {
        const auto info = dockApplet->dockItemInfo();
        if (info.itemKey == itemKey && info.settingKey == settingKey) {
            if (info.visible == visible)
                return;
            dockApplet->setVisible(visible);
            auto pluginsVisible = DockSettings::instance()->pluginsVisible();
            pluginsVisible[itemKey] = visible;
            DockSettings::instance()->setPluginsVisible(pluginsVisible);
            Q_EMIT pluginVisibleChanged(itemKey, visible);
            logCurrentVisiblePluginList(itemKey, visible);
            return;
        }
    }

    if (auto *tray = trayApplet())
        QMetaObject::invokeMethod(tray, "setItemOnDock", Qt::DirectConnection, settingKey, itemKey, visible);
}

void DockDBusProxy::setPluginVisible(const QString &pluginName, bool visible)
{
    // TODO: implement this function
    Q_UNUSED(pluginName)
    Q_UNUSED(visible)
}

bool DockDBusProxy::getPluginVisible(const QString &pluginName)
{
    // TODO: implement this function
    Q_UNUSED(pluginName)
    return true;
}

QString DockDBusProxy::getPluginKey(const QString &pluginName)
{
    // TODO: implement this function
    Q_UNUSED(pluginName)
    return QString();
}

void DockDBusProxy::resizeDock(int offset, bool dragging)
{
    Q_UNUSED(dragging)
    if (offset >= MIN_DOCK_SIZE && offset <= MAX_DOCK_SIZE)
        DockSettings::instance()->setDockSize(offset);
}

bool DockDBusProxy::showInPrimary() const
{
    return DockSettings::instance()->showInPrimary();
}

void DockDBusProxy::setShowInPrimary(bool newShowInPrimary)
{

    DockSettings::instance()->setShowInPrimary(newShowInPrimary);
}

bool DockDBusProxy::locked() const
{
    return DockSettings::instance()->locked();
}

void DockDBusProxy::setLocked(bool newLocked)
{
    if (DockSettings::instance()->locked() == newLocked)
        return;

    DockSettings::instance()->setLocked(newLocked);
}

}
