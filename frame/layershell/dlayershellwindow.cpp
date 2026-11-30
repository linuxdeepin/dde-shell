// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsglobal.h"
#include "dlayershellwindow.h"
#include "qwaylandlayershellintegration_p.h"

#include <QMargins>
#include <QPlatformSurfaceEvent>
#include <QScreen>
#include <QWindow>
#include <QLoggingCategory>

#include <QtWaylandClient/private/qwaylandwindow_p.h>

#ifdef BUILD_WITH_X11
#include "x11dlayershellemulation.h"
#endif

Q_LOGGING_CATEGORY(layershellwindow, "org.deepin.dde.shell.layershell.window")

DS_BEGIN_NAMESPACE

class DLayerShellWindowPrivate
{
public:
    explicit DLayerShellWindowPrivate(QWindow* window)
        : parentWindow(window)
    {

    }

    QWindow* parentWindow;
    // 绑定（锁存）的 output。为空表示尚未显式绑定，此时沿用 QWindow::screen()。
    QPointer<QScreen> screen;
    QString scope;
    DLayerShellWindow::Anchors anchors = {DLayerShellWindow::AnchorNone};
    int32_t exclusionZone = 0;
    DLayerShellWindow::KeyboardInteractivity keyboardInteractivity = DLayerShellWindow::KeyboardInteractivityNone;
    DLayerShellWindow::Layer layer = DLayerShellWindow::LayerTop;
    int leftMargin = 0;
    int rightMargin = 0;
    int topMargin = 0;
    int bottomMargin = 0;
    DLayerShellWindow::ScreenConfiguration screenConfiguration = DLayerShellWindow::ScreenFromQWindow;
    int preferredWidth = -1;
    int preferredHeight = -1;
    bool closeOnDismissed = true;
    bool resizing = false;
    QRegion inputRegion;
};

void DLayerShellWindow::setAnchors(DLayerShellWindow::Anchors anchors)
{
    if (anchors != d->anchors) {
        d->anchors = anchors;
        Q_EMIT anchorsChanged();
    }
}

DLayerShellWindow::Anchors DLayerShellWindow::anchors() const
{
    return d->anchors;
}

void DLayerShellWindow::setExclusiveZone(int32_t zone)
{
    if (zone != d->exclusionZone) {
        d->exclusionZone = zone;
        Q_EMIT exclusionZoneChanged();
    }
}

int32_t DLayerShellWindow::exclusionZone() const
{
    return d->exclusionZone;
}

void DLayerShellWindow::setLeftMargin(const int &marginLeft)
{
    if (marginLeft != d->leftMargin) {
        d->leftMargin = marginLeft;
        Q_EMIT marginsChanged();
    }
}

int DLayerShellWindow::leftMargin() const
{
    return d->leftMargin;
}

void DLayerShellWindow::setRightMargin(const int &marginRight)
{
    if (marginRight != d->rightMargin) {
        d->rightMargin = marginRight;
        Q_EMIT marginsChanged();
    }
}

int DLayerShellWindow::rightMargin() const
{
    return d->rightMargin;
}

void DLayerShellWindow::setTopMargin(const int &marginTop)
{
    if (marginTop != d->topMargin) {
        d->topMargin = marginTop;
        Q_EMIT marginsChanged();
    }
}

int DLayerShellWindow::topMargin() const
{
    return d->topMargin;
}

void DLayerShellWindow::setBottomMargin(const int &marginBottom)
{
    if (marginBottom != d->bottomMargin) {
        d->bottomMargin = marginBottom;
        Q_EMIT marginsChanged();
    }
}

int DLayerShellWindow::bottomMargin() const
{
    return d->bottomMargin;
}

void DLayerShellWindow::setKeyboardInteractivity(DLayerShellWindow::KeyboardInteractivity interactivity)
{
    if (interactivity != d->keyboardInteractivity) {
        d->keyboardInteractivity = interactivity;
        Q_EMIT keyboardInteractivityChanged();
    }
}

DLayerShellWindow::KeyboardInteractivity DLayerShellWindow::keyboardInteractivity() const
{
    return d->keyboardInteractivity;
}

void DLayerShellWindow::setLayer(DLayerShellWindow::Layer layer)
{
    if (layer != d->layer) {
        d->layer = layer;
        Q_EMIT layerChanged();
    }
}

DLayerShellWindow::ScreenConfiguration DLayerShellWindow::screenConfiguration() const
{
    return d->screenConfiguration;
}

void DLayerShellWindow::setScreenConfiguration(DLayerShellWindow::ScreenConfiguration screenConfiguration)
{
    if (screenConfiguration != d->screenConfiguration) {
        d->screenConfiguration = screenConfiguration;
    }
}

void DLayerShellWindow::setScreen(QScreen *screen)
{
    if (d->screen == screen && (!d->parentWindow || d->parentWindow->screen() == screen)) {
        return;
    }

    d->screen = screen;

    // 先同步背景层的锁存屏幕，避免切屏时的几何回调仍按旧屏定位。
    Q_EMIT screenChanged(screen);

    // Wayland 下由 QWindow::screen() 决定 zwlr_layer_surface 绑定的 output，
    // X11 背景层读取锁存输出，其他层继续跟随 QWindow::screen()。
    if (d->parentWindow && screen && d->parentWindow->screen() != screen) {
        d->parentWindow->setScreen(screen);
    }
}

QScreen *DLayerShellWindow::screen() const
{
    if (d->screen) {
        return d->screen.data();
    }
    return d->parentWindow ? d->parentWindow->screen() : nullptr;
}

void DLayerShellWindow::setPreferredWidth(int width)
{
    if (width != d->preferredWidth) {
        d->preferredWidth = width;
        Q_EMIT geometryHintsChanged();
    }
}

void DLayerShellWindow::resetPreferredWidth()
{
    setPreferredWidth(-1);
}

int DLayerShellWindow::preferredWidth() const
{
    return d->preferredWidth;
}

void DLayerShellWindow::setPreferredHeight(int height)
{
    if (height != d->preferredHeight) {
        d->preferredHeight = height;
        Q_EMIT geometryHintsChanged();
    }
}

void DLayerShellWindow::resetPreferredHeight()
{
    setPreferredHeight(-1);
}

int DLayerShellWindow::preferredHeight() const
{
    return d->preferredHeight; 
}

void DLayerShellWindow::setInputRegion(const QRegion &region)
{
    if (d->inputRegion != region) {
        d->inputRegion = region;
        Q_EMIT inputRegionChanged();
    }
}

void DLayerShellWindow::resetInputRegion()
{
    setInputRegion(QRegion());
}

QRegion DLayerShellWindow::inputRegion() const
{
    return d->inputRegion;
}

void DLayerShellWindow::setInputRegionRect(int x, int y, int width, int height)
{
    setInputRegion(QRegion(x, y, width, height));
}

bool DLayerShellWindow::closeOnDismissed() const
{
    return d->closeOnDismissed;
}

void DLayerShellWindow::setCloseOnDismissed(bool close)
{
    if (close != d->closeOnDismissed) {
        d->closeOnDismissed = close;
    }
}

void DLayerShellWindow::setScope(const QString& scope)
{
    if (scope != d->scope) {
        d->scope = scope;
        Q_EMIT scopeChanged();
    }
}

QString DLayerShellWindow::scope() const
{
    return d->scope;
}

DLayerShellWindow::Layer DLayerShellWindow::layer() const
{
    return d->layer;
}

static QMap<QWindow*, DLayerShellWindow*> s_map;

DLayerShellWindow::~DLayerShellWindow()
{
    s_map.remove(d->parentWindow);
}

DLayerShellWindow::DLayerShellWindow(QWindow* window)
    : QObject(window)
    , d(new DLayerShellWindowPrivate(window))
{
    s_map.insert(window, this);
    window->create();
    if (dynamic_cast<QtWaylandClient::QWaylandWindow *>(window->handle())) {
        window->installEventFilter(this);
        installWaylandShellIntegration();
    }
#ifdef BUILD_WITH_X11
    else if (dynamic_cast<QNativeInterface::Private::QXcbWindow *>(window->handle())) {
        new LayerShellEmulation(window, this);
        qCInfo(layershellwindow) << "not a wayland window, try to emulate on x11";
    }
#endif
    else {
        qCWarning(layershellwindow) << "not a wayland window, will not create zwlr_layer_surface";
    }
}

bool DLayerShellWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == d->parentWindow && event->type() == QEvent::PlatformSurface) {
        auto *surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
        if (surfaceEvent->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated
            && dynamic_cast<QtWaylandClient::QWaylandWindow *>(d->parentWindow->handle())) {
            // Only bind the existing platform window; never create one from this event.
            if (!installWaylandShellIntegration())
                qCWarning(layershellwindow) << "Failed to restore layer-shell integration for" << d->scope;
        }
    }
    return QObject::eventFilter(watched, event);
}

bool DLayerShellWindow::installWaylandShellIntegration()
{
    auto *waylandWindow = dynamic_cast<QtWaylandClient::QWaylandWindow *>(d->parentWindow->handle());
    if (!waylandWindow)
        return false;

    static QWaylandLayerShellIntegration *shellIntegration = nullptr;
    if (!shellIntegration) {
        shellIntegration = new QWaylandLayerShellIntegration();
        if (!shellIntegration->initialize(waylandWindow->display())) {
            delete shellIntegration;
            shellIntegration = nullptr;
            qCWarning(layershellwindow) << "failed to init dlayershell intergration";
            return false;
        }
    }

    if (!waylandWindow->shellSurface())
        waylandWindow->setShellIntegration(shellIntegration);
    return waylandWindow->shellIntegration() == shellIntegration;
}

bool DLayerShellWindow::isResizing() const
{
    return d->resizing;
}

void DLayerShellWindow::setResizing(bool resizing)
{
    if (d->resizing == resizing)
        return;
    d->resizing = resizing;
    Q_EMIT resizingChanged();
}

DLayerShellWindow* DLayerShellWindow::get(QWindow* window)
{
    auto dlayerShellWindow = s_map.value(window);
    if (dlayerShellWindow) {
        return dlayerShellWindow;
    }
    return new DLayerShellWindow(window);
}

DLayerShellWindow* DLayerShellWindow::qmlAttachedProperties(QObject *object)
{
    auto window = qobject_cast<QWindow*>(object);
    if (window)
        return get(window);
    qCWarning(layershellwindow) << "not a qwindow unable to create DLayerShellWindow";
    return nullptr;
}
DS_END_NAMESPACE
