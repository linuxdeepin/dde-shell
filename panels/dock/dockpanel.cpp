// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dockpanel.h"
#include <QDBusConnection>
#include "constants.h"
#include "dockservice.h"
#include "docksettings.h"
#include "panel.h"
#include "pluginfactory.h"
#include "waylanddockhelper.h"
#include "x11dockhelper.h"

#include <DGuiApplicationHelper>
#include <QEnterEvent>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>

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

    connect(this, &DockPanel::compositorReadyChanged, this, [this] {
        if (m_compositorReady)
            static_cast<DockService *>(service())->compositorReady();
    });
}

bool DockPanel::load()
{
    if (!DPanel::load())
        return false;
    auto dock = qobject_cast<DockService *>(service());
    if (!dock)
        return false;
    connect(dock, &DockService::policyChanged, this, &DockPanel::policyChanged);
    connect(dock, &DockService::outputsChanged, this, &DockPanel::updateDockScreen);
    connect(this, &DApplet::appletDataChanged, this, &DockPanel::updateDockScreen);
    connect(this, &DApplet::aboutToRemove, this, [this] {
        m_retiring = true;
        Q_EMIT requestClosePopup();
        setDockScreen(nullptr);
        if (window())
            window()->hide();
    });
    updateDockScreen();
    return m_dockScreen;
}

int DockPanel::dockDisplayScope() const { return SETTINGS->dockDisplayScope(); }
int DockPanel::appDisplayScope() const { return multiple() ? SETTINGS->appDisplayScope() : 0; }
bool DockPanel::primary() const { return appletData().value("Primary").toBool(); }
bool DockPanel::multiple() const { return static_cast<DockService *>(service())->multiple(); }
bool DockPanel::compatibility() const { return !m_retiring && (id() == "single" || primary()); }
bool DockPanel::showTray() const { return !multiple() || primary() || SETTINGS->showRightPluginsOnAll(); }

void DockPanel::followScreen(QScreen *screen)
{
    if (!m_retiring && id() == "single")
        static_cast<DockService *>(service())->follow(screen);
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

    static_cast<DockService *>(service())->panelReady(this);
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
            }
        });
    });
    connect(this, &DockPanel::hideModeChanged, this, [this](){
        if (hideMode() == KeepShowing)
            setHideState(Show);
    });
    connect(SETTINGS, &DockSettings::positionChanged, this, [this](){
        Q_EMIT positionChanged(position());
        Q_EMIT fashionModeChanged();
        QMetaObject::invokeMethod(this,[this](){
            Q_EMIT onWindowGeometryChanged();
        });
    });
    connect(SETTINGS, &DockSettings::showInPrimaryChanged, this, &DockPanel::showInPrimaryChanged);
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
            QMetaObject::invokeMethod(this, &DockPanel::onWindowGeometryChanged);
            updateDockScreen();
            rootObject()->installEventFilter(this);
            Q_EMIT devicePixelRatioChanged(window()->devicePixelRatio());
        }
    });

    m_theme = static_cast<ColorTheme>(Dtk::Gui::DGuiApplicationHelper::instance()->themeType());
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

    // Only the panel hosting the active button should stay open.
    bool localLauncher = false;
    for (auto child : applets()) {
        if (child->pluginId() != "org.deepin.ds.dock.launcherapplet"
            || child->metaObject()->indexOfProperty("launcherActive") < 0)
            continue;
        localLauncher = true;
        connect(child, SIGNAL(launcherActiveChanged()), this, SLOT(refreshLauncherVisibility()));
        connect(child, &DApplet::aboutToRemove, this, [this] { launcherVisibleChanged(false); });
        break;
    }
    if (!localLauncher) {
        QDBusConnection::sessionBus().connect("org.deepin.dde.Launcher1", "/org/deepin/dde/Launcher1",
                                             "org.deepin.dde.Launcher1", "VisibleChanged",
                                             this, SLOT(launcherVisibleChanged(bool)));
    }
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

void DockPanel::commitResize(QScreen *source, int size)
{
    if (!locked() && isUsableScreen(source) && source == m_dockScreen && window() && window()->screen() == source)
        setDockSize(qBound(int(MIN_DOCK_SIZE), size, int(MAX_DOCK_SIZE)));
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
    if (!window() || !m_dockScreen || window()->screen() != m_dockScreen)
        return;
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

void DockPanel::refreshLauncherVisibility()
{
    launcherVisibleChanged(sender() && sender()->property("launcherActive").toBool());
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

    if (!isUsableScreen(m_dockScreen))
        return;

    win->show();
}

void DockPanel::updateDockScreen()
{
    if (m_retiring)
        return;
    auto dock = static_cast<DockService *>(service());
    auto *screen = dock->screenFor(appletData().value("OutputId").toString());
    setDockScreen(screen);
    if (screen && window() && window()->screen() != screen)
        window()->setScreen(screen);
    Q_EMIT policyChanged();
    restoreWindowIfNeeded();
}

void DockPanel::onScreenRemoved(QScreen *screen)
{
    if (m_dockScreen && m_dockScreen != screen)
        return;
    Q_EMIT requestClosePopup();
    setDockScreen(nullptr);
    if (window())
        window()->hide();
}

bool DockPanel::showInPrimary() const
{
    return SETTINGS->showInPrimary();
}

void DockPanel::setShowInPrimary(bool newShowInPrimary)
{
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

D_APPLET_SERVICE(DockService, DockPanel)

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
    disconnect(m_screenGeometry);
    m_dockScreen = screen;
    m_frontendWindowRect = {};
    if (screen)
        m_screenGeometry = connect(screen, &QScreen::geometryChanged, this, &DockPanel::onWindowGeometryChanged);
    if (auto *win = window(); win && m_dockScreen && win->screen() != m_dockScreen)
        win->setScreen(m_dockScreen);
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
