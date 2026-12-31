// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dockpanel.h"
#include "dockmirror.h"
#include "constants.h"
#include "dockadaptor.h"
#include "docksettings.h"
#include "panel.h"
#include "pluginfactory.h"
#include "waylanddockhelper.h"
#include "x11dockhelper.h"

// for old api compatible
#include "dockdbusproxy.h"
#include "dockfrontadaptor.h"
#include "dockdaemonadaptor.h"

#include <DGuiApplicationHelper>
#include <DConfig>
#include <QEnterEvent>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

#include <wayland/xdgactivation.h>

#include <QtWaylandClient/private/qwaylandscreen_p.h>

#ifdef HAVE_DDE_API_EVENTLOGGER
#include <dde-api/eventlogger.hpp>
#endif

#define SETTINGS DockSettings::instance()

Q_LOGGING_CATEGORY(dockLog, "org.deepin.dde.shell.dock")

namespace dock {

static bool isValidWaylandScreen(QScreen *screen)
{
    if (!screen || !screen->handle())
        return false;
    auto *waylandScreen = dynamic_cast<QtWaylandClient::QWaylandScreen *>(screen->handle());
    return waylandScreen && waylandScreen->output();
}

static bool isUsableScreen(QScreen *screen)
{
    if (!screen || !qApp->screens().contains(screen))
        return false;
    if (QGuiApplication::platformName() == QStringLiteral("wayland"))
        return isValidWaylandScreen(screen);
    return true;
}

DockPanel::DockPanel(QObject *parent)
    : DPanel(parent)
    , m_theme(ColorTheme::Dark)
    , m_hideState(Show)
    , m_dockScreen(nullptr)
    , m_compositorReady(false)
    , m_launcherShown(false)
    , m_contextDragging(false)
    , m_isResizing(false)
{
    connect(this, &DockPanel::fashionModeChanged, this, &DockPanel::syncSpotlightTracking);
    connect(this, &DockPanel::hideStateChanged, this, &DockPanel::syncSpotlightTracking);
    connect(this, &DockPanel::rootObjectChanged, this, &DockPanel::syncSpotlightTracking);

    // The org.deepin.dde.Dock1 service name is used as the readiness flag of the
    // Type=dbus systemd unit (dde-shell@DDE.service). It must only be acquired
    // after the QML DockCompositor is created, so that tray plugin loader
    // services ordered After=dde-shell@DDE.service can rely on it being safe
    // to connect to the dockplugin Wayland socket.
    connect(this, &DockPanel::compositorReadyChanged, this, [this] {
        if (!m_compositorReady || mirroredInstance()) return;
        if (!QDBusConnection::sessionBus().registerService("org.deepin.dde.Dock1")) {
            qCWarning(dockLog) << "Failed to register org.deepin.dde.Dock1 after compositor ready";
        }
    });
}

bool DockPanel::load()
{
    DPanel::load();
    return true;
}

bool DockPanel::init()
{
    // Normalize legacy/hand-edited configurations before exporting the state
    // to D-Bus or creating the QML panel.
    if (!SETTINGS->fashionModeEnabled()
        && SETTINGS->itemAlignment() == ItemAlignment::FashionAlignment) {
        // 时尚模式没有放开时，已保存的时尚模式回退成居中模式
        SETTINGS->setItemAlignment(ItemAlignment::CenterAlignment);
    }

    if (SETTINGS->itemAlignment() == ItemAlignment::FashionAlignment
        && (SETTINGS->position() == Position::Left || SETTINGS->position() == Position::Right)) {
        SETTINGS->setPosition(Position::Bottom);
    }

    const auto suffix = dockPathSuffix(appletData());
    DockAdaptor* adaptor = new DockAdaptor(this);
    Q_UNUSED(adaptor)
    if (!mirroredInstance())
        QDBusConnection::sessionBus().registerService("org.deepin.ds.Dock");
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/deepin/ds/Dock") + suffix, "org.deepin.ds.Dock", this);

    // for old api compatible
    DockDBusProxy* proxy = new DockDBusProxy(this);
    DockFrontAdaptor* dockFrontAdaptor = new DockFrontAdaptor(proxy);
    Q_UNUSED(dockFrontAdaptor)
    // NOTE: the object is exported here, but the org.deepin.dde.Dock1 service
    // name is only acquired once the compositor is ready, see the constructor.
    // It is the BusName of the Type=dbus unit dde-shell@DDE.service and thus
    // defines when systemd considers the dock started.
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/deepin/dde/Dock1") + suffix, "org.deepin.dde.Dock1", proxy);

    DockDaemonAdaptor* dockDaemonAdaptor = new DockDaemonAdaptor(proxy);
    if (!mirroredInstance())
        QDBusConnection::sessionBus().registerService("org.deepin.dde.daemon.Dock1");
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/deepin/dde/daemon/Dock1") + suffix, "org.deepin.dde.daemon.Dock1", proxy);
    connect(this, &DockPanel::rootObjectChanged, this, [this]() {
        connect(window(), &QWindow::screenChanged, this, [=] {
            if (!window())
                return;
            // FIXME: find why window screen changed and fix it
            if (m_dockScreen) {
                if (m_dockScreen != window()->screen() && isUsableScreen(m_dockScreen)) {
                    qWarning() << "m_dockScreen" << m_dockScreen << m_dockScreen->name() << "window()->screen()" << window()->screen()
                               << (window()->screen() ? window()->screen()->name() : QString());
                    QTimer::singleShot(10, this, [this]() {
                        if (window() && isUsableScreen(m_dockScreen)) {
                            window()->setScreen(m_dockScreen);
                            onWindowGeometryChanged();
                        }
                    });
                } else {
                    onWindowGeometryChanged();
                }
            }else {
                setDockScreen(window()->screen());
            }
        });
    });
    connect(this, &DockPanel::hideModeChanged, this, [this](){
        if (hideMode() == KeepShowing)
            setHideState(Show);
    });
    connect(SETTINGS, &DockSettings::positionChanged, this, [this, dockDaemonAdaptor](){
        Q_EMIT positionChanged(position());
        Q_EMIT fashionModeChanged();
        Q_EMIT dockDaemonAdaptor->PositionChanged(position());
        Q_EMIT dockDaemonAdaptor->FrontendWindowRectChanged(frontendWindowRect());

        QMetaObject::invokeMethod(this,[this](){
            Q_EMIT onWindowGeometryChanged();
        });
    });
    connect(SETTINGS, &DockSettings::showOnAllScreensChanged, this, [this](bool enabled) {
        if (enabled)
            updateDockScreen();
        Q_EMIT showOnAllScreensChanged(enabled);
    });
    connect(SETTINGS, &DockSettings::showInPrimaryChanged, this, [this, dockDaemonAdaptor]() {
        if (showInPrimary())
            updateDockScreen();
        Q_EMIT dockDaemonAdaptor->FrontendWindowRectChanged(frontendWindowRect());
        Q_EMIT showInPrimaryChanged(showInPrimary());
    });

    connect(this, &DockPanel::frontendWindowRectChanged, dockDaemonAdaptor, &DockDaemonAdaptor::FrontendWindowRectChanged);
    connect(SETTINGS, &DockSettings::dockSizeChanged, this, &DockPanel::dockSizeChanged);
    connect(SETTINGS, &DockSettings::hideModeChanged, this, &DockPanel::hideModeChanged);
    connect(SETTINGS, &DockSettings::itemAlignmentChanged, this, &DockPanel::itemAlignmentChanged);
    connect(SETTINGS, &DockSettings::itemAlignmentChanged, this, [this](){
        // 时尚模式没有放开时不允许切过去，把对齐方式改回居中
        if (!fashionModeEnabled() && SETTINGS->itemAlignment() == ItemAlignment::FashionAlignment) {
            SETTINGS->setItemAlignment(ItemAlignment::CenterAlignment);
            return;
        }

        // Fashion mode only supports top/bottom positions. If the dock is
        // currently on the left/right edge when the user switches to fashion
        // mode, snap it to bottom so the layout stays valid and the value
        // persisted for the control center is consistent.
        if (SETTINGS->itemAlignment() == ItemAlignment::FashionAlignment
            && (position() == Position::Left || position() == Position::Right)) {
            setPosition(Position::Bottom);
        }
        Q_EMIT fashionModeChanged();
    });
    connect(SETTINGS, &DockSettings::indicatorStyleChanged, this, &DockPanel::indicatorStyleChanged);
    connect(SETTINGS, &DockSettings::lockedChanged, this, &DockPanel::lockedChanged);
    connect(SETTINGS, &DockSettings::contextMenuEnabledChanged, this, &DockPanel::contextMenuEnabledChanged);
    connect(SETTINGS, &DockSettings::fashionModeEnabledChanged, this, [this](bool enabled){
        // 开关被关掉时，正处于时尚模式的任务栏要回退成居中模式
        if (!enabled && SETTINGS->itemAlignment() == ItemAlignment::FashionAlignment) {
            SETTINGS->setItemAlignment(ItemAlignment::CenterAlignment);
        }
        Q_EMIT fashionModeEnabledChanged(enabled);
        if (!enabled)
            Q_EMIT requestClosePopup();
    });
    connect(SETTINGS, &DockSettings::cardCurrentChanged, this, &DockPanel::cardCurrentChanged);

    connect(SETTINGS, &DockSettings::dockSizeChanged, this, [this, dockDaemonAdaptor](){
        Q_EMIT dockDaemonAdaptor->WindowSizeEfficientChanged(dockSize());
        Q_EMIT dockDaemonAdaptor->WindowSizeFashionChanged(dockSize());
        Q_EMIT dockDaemonAdaptor->FrontendWindowRectChanged(frontendWindowRect());
    });
    connect(SETTINGS, &DockSettings::hideModeChanged, this, [this, dockDaemonAdaptor](){
        Q_EMIT dockDaemonAdaptor->HideModeChanged(hideMode());
    });
    connect(SETTINGS, &DockSettings::itemAlignmentChanged, this, [this, dockDaemonAdaptor](){
        Q_EMIT dockDaemonAdaptor->DisplayModeChanged(itemAlignment());
    });
    connect(SETTINGS, &DockSettings::lockedChanged, this, [this, dockDaemonAdaptor](){
        Q_EMIT dockDaemonAdaptor->LockedChanged(locked());
    });

    auto appearanceConfig = DConfig::create(QStringLiteral("org.deepin.dde.appearance"),
                                             QStringLiteral("org.deepin.dde.appearance"),
                                             QString(), this);
    if (appearanceConfig && appearanceConfig->isValid()) {
        auto dtkThemeConfig = DConfig::create(QStringLiteral("org.deepin.dtk.preference"),
                                              QStringLiteral("org.deepin.dtk.preference"),
                                              QString(), this);
        auto controlCenterThemeConfig = DConfig::create(QStringLiteral("org.deepin.dde.control-center"),
                                                        QStringLiteral("org.deepin.dtk.preference"),
                                                        QString(), this);
        auto fileManagerThemeConfig = DConfig::create(QStringLiteral("dde-file-manager"),
                                                      QStringLiteral("org.deepin.dtk.preference"),
                                                      QString(), this);
        auto shellThemeConfig = DConfig::create(QStringLiteral("org.deepin.dde.shell"),
                                                QStringLiteral("org.deepin.dtk.preference"),
                                                QString(), this);
        const auto applyGlobalTheme = [this, appearanceConfig, dtkThemeConfig,
                                       controlCenterThemeConfig, fileManagerThemeConfig,
                                       shellThemeConfig]() {
            const auto globalTheme = appearanceConfig->value(QStringLiteral("Global_Theme"), QString()).toString();
            const auto theme = globalTheme.contains(QStringLiteral("dark"), Qt::CaseInsensitive) ? Dark : Light;
            const auto themeType = theme == Dark ? 2 : 1;
            const auto applyThemeType = [themeType](DConfig *config) {
                if (config && config->isValid())
                    config->setValue(QStringLiteral("themeType"), themeType);
            };
            applyThemeType(dtkThemeConfig);
            applyThemeType(controlCenterThemeConfig);
            applyThemeType(fileManagerThemeConfig);
            applyThemeType(shellThemeConfig);
            Dtk::Gui::DGuiApplicationHelper::instance()->setPaletteType(static_cast<Dtk::Gui::DGuiApplicationHelper::ColorType>(theme));
            setColorTheme(theme);
        };
        applyGlobalTheme();
        connect(appearanceConfig, &DConfig::valueChanged, this,
                [applyGlobalTheme](const QString &key) {
            if (key == QStringLiteral("Global_Theme"))
                applyGlobalTheme();
        });
    }

    DPanel::init();

    QObject::connect(this, &DApplet::rootObjectChanged, this, [this]() {
        if (rootObject()) {
            // those connections need connect after DPanel::init() which create QQuickWindow
            // xChanged yChanged not worked on wayland, so use above positionChanged instead
            // connect(window(), &QQuickWindow::xChanged, this, &DockPanel::onWindowGeometryChanged);
            // connect(window(), &QQuickWindow::yChanged, this, &DockPanel::onWindowGeometryChanged);
            connect(window(), &QQuickWindow::widthChanged, this, &DockPanel::onWindowGeometryChanged);
            connect(window(), &QQuickWindow::heightChanged, this, &DockPanel::onWindowGeometryChanged);
            connect(rootObject(), SIGNAL(dockContentRectChanged()), this, SLOT(onWindowGeometryChanged()));
            if (mirroredInstance()) {
                const auto targetName = appletData().value(QStringLiteral("DockScreen")).toString();
                for (auto *screen : qApp->screens()) {
                    if (screen->name() == targetName) {
                        setDockScreen(screen);
                        break;
                    }
                }
            } else if (showOnAllScreens() || showInPrimary()) {
                updateDockScreen();
            } else {
                setDockScreen(window()->screen());
            }
            onWindowGeometryChanged();
            rootObject()->installEventFilter(this);
            Q_EMIT devicePixelRatioChanged(window()->devicePixelRatio());
        }
    });

    setColorTheme(static_cast<ColorTheme>(Dtk::Gui::DGuiApplicationHelper::instance()->themeType()));
    auto platformName = QGuiApplication::platformName();
    if (QStringLiteral("wayland") == platformName) {
        m_helper = new WaylandDockHelper(this);
        connect(static_cast<WaylandDockHelper *>(m_helper), &WaylandDockHelper::xembedWindowMoveResult,
                this, &DockPanel::xembedWindowMoveResult);
        // Fallback to DGuiApplicationHelper for theme color when wayland wallpaper color is not available.
        // TODO: remove this when initWallpaperColorManager is re-enabled
        QObject::connect(Dtk::Gui::DGuiApplicationHelper::instance(), &Dtk::Gui::DGuiApplicationHelper::themeTypeChanged,
                         this, [this]() {
            setColorTheme(static_cast<ColorTheme>(Dtk::Gui::DGuiApplicationHelper::instance()->themeType()));
        });
    } else if (QStringLiteral("xcb") == platformName) {
        QObject::connect(Dtk::Gui::DGuiApplicationHelper::instance(), &Dtk::Gui::DGuiApplicationHelper::themeTypeChanged,
                            this, [this](){
            setColorTheme(static_cast<ColorTheme>(Dtk::Gui::DGuiApplicationHelper::instance()->themeType()));
        });
        m_helper = new X11DockHelper(this);
    }

    QMetaObject::invokeMethod(this, [this, dockDaemonAdaptor]() {
        Q_EMIT dockDaemonAdaptor->FrontendWindowRectChanged(frontendWindowRect());
    });

    // TODO: get launchpad status from applet not dbus
    QDBusConnection::sessionBus().connect("org.deepin.dde.Launcher1", "/org/deepin/dde/Launcher1", "org.deepin.dde.Launcher1", "VisibleChanged", this, SLOT(launcherVisibleChanged(bool)));
    connect(qApp, &QGuiApplication::primaryScreenChanged, this, &DockPanel::onPrimaryScreenChanged, Qt::UniqueConnection);
    connect(qApp, &QGuiApplication::screenRemoved, this, &DockPanel::onScreenRemoved, Qt::UniqueConnection);

    return true;
}

QRect DockPanel::geometry()
{
    Q_ASSERT(window());
    return window()->geometry();
}

QRect DockPanel::contentRectInWindow()
{
    const auto dockContentRect = window()->property("dockContentRect").toRect();
    return dockContentRect.isEmpty() ? QRect(QPoint(), window()->size()) : dockContentRect;
}

QRect DockPanel::contentRectOnScreen()
{
    return contentRectInWindow().translated(window()->position());
}

QRect DockPanel::frontendWindowRect()
{
    return m_frontendWindowRect;
}

void DockPanel::setFrontendWindowRect(int transformOffsetX, int transformOffsetY)
{
    if (!window() || !window()->screen())
        return;

    auto ratio = window()->devicePixelRatio();
    auto screenGeometry = window()->screen()->geometry();
    auto geometry = window()->geometry();
    auto xOffset = 0, yOffset = 0;

    const auto dockContentRect = window()->property("dockContentRect").toRect();
    if (!dockContentRect.isEmpty()) {
        const auto translatedContentRect = contentRectOnScreen().translated(transformOffsetX, transformOffsetY);
        m_frontendWindowRect = QRect(screenGeometry.topLeft()
            + (translatedContentRect.topLeft() - screenGeometry.topLeft()) * ratio,
            translatedContentRect.size() * ratio);
        return;
    }

    switch (position()) {
        case Top:
            xOffset = (screenGeometry.width() - geometry.width()) / 2;
            yOffset = transformOffsetY;
            break;
        case Bottom:
            xOffset = (screenGeometry.width() - geometry.width()) / 2;
            yOffset = screenGeometry.height() - geometry.height() + transformOffsetY;
            break;
        case Right:
            xOffset = screenGeometry.width() - geometry.width() + transformOffsetX;
            yOffset = (screenGeometry.height() - geometry.height()) / 2;
            break;
        case Left:
            xOffset = transformOffsetX;
            yOffset = (screenGeometry.height() - geometry.height()) / 2;
            break;
    }

    m_frontendWindowRect = QRect(screenGeometry.x() + xOffset * ratio, screenGeometry.y() + yOffset * ratio, geometry.width() * ratio, geometry.height() * ratio);
}

ColorTheme DockPanel::colorTheme()
{
    return m_theme;
}

void DockPanel::setColorTheme(const ColorTheme& theme)
{
    if (theme == m_theme)
        return;
    m_theme = theme;
    Q_EMIT this->colorThemeChanged(theme);
}

uint DockPanel::dockSize()
{
    return SETTINGS->dockSize();
}

void DockPanel::setDockSize(const uint& size)
{
    if (size > MAX_DOCK_SIZE || size < MIN_DOCK_SIZE) {
        return;
    }

    SETTINGS->setDockSize(size);
}

HideMode DockPanel::hideMode()
{
    return SETTINGS->hideMode();
}

void DockPanel::setHideMode(const HideMode& mode)
{
    SETTINGS->setHideMode(mode);
    Q_EMIT hideStateChanged(hideState());
}

Position DockPanel::position()
{
    return SETTINGS->position();
}

void DockPanel::setPosition(const Position& position)
{
    if (position == SETTINGS->position()) return;

    // Emit signal with old position before updating
    Q_EMIT beforePositionChanged(SETTINGS->position());

    // Directly commit the position change
    SETTINGS->setPosition(position);
}

ItemAlignment DockPanel::itemAlignment()
{
    return SETTINGS->itemAlignment();
}

void DockPanel::setItemAlignment(const ItemAlignment& alignment)
{
    SETTINGS->setItemAlignment(alignment);
}

bool DockPanel::fashionMode()
{
    const auto dockPosition = position();
    return itemAlignment() == FashionAlignment
        && (dockPosition == Top || dockPosition == Bottom);
}

QString DockPanel::cardCurrent() const
{
    return SETTINGS->cardCurrent();
}

void DockPanel::setCardCurrent(const QString &cardCurrent)
{
    SETTINGS->setCardCurrent(cardCurrent);
}

IndicatorStyle DockPanel::indicatorStyle()
{
    return SETTINGS->indicatorStyle();
}

void DockPanel::setIndicatorStyle(const IndicatorStyle& style)
{
    SETTINGS->setIndicatorStyle(style);
}

void DockPanel::onWindowGeometryChanged()
{
    if (!window())
        return;
    if ((mirroredInstance() || showOnAllScreens()) && isUsableScreen(m_dockScreen)
        && QGuiApplication::platformName() == QStringLiteral("xcb")) {
        const auto rect = m_dockScreen->geometry();
        const auto size = window()->size();
        QPoint origin = rect.topLeft() + QPoint((rect.width() - size.width()) / 2, (rect.height() - size.height()) / 2);
        switch (position()) {
        case Top: origin.setY(rect.top()); break;
        case Right: origin.setX(rect.right() + 1 - size.width()); break;
        case Bottom: origin.setY(rect.bottom() + 1 - size.height()); break;
        case Left: origin.setX(rect.left()); break;
        }
        if (window()->position() != origin)
            window()->setPosition(origin);
    }
    setFrontendWindowRect(0, 0);
    Q_EMIT frontendWindowRectChanged(m_frontendWindowRect);
    Q_EMIT geometryChanged(geometry());
}

bool DockPanel::compositorReady()
{
    return m_compositorReady;
}

void DockPanel::setCompositorReady(bool ready)
{
    if (ready == m_compositorReady) {
        return;
    }

    m_compositorReady = ready;
    Q_EMIT compositorReadyChanged();
}

HideState DockPanel::hideState()
{
    if (m_launcherShown) {
        return Show;
    }

    return m_hideState;
}

void DockPanel::ReloadPlugins()
{
// TODO: implement this function
}

void DockPanel::callShow()
{
// TODO: implement this function
}

bool DockPanel::debugMode() const
{
#ifndef QT_DEBUG
    return false;
#else
    return true;
#endif
}

QObject *DockPanel::dockPreviewContext(QObject *anchor)
{
    return m_helper ? m_helper->dockPreviewContext(qobject_cast<QWindow *>(anchor)) : nullptr;
}

void DockPanel::openDockSettings()
{
    qCDebug(dockLog) << "openDockSettings";
    auto *activation = new ds::XdgActivation(this);
    connect(activation, &ds::XdgActivation::tokenReady, this, [activation](const QString &token) {
        QStringList args = {"--by-user", "org.deepin.dde.control-center"};
        if (!token.isEmpty()) {
            qCDebug(dockLog) << "Passing XDG_ACTIVATION_TOKEN to dde-am";
            args << "-e" << QStringLiteral("XDG_ACTIVATION_TOKEN=") + token;
        }
        args << "--"
             << "-p"
             << "personalization/dock";
        QProcess::startDetached("dde-am", args);
        activation->deleteLater();
    });
    activation->requestToken();
}

void DockPanel::notifyDockPositionChanged(int offsetX, int offsetY)
{
    setFrontendWindowRect(offsetX, offsetY);
    Q_EMIT frontendWindowRectChanged(m_frontendWindowRect);
}

void DockPanel::launcherVisibleChanged(bool visible)
{
    if (visible == m_launcherShown) return;

    const HideState oldHideState = hideState();
    m_launcherShown = visible;
    const HideState newHideState = hideState();

    if (newHideState != oldHideState) {
        Q_EMIT hideStateChanged(newHideState);
    }
}

void DockPanel::restoreWindowIfNeeded()
{
    auto *win = window();
    if (!win || win->isVisible() || hideState() != Show)
        return;

    const QVariant initialized = win->property("initialized");
    if (initialized.isValid() && !initialized.toBool())
        return;

    if (!m_dockScreen || win->screen() != m_dockScreen)
        return;

    if (!isValidWaylandScreen(m_dockScreen))
        return;

    win->show();
}

void DockPanel::updateDockScreen()
{
    auto *win = window();
    if (!win)
        return;
    if (mirroredInstance())
        return;

    setDockScreen(qApp->primaryScreen());
    restoreWindowIfNeeded();
}

void DockPanel::onPrimaryScreenChanged()
{
    if (!window() || mirroredInstance())
        return;

    if (showOnAllScreens() || showInPrimary() || !isUsableScreen(m_dockScreen)) {
        setDockScreen(qApp->primaryScreen());
        restoreWindowIfNeeded();
    }
}

void DockPanel::onScreenRemoved(QScreen *screen)
{
    if (!window() || mirroredInstance())
        return;

    if (m_dockScreen && m_dockScreen != screen && isUsableScreen(m_dockScreen))
        return;

    QScreen *fallback = qApp->primaryScreen();
    if (!fallback || fallback == screen) {
        fallback = nullptr;
        for (QScreen *candidate : qApp->screens()) {
            if (candidate && candidate != screen) {
                fallback = candidate;
                break;
            }
        }
    }

    setDockScreen(fallback);
    restoreWindowIfNeeded();
}

bool DockPanel::showInPrimary() const
{
    return SETTINGS->showInPrimary();
}

bool DockPanel::showOnAllScreens() const
{
    return SETTINGS->showOnAllScreens();
}

void DockPanel::setShowOnAllScreens(bool newShowOnAllScreens)
{
    SETTINGS->setShowOnAllScreens(newShowOnAllScreens);
}

bool DockPanel::mirroredInstance() const
{
    return appletData().value(QStringLiteral("DockMirror")).toBool();
}

void DockPanel::setShowInPrimary(bool newShowInPrimary)
{
    if (SETTINGS->showInPrimary() == newShowInPrimary)
        return;
    SETTINGS->setShowInPrimary(newShowInPrimary);
}

bool DockPanel::locked() const
{
    return SETTINGS->locked();
}

bool DockPanel::contextMenuEnabled() const
{
    return SETTINGS->contextMenuEnabled();
}

bool DockPanel::fashionModeEnabled() const
{
    return SETTINGS->fashionModeEnabled();
}

void DockPanel::setLocked(bool newLocked)
{
    SETTINGS->setLocked(newLocked);
}

D_APPLET_CLASS(DockPanel)

void DockPanel::setHideState(HideState newHideState)
{
    if (m_hideState == newHideState)
        return;
    m_hideState = newHideState;
    Q_EMIT hideStateChanged(m_hideState);
}

QScreen * DockPanel::dockScreen()
{
    return m_dockScreen;
}

void DockPanel::setDockScreen(QScreen *screen)
{
    if (m_dockScreen == screen)
        return;
    if (m_dockScreen)
        disconnect(m_dockScreen, &QScreen::geometryChanged, this, &DockPanel::onWindowGeometryChanged);
    m_dockScreen = screen;
    if (screen)
        connect(screen, &QScreen::geometryChanged, this, &DockPanel::onWindowGeometryChanged);
    if (auto *win = window(); win && m_dockScreen && win->screen() != m_dockScreen)
        win->setScreen(m_dockScreen);
    QMetaObject::invokeMethod(this, &DockPanel::onWindowGeometryChanged, Qt::QueuedConnection);
    Q_EMIT dockScreenChanged(m_dockScreen);
    Q_EMIT screenNameChanged();
}

QString DockPanel::screenName() const
{
    if (!m_dockScreen)
        return {};
    return m_dockScreen->name();
}

qreal DockPanel::devicePixelRatio() const
{
    if (!window())
        return 1.0;
    return window()->devicePixelRatio();
}

bool DockPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != window())
        return false;

    if (event->type() == QEvent::DevicePixelRatioChange) {
        Q_EMIT devicePixelRatioChanged(window()->devicePixelRatio());
    } else if (m_spotlightTracking) {
        // Observe the window before delivery to Qt Quick controls. No
        // per-item handlers, coordinate reports or periodic cursor queries.
        switch (event->type()) {
        case QEvent::Enter:
            setCursorPosition(static_cast<QEnterEvent *>(event)->position());
            setContainsMouse(true);
            break;
        case QEvent::MouseMove: {
            const auto position = static_cast<QMouseEvent *>(event)->position();
            setCursorPosition(position);
            // A pressed control may keep its grab after the pointer leaves.
            setContainsMouse(QRectF(QPointF(), window()->size()).contains(position));
            break;
        }
        case QEvent::Leave:
        case QEvent::Hide:
            setContainsMouse(false);
            break;
        default:
            break;
        }
    }

    return false;
}

void DockPanel::syncSpotlightTracking()
{
    // Cache the mode so the hot event path never needs to query settings.
    m_spotlightTracking = fashionMode() && hideState() == Show;
    if (!m_spotlightTracking)
        setContainsMouse(false);
}

void DockPanel::setContainsMouse(bool containsMouse)
{
    if (m_containsMouse == containsMouse)
        return;
    m_containsMouse = containsMouse;
    Q_EMIT containsMouseChanged(containsMouse);
}

void DockPanel::setCursorPosition(const QPointF &cursorPosition)
{
    if (m_cursorPosition == cursorPosition)
        return;
    m_cursorPosition = cursorPosition;
    Q_EMIT cursorPositionChanged(cursorPosition);
}

bool DockPanel::contextDragging() const
{
    return m_contextDragging;
}

void DockPanel::setContextDragging(bool newContextDragging)
{
    if (m_contextDragging == newContextDragging)
        return;
    m_contextDragging = newContextDragging;
    if (!m_contextDragging)
        m_helper->checkNeedHideOrNot();
    emit contextDraggingChanged();
}

bool DockPanel::isResizing() const
{
    return m_isResizing;
}

void DockPanel::setIsResizing(bool resizing)
{
    if (m_isResizing == resizing)
        return;
    m_isResizing = resizing;
    emit isResizingChanged(m_isResizing);
}

bool DockPanel::moveXEmbedWindow(uint32_t wid, double dx, double dy, QQuickWindow *anchorWindow)
{
    if (m_helper) {
        return m_helper->moveXEmbedWindow(wid, dx, dy, anchorWindow);
    }
    return false;
}
}

#include "dockpanel.moc"
