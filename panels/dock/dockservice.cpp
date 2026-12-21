// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dockservice.h"
#include "dockadaptor.h"
#include "dockdaemonadaptor.h"
#include "dockdbusproxy.h"
#include "dockfrontadaptor.h"

#include <QCursor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QTimer>
#include <QUuid>
#include <QtWaylandClient/private/qwaylandscreen_p.h>

namespace dock {

DockService::DockService(QObject *parent)
    : DAppletService(parent)
{
}

bool DockService::init()
{
    // Normalize persisted and live changes once, including periods without a panel.
    const auto normalizeAlignment = [this] {
        if (m_settings->itemAlignment() != ItemAlignment::FashionAlignment)
            return;
        if (!m_settings->fashionModeEnabled())
            m_settings->setItemAlignment(ItemAlignment::CenterAlignment);
        else if (m_settings->position() == Position::Left || m_settings->position() == Position::Right)
            m_settings->setPosition(Position::Bottom);
    };
    normalizeAlignment();
    connect(m_settings, &DockSettings::itemAlignmentChanged, this, normalizeAlignment);
    connect(m_settings, &DockSettings::fashionModeEnabledChanged, this, normalizeAlignment);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &DockService::scheduleRefresh);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &DockService::scheduleRefresh);
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, &DockService::scheduleRefresh);
    connect(m_settings, &DockSettings::enableShowDesktopChanged, this, &DockService::enableShowDesktopChanged);
    connect(m_settings, &DockSettings::policyChanged, this, [this] {
        scheduleRefresh();
        notifyPolicy();
        Q_EMIT policyChanged();
    });
    refresh();

    new DockAdaptor(this);
    m_proxy = new DockDBusProxy(this);
    new DockFrontAdaptor(m_proxy);
    auto daemon = new DockDaemonAdaptor(m_proxy);
    connect(m_proxy, &DockDBusProxy::frontendChanged, daemon, &DockDaemonAdaptor::FrontendWindowRectChanged);
    connect(m_settings, &DockSettings::positionChanged, daemon, &DockDaemonAdaptor::PositionChanged);
    connect(m_settings, &DockSettings::dockSizeChanged, daemon, &DockDaemonAdaptor::WindowSizeEfficientChanged);
    connect(m_settings, &DockSettings::dockSizeChanged, daemon, &DockDaemonAdaptor::WindowSizeFashionChanged);
    connect(m_settings, &DockSettings::hideModeChanged, daemon, &DockDaemonAdaptor::HideModeChanged);
    connect(m_settings, &DockSettings::itemAlignmentChanged, daemon, &DockDaemonAdaptor::DisplayModeChanged);
    connect(m_settings, &DockSettings::lockedChanged, daemon, &DockDaemonAdaptor::LockedChanged);

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        for (const auto &name : {QStringLiteral("org.deepin.ds.Dock"), QStringLiteral("org.deepin.dde.Dock1"),
                                 QStringLiteral("org.deepin.dde.daemon.Dock1")}) {
            const auto path = "/" + QString(name).replace('.', '/');
            QObject *object = name == "org.deepin.ds.Dock" ? static_cast<QObject *>(this) : m_proxy;
            if (!bus.registerObject(path, name, object))
                return false;
            m_paths.append(path);
            if (name != "org.deepin.dde.Dock1") {
                if (!bus.registerService(name))
                    return false;
                m_names.append(name);
            }
        }
    }
    notifyPolicy();
    return true;
}

void DockService::compositorReady()
{
    const auto name = QStringLiteral("org.deepin.dde.Dock1");
    if (!m_names.contains(name) && QDBusConnection::sessionBus().registerService(name))
        m_names.append(name);
}

void DockService::destroy()
{
    auto bus = QDBusConnection::sessionBus();
    for (const auto &name : std::as_const(m_names))
        bus.unregisterService(name);
    for (const auto &path : std::as_const(m_paths))
        bus.unregisterObject(path);
    m_names.clear();
    m_paths.clear();
}

void DockService::scheduleRefresh()
{
    if (m_pending)
        return;
    m_pending = true;
    QTimer::singleShot(0, this, &DockService::refresh);
}

void DockService::refresh()
{
    m_pending = false;
    QMap<QString, QPointer<QScreen>> outputs;
    QList<QRect> geometries;
    const auto screens = qGuiApp->screens();
    for (auto screen : screens) {
        connect(screen, &QScreen::physicalDotsPerInchChanged, this, &DockService::outputScaleChanged, Qt::UniqueConnection);
        connect(screen, &QScreen::geometryChanged, this, &DockService::scheduleRefresh, Qt::UniqueConnection);
        if (QGuiApplication::platformName() == "wayland") {
            auto native = screen->nativeInterface<QNativeInterface::QWaylandScreen>();
            if (!native || !native->output())
                continue;
        }
        // Qt lists the primary screen first. Keep one panel per mirrored desktop.
        const auto geometry = screen->geometry();
        if (!screen->handle() || geometry.isEmpty() || geometries.contains(geometry))
            continue;
        geometries.append(geometry);
        auto id = m_outputs.key(screen);
        if (id.isEmpty())
            id = screen->property("_ds_outputUuid").toString();
        if (id.isEmpty() || outputs.contains(id))
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        outputs.insert(id, screen);
    }
    const bool bindingsChanged = outputs != m_outputs;
    m_outputs = outputs;
    auto primary = qGuiApp->primaryScreen();
    if (!outputs.values().contains(primary))
        primary = outputs.isEmpty() ? nullptr : outputs.first().data();

    QList<ds::DAppletData> next;
    const bool all = dockDisplayScope() == 2;
    if (all) {
        m_single.clear();
    } else if (dockDisplayScope() == 0 || !outputs.values().contains(m_single)) {
        auto cursor = QGuiApplication::screenAt(QCursor::pos());
        m_single = dockDisplayScope() == 1 && outputs.values().contains(cursor) ? cursor : primary;
    }
    for (auto it = outputs.cbegin(); it != outputs.cend(); ++it) {
        if (!all && it.value() != m_single)
            continue;
        const QString id = all ? "output/" + it.key() : QStringLiteral("single");
        next.append(ds::DAppletData(QVariantMap{{"Id", id}, {"PluginId", pluginId()},
                                                {"OutputId", it.key()}, {"Primary", it.value() == primary}}));
    }
    const bool changed = !std::equal(next.cbegin(), next.cend(), m_targets.cbegin(), m_targets.cend(),
                                     [](const auto &a, const auto &b) { return a.toMap() == b.toMap(); });
    if (!changed && !bindingsChanged)
        return;
    m_targets = next;
    if (changed)
        Q_EMIT targetsChanged();
    Q_EMIT outputsChanged();
    Q_EMIT outputScaleChanged();
}

qreal DockService::outputScale() const
{
    // Shared buffers must stay sharp on the highest-density active output.
    qreal scale = 1;
    for (const auto &target : m_targets) {
        if (auto screen = screenFor(target.value("OutputId").toString()))
            scale = qMax(scale, screen->devicePixelRatio());
    }
    return scale;
}

void DockService::follow(QScreen *screen)
{
    if (dockDisplayScope() != 1 || !screen || !qGuiApp->screens().contains(screen))
        return;
    m_single = screen;
    refresh();
}

QRect DockService::geometry() const
{
    return m_proxy->windowGeometry();
}

void DockService::setPosition(int value)
{
    if (value >= Top && value <= Left)
        m_settings->setPosition(static_cast<Position>(value));
}

void DockService::notifyPolicy()
{
    QVariantMap changed;
    for (auto key : {"dockDisplayScope", "appDisplayScope", "showRightPluginsOnAll",
                     "dockDisplayScopeVisible", "dockDisplayScopeEnabled", "appDisplayScopeVisible",
                     "appDisplayScopeEnabled", "showRightPluginsOnAllVisible", "showRightPluginsOnAllEnabled",
                     "showInPrimary"}) {
        const auto value = property(key);
        if (m_policy.value(key) != value) {
            m_policy.insert(key, value);
            changed.insert(key, value);
        }
    }
    if (changed.isEmpty())
        return;
    auto signal = QDBusMessage::createSignal("/org/deepin/ds/Dock", "org.freedesktop.DBus.Properties", "PropertiesChanged");
    signal << QStringLiteral("org.deepin.dde.Dock1") << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

}
