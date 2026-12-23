// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "constants.h"
#include "dockpanel.h"

#include <QObject>
#include <QQuickWindow>

namespace dock {
class DockWakeUpArea;
class DockHelper : public QObject
{
    Q_OBJECT

public:
    DockHelper(DockPanel *parent);
    bool eventFilter(QObject *watched, QEvent *event) override;

    void enterScreen(QScreen *screen);
    void leaveScreen();
    void setPreviewShown(bool shown);

    virtual QObject *dockPreviewContext(QWindow *anchor) { return nullptr; }
    
    // Move XEmbed window relative to anchor window's surface (no-op on X11)
    virtual bool moveXEmbedWindow(uint32_t wid, double dx, double dy, QQuickWindow *anchorWindow = nullptr) { return false; }

Q_SIGNALS:
    void isWindowOverlapChanged(bool overlap);
    void currentActiveWindowFullscreenChanged(bool fullscreen);

protected:
    DockPanel *parent();
    void clearAreas();
    [[nodiscard]] virtual DockWakeUpArea *createArea(QScreen *screen) = 0;
    virtual void destroyArea(DockWakeUpArea *area) = 0;

    bool currentActiveWindowFullscreened() const { return m_fullscreen; }
    virtual bool isWindowOverlap() = 0;

private:
    bool wakeUpAreaNeedShowOnThisScreen(QScreen *screen);

    void updateAllDockWakeArea();

public Q_SLOTS:
    void checkNeedHideOrNot();
    void checkNeedShowOrNot();
    void onMultitaskStateChanged(bool inMultitask);
    void setFullscreen(bool fullscreen);

private:
    void initAreas();

private:
    bool m_fullscreen = false;
    bool m_retiring = false;
    quint64 m_edgeGeneration = 0;
    bool m_inMultitaskView = false;
    bool m_previewShown = false;
    QHash<QScreen *, DockWakeUpArea *> m_areas;
    QHash<QWindow *, bool> m_enters;
    QHash<QWindow *, bool> m_transientChildShows;
    QTimer *m_hideTimer;
    QTimer *m_showTimer;
};

class DockWakeUpArea
{
public:
    QScreen *screen();
    virtual void open() = 0;
    virtual void close() = 0;

protected:
    explicit DockWakeUpArea(QScreen *screen, DockHelper *helper);
    virtual ~DockWakeUpArea() = default;
    virtual void updateDockWakeArea(Position pos) = 0;

protected:
    friend class DockHelper;
    QScreen *m_screen;
    DockHelper *m_helper;
};
}

