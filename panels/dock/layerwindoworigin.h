// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QMargins>
#include <QPoint>
#include <QRect>
#include <QSize>

namespace dock {

// Where the compositor puts a layer surface of the given size on a screen, in
// the logical coordinates of the desktop. An axis that is anchored to both
// edges, or to none, is centered between its margins.
inline QPoint layerWindowOrigin(const QRect &screen, const QSize &window, Qt::Edges anchors, const QMargins &margins)
{
    const auto place = [](int start, int length, int size, bool atStart, bool atEnd, int startMargin, int endMargin) {
        if (atStart && !atEnd)
            return start + startMargin;
        if (atEnd && !atStart)
            return start + length - size - endMargin;
        if (atStart && atEnd)
            return start + startMargin + (length - startMargin - endMargin - size) / 2;
        return start + (length - size) / 2;
    };

    return QPoint(place(screen.x(), screen.width(), window.width(),
                        anchors.testFlag(Qt::LeftEdge), anchors.testFlag(Qt::RightEdge),
                        margins.left(), margins.right()),
                  place(screen.y(), screen.height(), window.height(),
                        anchors.testFlag(Qt::TopEdge), anchors.testFlag(Qt::BottomEdge),
                        margins.top(), margins.bottom()));
}

// The screen edge a layer surface is at: the one it is anchored to without being
// anchored to the opposite one.
inline Qt::Edge layerWindowEdge(Qt::Edges anchors)
{
    if (anchors.testFlag(Qt::TopEdge) != anchors.testFlag(Qt::BottomEdge))
        return anchors.testFlag(Qt::TopEdge) ? Qt::TopEdge : Qt::BottomEdge;
    if (anchors.testFlag(Qt::LeftEdge) != anchors.testFlag(Qt::RightEdge))
        return anchors.testFlag(Qt::LeftEdge) ? Qt::LeftEdge : Qt::RightEdge;
    return Qt::BottomEdge;
}

// Moves a position in an area of the dock to the edge of the area that faces
// the desktop. A position that is not in the area is returned as it is.
inline QPoint positionOutside(const QRect &area, const QPoint &pos, Qt::Edge dockEdge)
{
    if (!area.contains(pos))
        return pos;

    switch (dockEdge) {
    case Qt::TopEdge:
        return QPoint(pos.x(), area.y() + area.height());
    case Qt::RightEdge:
        return QPoint(area.x(), pos.y());
    case Qt::BottomEdge:
        return QPoint(pos.x(), area.y());
    case Qt::LeftEdge:
        return QPoint(area.x() + area.width(), pos.y());
    }
    return pos;
}

}
