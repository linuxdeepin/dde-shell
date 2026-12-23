// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "panel.h"

#include <QScreen>

namespace dock
{
struct TaskPolicy {
    explicit TaskPolicy(const ds::DPanel *panel)
    {
        const int scope = panel->property("appDisplayScope").toInt();
        const bool primary = panel->property("primary").toBool();
        showAll = scope == 0 || (scope == 1 && primary);
        includePinned = primary;
        includeGroupMembers = scope == 1;
        localOrder = scope == 2;
    }

    static bool belongsToPanel(const ds::DPanel *panel, QScreen *owner)
    {
        // A minimized window may still belong to a mirrored output without a panel.
        auto screen = panel->property("dockScreen").value<QScreen *>();
        return screen && owner && screen->geometry() == owner->geometry();
    }

    // Replace only slots represented on this panel, keeping hidden entries in place.
    static QStringList mergeOrder(QStringList order, const QStringList &visible)
    {
        order.removeDuplicates();
        QStringList sorted;
        for (const auto &id : visible) {
            if (order.contains(id) && !sorted.contains(id))
                sorted.append(id);
        }
        auto next = sorted.cbegin();
        for (auto &id : order) {
            if (sorted.contains(id))
                id = *next++;
        }
        return order;
    }

    bool showAll;
    bool includePinned;
    bool includeGroupMembers;
    bool localOrder;
};
}
