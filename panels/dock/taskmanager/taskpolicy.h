// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "panel.h"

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
        writeSharedOrder = scope == 0 || primary;
    }

    bool showAll;
    bool includePinned;
    bool includeGroupMembers;
    bool localOrder;
    bool writeSharedOrder;
};
}
