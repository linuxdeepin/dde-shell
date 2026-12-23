// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dockhelper.h"
#include "constants.h"
#include "dockpanel.h"

#include <QDBusConnection>
#include <QGuiApplication>
#include <QPointer>
#include <utility>

namespace dock
{
DockHelper::DockHelper(DockPanel *parent)
    : QObject(parent)
    , m_hideTimer(new QTimer(this))
    , m_showTimer(new QTimer(this))
{
    m_hideTimer->setInterval(400);
    m_showTimer->setInterval(400);
    m_hideTimer->setSingleShot(true);
    m_showTimer->setSingleShot(true);

    // The task manager is a child of this panel. A global bridge would
    // subscribe every helper to the first panel.
    for (auto applet : parent->applets()) {
        if (applet->pluginId() == "org.deepin.ds.dock.taskmanager") {
            connect(applet, SIGNAL(windowFullscreenChanged(bool)), this, SLOT(setFullscreen(bool)));
            connect(applet, &QObject::destroyed, this, [this] { setFullscreen(false); });
            break;
        }
    }
    qApp->installEventFilter(this);
    QMetaObject::invokeMethod(this, &DockHelper::initAreas, Qt::QueuedConnection);
    QMetaObject::invokeMethod(this, &DockHelper::checkNeedShowOrNot, Qt::QueuedConnection);

    connect(parent, &DockPanel::rootObjectChanged, this, &DockHelper::initAreas);
    connect(parent, &DockPanel::policyChanged, this, &DockHelper::initAreas);
    connect(parent, &DockPanel::dockScreenChanged, this, &DockHelper::initAreas);
    connect(parent, &DockPanel::aboutToRemove, this, [this] {
        m_retiring = true;
        qApp->removeEventFilter(this);
        m_showTimer->stop();
        m_hideTimer->stop();
        clearAreas();
    });
    connect(parent, &DockPanel::hideStateChanged, this, &DockHelper::updateAllDockWakeArea);
    connect(parent, &DockPanel::hideModeChanged, m_hideTimer, static_cast<void (QTimer::*)()>(&QTimer::start));
    connect(parent, &DockPanel::hideModeChanged, m_showTimer, static_cast<void (QTimer::*)()>(&QTimer::start));
    connect(parent, &DockPanel::positionChanged, this, [this](Position pos) {
        std::for_each(m_areas.begin(), m_areas.end(), [pos](const auto &area) {
            if (!area)
                return;
            area->updateDockWakeArea(pos);
        });
    });

    connect(m_hideTimer, &QTimer::timeout, this, &DockHelper::checkNeedHideOrNot);
    connect(m_showTimer, &QTimer::timeout, this, &DockHelper::checkNeedShowOrNot);

    QDBusConnection::sessionBus().connect(QString(),
                                          QStringLiteral("/KWin"),
                                          QStringLiteral("org.kde.KWin"),
                                          QStringLiteral("MultitaskStateChanged"),
                                          this,
                                          SLOT(onMultitaskStateChanged(bool)));

    connect(this, &DockHelper::isWindowOverlapChanged, this, [this](bool overlap) {
        if (overlap) {
            m_hideTimer->start();
        } else {
            m_showTimer->start();
        }
    });
    connect(this, &DockHelper::currentActiveWindowFullscreenChanged, this, [this] (bool isFullscreen) {
        if (isFullscreen) {
            checkNeedHideOrNot();
        } else {
            checkNeedShowOrNot();
        }
    });
}

void DockHelper::setFullscreen(bool fullscreen)
{
    if (m_retiring || m_fullscreen == fullscreen)
        return;
    m_fullscreen = fullscreen;
    Q_EMIT currentActiveWindowFullscreenChanged(fullscreen);
}

bool DockHelper::eventFilter(QObject *watched, QEvent *event)
{
    if (!watched->isWindowType()) {
        return false;
    }

    auto window = static_cast<QWindow *>(watched);
    if (!window) {
        return false;
    }

    // skip tooltip windows
    if (window->flags().testFlags(Qt::ToolTip)) {
        if (!window->property("isDockPreview").toBool()) {
            return false;
        }
    }

    auto topTransientParent = window;
    while (topTransientParent->transientParent()) {
        topTransientParent = topTransientParent->transientParent();
    }

    // not dock panel or dock popup has a enter event
    if (window != parent()->rootObject() && topTransientParent != parent()->rootObject()) {
        return false;
    }

    switch (event->type()) {
    case QEvent::Enter: {
        m_enters.insert(window, true);
        if (m_hideTimer->isActive()) {
            m_hideTimer->stop();
        }

        m_showTimer->start();
        break;
    }
    case QEvent::Leave: {
        m_enters.insert(window, false);
        if (m_showTimer->isActive()) {
            m_showTimer->stop();
        }

        m_hideTimer->start();
        break;
    }
    case QEvent::Show: {
        // if the dock's subwindow is show, the dock is not hidden
        if (window->transientParent() != NULL && 
            topTransientParent == parent()->rootObject()) {
            m_transientChildShows.insert(window, true);
            ++m_edgeGeneration;
            if (m_hideTimer->isActive()) {
                m_hideTimer->stop();
            }
        }
        break;
    }
    case QEvent::Hide: {
        m_enters.remove(window);
        if (window->transientParent() != NULL && 
            topTransientParent == parent()->rootObject()) {
            m_transientChildShows.remove(window);
            m_hideTimer->start();
        }
        break;
    }
    default: {
    }
    }

    return false;
}

bool DockHelper::wakeUpAreaNeedShowOnThisScreen(QScreen *screen)
{
    if (m_retiring || !parent()->dockScreen())
        return false;
    return screen == parent()->dockScreen() ? parent()->hideState() != Show
                                            : parent()->dockDisplayScope() == 1;
}

void DockHelper::enterScreen(QScreen *screen)
{
    const auto generation = ++m_edgeGeneration;
    if (!screen || !wakeUpAreaNeedShowOnThisScreen(screen))
        return;

    auto nowScreen = parent()->dockScreen();

    if (nowScreen == screen) {
        parent()->setHideState(Show);
        parent()->restoreWindowIfNeeded();
        return;
    }

    // Do not switch screen if any popup/transient child window is showing
    for (auto show : m_transientChildShows) {
        if (show) {
            parent()->setHideState(Show);
            parent()->restoreWindowIfNeeded();
            return;
        }
    }

    QPointer<QScreen> targetScreen(screen);
    QTimer::singleShot(200, this, [this, targetScreen, generation]() {
        if (generation != m_edgeGeneration || !targetScreen || !qApp->screens().contains(targetScreen)
            || !wakeUpAreaNeedShowOnThisScreen(targetScreen) || parent()->contextDragging()
            || m_previewShown || !m_transientChildShows.isEmpty())
            return;

        parent()->followScreen(targetScreen);
        parent()->setHideState(Show);
        parent()->restoreWindowIfNeeded();
        updateAllDockWakeArea();
    });
}

void DockHelper::leaveScreen()
{
    ++m_edgeGeneration;
    m_hideTimer->start();
}

void DockHelper::updateAllDockWakeArea()
{
    for (auto screen : m_areas.keys()) {
        auto area = m_areas.value(screen);
        if (nullptr == area)
            continue;

        if (wakeUpAreaNeedShowOnThisScreen(screen)) {
            area->open();
            area->updateDockWakeArea(parent()->position());
        } else {
            area->close();
        }
    }
}

void DockHelper::checkNeedHideOrNot()
{
    bool needHide = false;
    switch (parent()->hideMode()) {
    case KeepShowing: {
        // KeepShow. current activeWindow is fullscreend.
        needHide = currentActiveWindowFullscreened();
        break;
    }
    case SmartHide: {
        // SmartHide. window overlap.
        needHide = isWindowOverlap();
        break;
    }
    case KeepHidden: {
        // only any enter
        needHide = true;
        break;
    }
    }

    needHide &= !parent()->contextDragging();
    needHide &= !m_previewShown;

    // any enter will not make hide
    for (auto enter : m_enters) {
        needHide &= !enter;
    }

    for (auto show : m_transientChildShows) {
        needHide &= !show;
    }    

    if (m_inMultitaskView) {
        needHide = false;
    }

    if (needHide)
        parent()->setHideState(Hide);
}

void DockHelper::checkNeedShowOrNot()
{
    bool needShow = false;
    switch (parent()->hideMode()) {
    case KeepShowing: {
        // KeepShow. currentWindow is not fullscreened.
        needShow = !currentActiveWindowFullscreened();
        break;
    }
    case SmartHide: {
        // SmartHide. no window overlap.
        needShow = !isWindowOverlap();
        break;
    }
    case KeepHidden: {
        // KeepHidden only any enter.
        needShow = false;
        break;
    }
    }

    for (auto enter : m_enters) {
        needShow |= enter;
    }

    if (m_inMultitaskView) {
        needShow = true;
    }

    if (needShow)
        parent()->setHideState(Show);
}

void DockHelper::setPreviewShown(bool shown)
{
    if (m_previewShown == shown)
        return;

    m_previewShown = shown;
    if (shown) {
        m_hideTimer->stop();
        parent()->setHideState(Show);
    } else {
        m_hideTimer->start();
    }
}

void DockHelper::onMultitaskStateChanged(bool inMultitask)
{
    if (m_inMultitaskView != inMultitask) {
        m_inMultitaskView = inMultitask;
        if (m_inMultitaskView) {
            checkNeedShowOrNot();
        } else {
            checkNeedHideOrNot();
        }
    }
}

DockPanel* DockHelper::parent()
{
    return static_cast<DockPanel *>(QObject::parent());
}

void DockHelper::clearAreas()
{
    ++m_edgeGeneration;
    const auto areas = std::exchange(m_areas, {});
    qApp->disconnect(this);
    for (auto area : areas)
        destroyArea(area);
}

void DockHelper::initAreas()
{
    clearAreas();
    if (m_retiring || !parent()->rootObject() || !parent()->dockScreen())
        return;

    // init areas
    for (auto screen : qApp->screens()) {
        if (parent()->dockDisplayScope() != 1 && screen != parent()->dockScreen())
            continue;
        m_areas.insert(screen, createArea(screen));
    }

    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
        if (m_areas.contains(screen) || (parent()->dockDisplayScope() != 1 && screen != parent()->dockScreen()))
            return;
        m_areas.insert(screen, createArea(screen));
        updateAllDockWakeArea();
    });

    connect(qApp, &QGuiApplication::primaryScreenChanged, this, &DockHelper::updateAllDockWakeArea);

    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *screen) {
        if (!m_areas.contains(screen))
            return;

        destroyArea(m_areas.value(screen));
        m_areas.remove(screen);
        updateAllDockWakeArea();
    });

    // init state
    updateAllDockWakeArea();
}

DockWakeUpArea::DockWakeUpArea(QScreen *screen, DockHelper *helper)
    : m_screen(screen)
    , m_helper(helper)
{
}

QScreen *DockWakeUpArea::screen()
{
    return m_screen;
}
}
