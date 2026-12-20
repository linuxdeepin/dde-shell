// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>

class QScreen;
class QWindow;

namespace dock {

// Internal contract between the panel and the task model / native backends.
// The panel resolves user policy and output topology into local decisions.
class TaskPanel
{
public:
    struct Policy {
        bool showAll;
        bool includePinned;
        bool includeGroupMembers;
        bool localOrder;
        bool writeSharedOrder;
    };

    virtual ~TaskPanel() = default;
    virtual Policy taskPolicy() const = 0;
    virtual QString taskOrderKey() const = 0;
    virtual bool containsOutput(const QScreen *output) const = 0;
    virtual bool acceptsIconGeometry(const QScreen *output) const = 0;

    // Only the platform backends need a native anchor.
    virtual QWindow *taskAnchor() const = 0;
    virtual QObject *dockPreviewContext() = 0;
    virtual uint previewDirection() const = 0;
};

}

Q_DECLARE_INTERFACE(dock::TaskPanel, "org.deepin.ds.dock.TaskPanel/1.0")
