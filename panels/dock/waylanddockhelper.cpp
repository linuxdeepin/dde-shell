// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "waylanddockhelper.h"
#include "appletbridge.h"
#include "constants.h"
#include "dockhelper.h"
#include "dockpanel.h"
#include "layershell/dlayershellwindow.h"
#include "qwayland-treeland-xwindow-control-unstable-v1.h"
#include "wayland-treeland-xwindow-control-unstable-v1-client-protocol.h"
#include "qwayland-treeland-region-watch-unstable-v1.h"
#include "wayland-treeland-region-watch-unstable-v1-client-protocol.h"

#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

namespace dock {
namespace {
// Treeland assigns the role after the first buffer is committed. Creating an
// xdg or layer surface here would make show_tooltip_surface a protocol error.
class TooltipShellIntegration : public QtWaylandClient::QWaylandShellIntegration
{
public:
    bool initialize(QtWaylandClient::QWaylandDisplay *) override { return true; }
    QtWaylandClient::QWaylandShellSurface *createShellSurface(QtWaylandClient::QWaylandWindow *window) override
    {
        return new QtWaylandClient::QWaylandShellSurface(window);
    }
};
}

TreeLandDockPreviewManager::TreeLandDockPreviewManager()
    : QWaylandClientExtensionTemplate<TreeLandDockPreviewManager, &QtWayland::treeland_foreign_toplevel_manager_v3::destroy>(1)
{
}

void TreeLandDockPreviewManager::treeland_foreign_toplevel_manager_v3_toplevel(struct ::treeland_foreign_toplevel_handle_v3 *toplevel)
{
    // This binding only creates preview contexts. TaskManager tracks the windows.
    treeland_foreign_toplevel_handle_v3_destroy(toplevel);
}

TreeLandDockPreviewContext::TreeLandDockPreviewContext(struct ::treeland_dock_preview_context_v3 *context)
    : QWaylandClientExtensionTemplate<TreeLandDockPreviewContext>(1)
{
    init(context);
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(350);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]() {
        if (!m_isDockMouseAreaEnter && !m_isPreviewEntered) {
            m_tooltipActive = false;
            close();
            Q_EMIT closed();
        }
    });
}

TreeLandDockPreviewContext::~TreeLandDockPreviewContext()
{
    if (isInitialized())
        destroy();
}

void TreeLandDockPreviewContext::showWindowsPreview(const QByteArray &windows, int x, int y, uint direction)
{
    m_tooltipActive = false;
    keepWindowsPreview();
    Q_EMIT windowPreviewShown();
    show(windows, x, y, direction);
}

bool TreeLandDockPreviewContext::keepWindowsPreview()
{
    if (m_tooltipActive)
        return false;

    // The compositor's preview leave event may arrive after the icon enter.
    m_isDockMouseAreaEnter = true;
    m_hideTimer.stop();
    return true;
}

void TreeLandDockPreviewContext::showTooltip(struct ::wl_surface *surface, int x, int y, uint direction)
{
    m_tooltipActive = true;
    m_isDockMouseAreaEnter = true;
    m_isPreviewEntered = false;
    m_hideTimer.stop();
    show_tooltip_surface(surface, x, y, direction);
}

void TreeLandDockPreviewContext::hideWindowsPreview()
{
    if (m_tooltipActive)
        return;
    m_isDockMouseAreaEnter = false;
    m_hideTimer.start(350);
}

void TreeLandDockPreviewContext::hideWindowsPreviewImmediately()
{
    if (m_tooltipActive)
        return;
    m_isDockMouseAreaEnter = false;
    m_hideTimer.stop();
    m_isPreviewEntered = false;
    close();
    Q_EMIT closed();
}

void TreeLandDockPreviewContext::hideTooltip()
{
    if (!m_tooltipActive)
        return;
    m_isDockMouseAreaEnter = false;
    // The tooltip window now keeps its wl_surface while hidden; the
    // compositor keeps the last tooltip frame until the next surface replaces
    // it, so Treeland can animate the switch instead of closing and reopening.
    m_hideTimer.start(350);
}

void TreeLandDockPreviewContext::treeland_dock_preview_context_v3_enter()
{
    m_isPreviewEntered = true;
}

void TreeLandDockPreviewContext::treeland_dock_preview_context_v3_leave()
{
    m_isPreviewEntered = false;
    m_hideTimer.start(350);
}

WaylandDockHelper::WaylandDockHelper(DockPanel *panel)
    : DockHelper(panel)
    , m_isWindowOverlap(false)
    , m_isCurrentActiveWindowFullscreened(false)
    , m_panel(panel)
{
    m_previewManager.reset(new TreeLandDockPreviewManager());
    connect(m_previewManager.get(), &TreeLandDockPreviewManager::activeChanged, this, [this]() {
        if (!m_previewManager->isActive())
            resetDockPreview();
        applyTooltipMode();
    });
    connect(m_panel, &DockPanel::rootObjectChanged, this, &WaylandDockHelper::resetDockPreview);
    connect(m_panel, &DockPanel::toolTipWindowChanged, this, &WaylandDockHelper::setupTooltipWindow);
    setupTooltipWindow();
    m_xwindowControl.reset(new TreeLandXWindowControl());
    m_regionWatchManager.reset(new TreeLandRegionWatchManager());
    DS_NAMESPACE::DAppletBridge bridge("org.deepin.ds.dock.taskmanager");
    if (auto applet = bridge.applet()) {
        connect(applet, SIGNAL(windowFullscreenChanged(bool)), this, SLOT(setCurrentActiveWindowFullscreened(bool)));
    }
    
    connect(m_panel, &DockPanel::positionChanged, this, &WaylandDockHelper::updateRegionWatchPos);
    connect(m_panel, &DockPanel::dockSizeChanged, this, &WaylandDockHelper::updateRegionWatchPos);
    connect(m_panel, &DockPanel::dockScreenChanged, this, &WaylandDockHelper::updateRegionWatchPos);
    connect(m_panel, &DockPanel::rootObjectChanged, this, &WaylandDockHelper::updateRegionWatchPos);

    auto ensureRegionWatch = [this]() {
        if (m_panel->hideMode() == HideMode::SmartHide && m_regionWatchManager->isActive()) {
            m_regionWatch.reset(new TreeLandRegionWatch(this, m_regionWatchManager->get_region_watch()));
            updateRegionWatchPos();
        } else {
            m_regionWatch.reset(nullptr);
        }
    };
    connect(m_regionWatchManager.get(), &TreeLandRegionWatchManager::activeChanged, this, ensureRegionWatch);
    connect(m_panel, &DockPanel::hideModeChanged, this, ensureRegionWatch);

}

WaylandDockHelper::~WaylandDockHelper()
{
    resetDockPreview();
}

void WaylandDockHelper::setupTooltipWindow()
{
    closeTooltip();
    if (m_tooltipWindow)
        disconnect(m_tooltipWindow, nullptr, this, nullptr);
    m_tooltipWindow = m_panel->toolTipWindow();
    m_tooltipMode = TooltipMode::None;
    if (!m_tooltipWindow)
        return;

    connect(m_tooltipWindow, SIGNAL(updateGeometryFinished()), m_tooltipWindow, SLOT(update()), Qt::UniqueConnection);
    connect(m_tooltipWindow, &QObject::destroyed, this, [this]() {
        m_tooltipWindow.clear();
        m_dockPreview.reset();
    });
    connect(m_tooltipWindow, &QQuickWindow::frameSwapped,
            this, &WaylandDockHelper::showTooltip, Qt::QueuedConnection);

    applyTooltipMode();
}

void WaylandDockHelper::applyTooltipMode()
{
    if (!m_tooltipWindow)
        return;

    const TooltipMode desired = (m_previewManager && m_previewManager->isActive())
        ? TooltipMode::TreelandTooltip
        : TooltipMode::XdgPopup;
    if (m_tooltipMode == desired)
        return;

    if (m_tooltipWindow->isVisible())
        m_tooltipWindow->hide();

    // Treeland keeps the tooltip wl_surface role permanently, so a surface
    // that used the tooltip role can never be reused as an xdg popup (and
    // vice versa).  A mode switch therefore always gets a fresh platform
    // window and wl_surface.
    if (m_tooltipWindow->handle())
        m_tooltipWindow->destroy();

    m_tooltipMode = desired;
    if (m_panel->window())
        m_tooltipWindow->setProperty("anchorWindow", QVariant::fromValue(m_panel->window()));
    if (!m_tooltipWindow->transientParent() && m_panel->window()
        && desired == TooltipMode::XdgPopup) {
        m_tooltipWindow->setTransientParent(m_panel->window());
    }

    if (desired == TooltipMode::TreelandTooltip) {
        // QtWayland falls back to the last input window as transient parent
        // for Qt::ToolTip/Qt::Popup windows.  A tooltip showing the Treeland
        // role has no xdg parent, so use Qt::Tool (which has no fallback) and
        // no transient parent to keep it out of the dock layer surface's
        // Qt child-popup list.
        m_tooltipWindow->setFlags(Qt::Tool | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
        m_tooltipWindow->setTransientParent(nullptr);
    } else {
        m_tooltipWindow->setFlags(Qt::ToolTip | Qt::WindowStaysOnTopHint);
        if (m_panel->window())
            m_tooltipWindow->setTransientParent(m_panel->window());
    }
}

bool WaylandDockHelper::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_tooltipWindow)
        return DockHelper::eventFilter(watched, event);

    switch (event->type()) {
    case QEvent::Show: {
        if (m_tooltipMode != TooltipMode::TreelandTooltip)
            break;
        if (!dockPreviewContext(m_panel->window())) {
            QMetaObject::invokeMethod(m_tooltipWindow, &QWindow::hide, Qt::QueuedConnection);
            break;
        }

        // QShowEvent precedes QWaylandWindow::setVisible(), where Qt creates
        // the shell surface.  Install the custom role-less integration before
        // that happens.  Because the tooltip window has no transient parent
        // and is a Qt::Tool (not Qt::ToolTip), Qt will not register it as a
        // child popup of the dock layer surface or call attachPopup().
        auto *native = dynamic_cast<QtWaylandClient::QWaylandWindow *>(m_tooltipWindow->handle());
        if (!native || native->shellSurface() || native->QPlatformWindow::parent())
            break;

        static TooltipShellIntegration integration;
        native->setShellIntegration(&integration);
        break;
    }
    case QEvent::Hide:
    case QEvent::Close:
        if (m_dockPreview)
            m_dockPreview->hideTooltip();
        break;
    default:
        break;
    }
    return false;
}

void WaylandDockHelper::closeTooltip()
{
    if (m_dockPreview)
        m_dockPreview->hideTooltip();
    if (!m_tooltipWindow)
        return;

    // The tooltip platform window is reused across hide/show.  Do not switch
    // its shell integration back to xdg-shell while the same wl_surface is
    // alive; applyTooltipMode() recreates the platform window if the mode
    // ever has to change.
    if (m_tooltipWindow->isVisible())
        m_tooltipWindow->hide();
}

QObject *WaylandDockHelper::dockPreviewContext(QWindow *anchor)
{
    if (!anchor || !m_previewManager->isActive())
        return nullptr;
    if (m_dockPreview && m_previewAnchor == anchor)
        return m_dockPreview.get();

    auto *native = dynamic_cast<QtWaylandClient::QWaylandWindow *>(anchor->handle());
    if (!native || !native->wlSurface())
        return nullptr;

    resetDockPreview();
    m_previewAnchor = anchor;
    auto *context = m_previewManager->get_dock_preview_context(native->wlSurface());
    m_dockPreview.reset(new TreeLandDockPreviewContext(context));
    m_previewConnections = {
        connect(anchor, &QWindow::visibleChanged, this, [this](bool visible) {
            if (!visible)
                resetDockPreview();
        }),
        connect(anchor, &QObject::destroyed, this, [this]() { resetDockPreview(); }),
        connect(native, &QtWaylandClient::QWaylandWindow::wlSurfaceDestroyed,
                this, [this]() { resetDockPreview(); }),
    };
    // Late tooltip closes and frames must not replace a new preview.
    connect(m_dockPreview.get(), &TreeLandDockPreviewContext::windowPreviewShown, this, &WaylandDockHelper::closeTooltip);
    connect(m_dockPreview.get(), &TreeLandDockPreviewContext::windowPreviewShown, this, [this]() { setPreviewShown(true); });
    connect(m_dockPreview.get(), &TreeLandDockPreviewContext::closed, this, [this]() { setPreviewShown(false); });
    return m_dockPreview.get();
}

void WaylandDockHelper::resetDockPreview()
{
    closeTooltip();
    setPreviewShown(false);
    for (const auto &connection : std::as_const(m_previewConnections))
        disconnect(connection);
    m_previewConnections.clear();
    m_dockPreview.reset();
    m_previewAnchor.clear();
}

void WaylandDockHelper::showTooltip()
{
    if (!m_tooltipWindow || !m_dockPreview || !m_tooltipWindow->isVisible())
        return;

    auto *native = dynamic_cast<QtWaylandClient::QWaylandWindow *>(m_tooltipWindow->handle());
    if (!native || !dynamic_cast<TooltipShellIntegration *>(native->shellIntegration()) || !native->wlSurface())
        return;

    const QRectF geometry(QPointF(m_tooltipWindow->property("xOffset").toReal(),
                                 m_tooltipWindow->property("yOffset").toReal()),
                          m_tooltipWindow->size());
    const auto direction = m_panel->position();
    QPointF anchor = geometry.center();
    switch (direction) {
    case Top: anchor.setY(geometry.top()); break;
    case Right: anchor.setX(geometry.right()); break;
    case Bottom: anchor.setY(geometry.bottom()); break;
    case Left: anchor.setX(geometry.left()); break;
    default: return;
    }
    m_dockPreview->showTooltip(native->wlSurface(), qRound(anchor.x()), qRound(anchor.y()), direction);
    setPreviewShown(false);
    wl_display_flush(native->display()->wl_display());
}

void WaylandDockHelper::updateRegionWatchPos()
{
    if (!m_regionWatch)
        return;

    if (!m_panel->rootObject())
        return;

    if (!m_panel->window() || !m_panel->window()->screen() || !m_panel->window()->screen()->handle())
        return;

    auto waylandScreen = dynamic_cast<QtWaylandClient::QWaylandScreen *>(m_panel->window()->screen()->handle());
    if (!waylandScreen || !waylandScreen->output())
        return;

    uint32_t anchor = 0;
    switch (m_panel->position()) {
    case Top:
        anchor = QtWayland::treeland_region_watch_v1::anchor_top;
        break;
    case Bottom:
        anchor = QtWayland::treeland_region_watch_v1::anchor_bottom;
        break;
    case Left:
        anchor = QtWayland::treeland_region_watch_v1::anchor_left;
        break;
    case Right:
        anchor = QtWayland::treeland_region_watch_v1::anchor_right;
        break;
    }

    m_regionWatch->set_region(m_panel->dockSize(), m_panel->dockSize(), anchor, waylandScreen->output());
}

DockWakeUpArea *WaylandDockHelper::createArea(QScreen *screen)
{
    return new TreeLandDockWakeUpArea(screen, this);
}

void WaylandDockHelper::destroyArea(DockWakeUpArea *area)
{
    auto waylandArea = static_cast<TreeLandDockWakeUpArea *>(area);
    if (waylandArea) {
        waylandArea->close();
        waylandArea->deleteLater();
    }
}

QString WaylandDockHelper::dockScreenName()
{
    if (m_panel->dockScreen() && m_panel->dockScreen()->handle())
        return m_panel->dockScreen()->name();

    return {};
}

bool WaylandDockHelper::currentActiveWindowFullscreened()
{
    return m_isCurrentActiveWindowFullscreened;
}

void WaylandDockHelper::setCurrentActiveWindowFullscreened(bool isFullscreen)
{
    m_isCurrentActiveWindowFullscreened = isFullscreen;
    emit currentActiveWindowFullscreenChanged(isFullscreen);
}

bool WaylandDockHelper::isWindowOverlap()
{
    return m_isWindowOverlap;
}

void WaylandDockHelper::initWallpaperColorManager()
{
    m_wallpaperColorManager.reset(new WallpaperColorManager(this));

    connect(m_panel, &DockPanel::rootObjectChanged, this, [this]() {
        m_wallpaperColorManager->watchScreen(dockScreenName());
    });

    connect(m_wallpaperColorManager.get(), &WallpaperColorManager::activeChanged, this, [this]() {
        if (m_panel->rootObject() != nullptr) {
            m_wallpaperColorManager->watchScreen(dockScreenName());
        }
    });

    connect(m_panel, &DockPanel::dockScreenChanged, this, [this]() {
        m_wallpaperColorManager->watchScreen(dockScreenName());
    });

    if (m_panel->rootObject() != nullptr) {
        m_wallpaperColorManager->watchScreen(dockScreenName());
    }
}

void WaylandDockHelper::setDockColorTheme(const ColorTheme &theme)
{
    m_panel->setColorTheme(theme);
}

bool WaylandDockHelper::moveXEmbedWindow(uint32_t wid, double dx, double dy, QQuickWindow *anchorWindow)
{
    // Resolve the wl_surface on every request: caching it across window
    // recreation (or after the dock window is destroyed) leaves a dangling
    // wl_proxy pointer that is later sent to the compositor.
    auto surfaceForWindow = [](QWindow *window) -> struct ::wl_surface * {
        if (!window)
            return nullptr;
        auto waylandWindow = dynamic_cast<QtWaylandClient::QWaylandWindow *>(window->handle());
        if (!waylandWindow || !waylandWindow->waylandSurface())
            return nullptr;
        return waylandWindow->waylandSurface()->object();
    };

    struct ::wl_surface *anchorSurface = surfaceForWindow(anchorWindow);
    if (!anchorSurface)
        anchorSurface = surfaceForWindow(m_panel->window());

    if (!m_xwindowControl || !m_xwindowControl->isActive() || !anchorSurface) {
        qWarning() << "WaylandDockHelper::moveXEmbedWindow: not ready, xwindow control active:" 
                   << (m_xwindowControl && m_xwindowControl->isActive())
                   << "surface:" << (anchorSurface != nullptr);
        return false;
    }
    
    struct wl_callback *cb = m_xwindowControl->setXWindowPositionRelative(wid, anchorSurface, dx, dy);

    // Register wl_callback listener — result arrives asynchronously
    if (!cb) {
        qWarning() << "WaylandDockHelper::moveXEmbedWindow: setXWindowPositionRelative returned null callback";
        Q_EMIT xembedWindowMoveResult(wid, false);
        return true;
    }

    struct CallbackData { uint32_t wid; QPointer<WaylandDockHelper> helper; };
    static struct wl_callback_listener s_callbackListener = {
        .done = [](void *data, wl_callback *callback, uint32_t callback_data) {
            auto *d = static_cast<CallbackData *>(data);
            bool success = (callback_data == 0);
            if (d->helper)
                Q_EMIT d->helper->xembedWindowMoveResult(d->wid, success);
            wl_callback_destroy(callback);
            delete d;
        }
    };
    wl_callback_add_listener(cb, &s_callbackListener, new CallbackData{wid, this});

    return true;
}

WallpaperColorManager::WallpaperColorManager(WaylandDockHelper *helper)
    : QWaylandClientExtensionTemplate<WallpaperColorManager>(treeland_wallpaper_color_manager_v1_interface.version)
    , m_helper(helper)
{
}

WallpaperColorManager::~WallpaperColorManager()
{
    if (isInitialized())
        destroy();
}

void WallpaperColorManager::treeland_wallpaper_color_manager_v1_output_color(const QString &output, uint32_t isDark)
{
    if (output == m_helper->dockScreenName()) {
        m_helper->setDockColorTheme(isDark ? Dark : Light);
    }
}

void WallpaperColorManager::watchScreen(const QString &screeName)
{
    if (isActive() && !screeName.isEmpty()) {
        watch(screeName);
    }
}

TreeLandXWindowControl::TreeLandXWindowControl()
    : QWaylandClientExtensionTemplate<TreeLandXWindowControl>(treeland_xwindow_control_v1_interface.version)
{
}

TreeLandXWindowControl::~TreeLandXWindowControl()
{
    if (isInitialized()) {
        destroy();
    }
}

struct ::wl_callback *TreeLandXWindowControl::setXWindowPositionRelative(uint32_t wid, struct ::wl_surface *anchor, double dx, double dy)
{
    if (!isActive()) {
        return nullptr;
    }
    return QtWayland::treeland_xwindow_control_v1::set_xwindow_position_relative(wid, anchor, wl_fixed_from_double(dx), wl_fixed_from_double(dy));
}

TreeLandRegionWatchManager::TreeLandRegionWatchManager()
    : QWaylandClientExtensionTemplate<TreeLandRegionWatchManager>(treeland_region_watch_manager_v1_interface.version)
{
}

TreeLandRegionWatchManager::~TreeLandRegionWatchManager()
{
    if (isInitialized())
        destroy();
}

TreeLandRegionWatch::TreeLandRegionWatch(WaylandDockHelper *helper, struct ::treeland_region_watch_v1 *watcher)
    : QWaylandClientExtensionTemplate<TreeLandRegionWatch>(treeland_region_watch_v1_interface.version)
    , m_helper(helper)
{
    setParent(helper);
    init(watcher);
}

TreeLandRegionWatch::~TreeLandRegionWatch()
{
    if (isInitialized())
        destroy();
}

void TreeLandRegionWatch::treeland_region_watch_v1_enter()
{
    m_helper->m_isWindowOverlap = true;
    Q_EMIT m_helper->isWindowOverlapChanged(m_helper->m_isWindowOverlap);
}

void TreeLandRegionWatch::treeland_region_watch_v1_leave()
{
    m_helper->m_isWindowOverlap = false;
    Q_EMIT m_helper->isWindowOverlapChanged(m_helper->m_isWindowOverlap);
}

void TreeLandRegionWatch::treeland_region_watch_v1_output_removed()
{
    m_helper->m_isWindowOverlap = false;
    Q_EMIT m_helper->isWindowOverlapChanged(m_helper->m_isWindowOverlap);
}

TreeLandDockWakeUpArea::TreeLandDockWakeUpArea(QScreen *screen, WaylandDockHelper *helper)
    : QWidget()
    , DockWakeUpArea(screen, helper)
{
    setAttribute(Qt::WA_TranslucentBackground, true);

    // force create windowHandle for layershell.
    winId();
    window()->setScreen(screen);
    window()->resize(QSize(15, 15));

    auto window = ds::DLayerShellWindow::get(windowHandle());
    window->setLayer(ds::DLayerShellWindow::LayerOverlay);
    window->setAnchors({ds::DLayerShellWindow::AnchorBottom | ds::DLayerShellWindow::AnchorLeft | ds::DLayerShellWindow::AnchorRight});
    window->setExclusiveZone(-1);
}

void TreeLandDockWakeUpArea::open()
{
    show();
}

void TreeLandDockWakeUpArea::close()
{
    hide();
}

void TreeLandDockWakeUpArea::updateDockWakeArea(Position pos)
{
    m_pos = pos;
    ds::DLayerShellWindow::Anchors anchors = {0 | ds::DLayerShellWindow::AnchorNone};
    switch (pos) {
    case Top: {
        anchors = {ds::DLayerShellWindow::AnchorLeft | ds::DLayerShellWindow::AnchorRight | ds::DLayerShellWindow::AnchorTop};
        break;
    }
    case Right: {
        anchors = {ds::DLayerShellWindow::AnchorRight | ds::DLayerShellWindow::AnchorTop | ds::DLayerShellWindow::AnchorBottom};
        break;
    }
    case Bottom: {
        anchors = {ds::DLayerShellWindow::AnchorLeft | ds::DLayerShellWindow::AnchorRight | ds::DLayerShellWindow::AnchorBottom};
        break;
    }
    case Left: {
        anchors = {ds::DLayerShellWindow::AnchorLeft | ds::DLayerShellWindow::AnchorTop | ds::DLayerShellWindow::AnchorBottom};
        break;
    }
    }

    window()->resize(QSize(15, 15));
    auto window = ds::DLayerShellWindow::get(windowHandle());
    window->setAnchors(anchors);
}

void TreeLandDockWakeUpArea::enterEvent(QEnterEvent *event)
{
    Q_UNUSED(event)
    m_helper->enterScreen(QWidget::screen());
}

void TreeLandDockWakeUpArea::leaveEvent(QEvent *event)
{
    Q_UNUSED(event)
    m_helper->leaveScreen();
}

void TreeLandDockWakeUpArea::resizeEvent(QResizeEvent *event)
{
    auto size = event->size();
    if (m_pos == Left || m_pos == Right) {
        size.setHeight(m_screen->size().height());
        size.setWidth(15);
    } else {
        size.setHeight(15);
        size.setWidth(m_screen->size().width());
    }

    window()->resize(size);
}
}
