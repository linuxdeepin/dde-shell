// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panelwindow.h"
#include "layershell/dlayershellwindow.h"
#include "panel.h"

#include <QGuiApplication>
#include <QQmlInfo>
#include <QScreen>
#include <utility>

DS_BEGIN_NAMESPACE

using Layer = DLayerShellWindow;

// DLayerShellWindow::get() would create a platform surface even for an
// ordinary window. Only use the role already selected by the window owner.
static Layer *layerOf(QWindow *window)
{
    return window->findChild<Layer *>(QString(), Qt::FindDirectChildrenOnly);
}

PanelWindow *PanelWindow::qmlAttachedProperties(QObject *object)
{
    if (auto window = qobject_cast<QQuickWindow *>(object))
        return new PanelWindow(window);
    qmlWarning(object) << "PanelWindow must be attached to a Window";
    return nullptr;
}

PanelWindow::PanelWindow(QQuickWindow *target)
    : QObject(target)
    , m_target(target)
{
    m_update.setSingleShot(true);
    connect(&m_update, &QTimer::timeout, this, &PanelWindow::place);
    connect(target, &QWindow::visibleChanged, this, [this](bool visible) {
        if (visible) {
            place();
            // X11 may center the window during its first map.
            schedule();
        } else {
            m_update.stop();
        }
    });
    connect(target, &QWindow::widthChanged, this, &PanelWindow::schedule);
    connect(target, &QWindow::heightChanged, this, &PanelWindow::schedule);
}

void PanelWindow::setSpacing(int spacing)
{
    spacing = qMax(0, spacing);
    if (m_spacing == spacing)
        return;
    m_spacing = spacing;
    schedule();
    Q_EMIT spacingChanged();
}

void PanelWindow::setAnchorItem(QQuickItem *item)
{
    if (item == m_anchor)
        return;
    m_anchor = item;
    trackAnchor();
    Q_EMIT anchorItemChanged();
}

void PanelWindow::trackAnchor()
{
    m_update.stop();
    for (const auto &connection : std::as_const(m_connections))
        disconnect(connection);
    m_connections.clear();
    m_source.clear();
    if (!m_anchor)
        return;

    // Follow the entire visual path. An ancestor can move without changing
    // the icon's own x/y (for example when the panel changes alignment).
    for (auto item = m_anchor.data(); item; item = item->parentItem()) {
        m_connections << connect(item, &QQuickItem::xChanged, this, &PanelWindow::schedule)
                      << connect(item, &QQuickItem::yChanged, this, &PanelWindow::schedule)
                      << connect(item, &QQuickItem::scaleChanged, this, &PanelWindow::schedule)
                      << connect(item, &QQuickItem::parentChanged, this, &PanelWindow::trackAnchor);
    }
    m_connections << connect(m_anchor, &QQuickItem::windowChanged, this, &PanelWindow::trackAnchor)
                  << connect(m_anchor, &QObject::destroyed, this, [this] {
                         m_anchor.clear();
                         trackAnchor();
                         m_target->hide();
                         Q_EMIT anchorItemChanged();
                     });

    auto panel = DPanel::qmlAttachedProperties(m_anchor);
    auto source = panel ? panel->window() : m_anchor->window();
    if (panel)
        m_connections << connect(panel, &DPanel::rootObjectChanged, this, &PanelWindow::trackAnchor);
    if (!source || source == m_target || source != m_anchor->window())
        return;
    m_source = source;
    m_connections << connect(source, &QWindow::screenChanged, this, &PanelWindow::trackAnchor)
                  << connect(source, &QWindow::widthChanged, this, &PanelWindow::schedule)
                  << connect(source, &QWindow::heightChanged, this, &PanelWindow::schedule);
    if (auto screen = source->screen())
        m_connections << connect(screen, &QScreen::geometryChanged, this, &PanelWindow::schedule);
    if (auto layer = layerOf(source)) {
        m_connections << connect(layer, &Layer::anchorsChanged, this, &PanelWindow::schedule)
                      << connect(layer, &Layer::marginsChanged, this, &PanelWindow::schedule)
                      << connect(layer, &Layer::exclusionZoneChanged, this, &PanelWindow::schedule);
    }
    // Select the output before the layer surface is mapped.
    place();
}

void PanelWindow::schedule()
{
    if (m_target->isVisible() && m_anchor)
        m_update.start();
}

void PanelWindow::place()
{
    if (!m_source || !m_anchor || !m_source->screen())
        return;
    auto screen = m_source->screen();
    const auto output = screen->geometry();
    const bool wayland = QGuiApplication::platformName().startsWith("wayland");
    m_target->setScreen(screen);
    auto targetLayer = layerOf(m_target);
    const auto horizontal = Layer::Anchors(Layer::AnchorLeft) | Layer::AnchorRight;
    const auto vertical = Layer::Anchors(Layer::AnchorTop) | Layer::AnchorBottom;
    if (targetLayer && targetLayer->anchors() == (horizontal | vertical)) {
        if (!wayland)
            m_target->setGeometry(output);
        return;
    }

    auto layer = layerOf(m_source);
    if (!layer || (wayland && !targetLayer))
        return;
    // A panel can be anchored to one edge or stretched across three edges.
    const auto anchors = layer->anchors();
    const bool side = anchors.testFlag(Layer::AnchorLeft) != anchors.testFlag(Layer::AnchorRight);
    const bool row = anchors.testFlag(Layer::AnchorTop) != anchors.testFlag(Layer::AnchorBottom);
    if (side == row)
        return;
    const bool right = side && anchors.testFlag(Layer::AnchorRight);
    const bool bottom = row && anchors.testFlag(Layer::AnchorBottom);
    const auto point = m_anchor->mapToScene(QPointF()).toPoint();
    const int length = side ? output.height() : output.width();
    const int size = side ? m_target->height() : m_target->width();
    // Layer surfaces do not provide a reliable desktop-global x/y. Along
    // the edge they are either stretched between margins or centered.
    const bool stretched = anchors.testFlags(side ? vertical : horizontal);
    const int offset = stretched ? (side ? layer->topMargin() : layer->leftMargin())
                                 : (length - (side ? m_source->height() : m_source->width())) / 2;
    const int along = qBound(m_spacing, offset + (side ? point.y() : point.x()),
                             qMax(m_spacing, length - size - m_spacing));
    const int thickness = side ? m_source->width() + layer->leftMargin() + layer->rightMargin()
                               : m_source->height() + layer->topMargin() + layer->bottomMargin();
    const int reserved = wayland && targetLayer->exclusionZone() >= 0 ? qMax(0, layer->exclusionZone()) : 0;
    const int away = m_spacing + qMax(0, thickness - reserved);
    if (wayland) {
        targetLayer->setAnchors(Layer::Anchors(right ? Layer::AnchorRight : Layer::AnchorLeft)
                                | (bottom ? Layer::AnchorBottom : Layer::AnchorTop));
        targetLayer->setLeftMargin(side ? (right ? 0 : away) : along);
        targetLayer->setTopMargin(side ? along : (bottom ? 0 : away));
        targetLayer->setRightMargin(right ? away : 0);
        targetLayer->setBottomMargin(bottom ? away : 0);
    } else {
        const int x = row ? along : (right ? output.width() - m_target->width() - away : away);
        const int y = side ? along : (bottom ? output.height() - m_target->height() - away : away);
        m_target->setPosition(output.topLeft() + QPoint(x, y));
    }
}

DS_END_NAMESPACE
