// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "panel.h"
#include "taskpanel.h"
#include "dsglobal.h"
#include "constants.h"

#include <QDBusContext>
#include <QPointer>
#include <QPointF>

namespace dock {
class DockHelper;

class DockPanel : public DS_NAMESPACE::DPanel, public QDBusContext, public TaskPanel
{
    Q_OBJECT
    Q_INTERFACES(dock::TaskPanel)
    Q_PROPERTY(bool localTaskOrder READ localTaskOrder NOTIFY policyChanged FINAL)
    Q_PROPERTY(int popupOffset MEMBER m_popupOffset NOTIFY popupOffsetChanged FINAL)
    Q_PROPERTY(int itemMaxSize MEMBER m_itemMaxSize NOTIFY itemMaxSizeChanged FINAL)
    Q_PROPERTY(qreal iconSize MEMBER m_iconSize NOTIFY iconSizeChanged FINAL)
    Q_PROPERTY(qreal cornerRadius MEMBER m_cornerRadius NOTIFY cornerRadiusChanged FINAL)
    Q_PROPERTY(bool dragging MEMBER m_dragging NOTIFY draggingChanged FINAL)
    Q_PROPERTY(int centerCount MEMBER m_centerCount NOTIFY centerCountChanged FINAL)
    Q_PROPERTY(qreal centerSpace MEMBER m_centerSpace NOTIFY centerSpaceChanged FINAL)
    Q_PROPERTY(bool taskOverflowActive MEMBER m_taskOverflowActive NOTIFY taskOverflowActiveChanged FINAL)
    Q_PROPERTY(bool traySizeAnimationRunning MEMBER m_traySizeAnimationRunning NOTIFY traySizeAnimationRunningChanged FINAL)
    Q_PROPERTY(int dockDisplayScope READ dockDisplayScope NOTIFY policyChanged FINAL)
    Q_PROPERTY(int appDisplayScope READ appDisplayScope NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool showTray READ showTray NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool primary READ primary NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool multiple READ multiple NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool compatibility READ compatibility NOTIFY policyChanged FINAL)
    Q_PROPERTY(QRect geometry READ geometry NOTIFY geometryChanged FINAL)
    Q_PROPERTY(QRect contentRectInWindow READ contentRectInWindow FINAL)

    Q_PROPERTY(QRect frontendWindowRect READ frontendWindowRect NOTIFY frontendWindowRectChanged FINAL)
    Q_PROPERTY(bool launcherShown READ launcherShown WRITE setLauncherShown NOTIFY launcherShownChanged FINAL)

    Q_PROPERTY(HideState hideState READ hideState WRITE setHideState NOTIFY hideStateChanged FINAL)
    Q_PROPERTY(ColorTheme colorTheme READ colorTheme WRITE setColorTheme NOTIFY colorThemeChanged FINAL)

    Q_PROPERTY(uint dockSize READ dockSize WRITE setDockSize NOTIFY dockSizeChanged FINAL)
    Q_PROPERTY(HideMode hideMode READ hideMode WRITE setHideMode NOTIFY hideModeChanged FINAL)
    Q_PROPERTY(Position position READ position WRITE setPosition NOTIFY positionChanged FINAL)
    Q_PROPERTY(ItemAlignment itemAlignment READ itemAlignment WRITE setItemAlignment NOTIFY itemAlignmentChanged FINAL)
    Q_PROPERTY(bool fashionMode READ fashionMode NOTIFY fashionModeChanged FINAL)
    Q_PROPERTY(IndicatorStyle indicatorStyle READ indicatorStyle WRITE setIndicatorStyle NOTIFY indicatorStyleChanged FINAL)
    Q_PROPERTY(bool showInPrimary READ showInPrimary WRITE setShowInPrimary NOTIFY showInPrimaryChanged FINAL)
    Q_PROPERTY(QScreen *dockScreen READ dockScreen NOTIFY dockScreenChanged FINAL)
    Q_PROPERTY(QString screenName READ screenName NOTIFY screenNameChanged FINAL)
    Q_PROPERTY(bool locked READ locked WRITE setLocked NOTIFY lockedChanged FINAL)
    Q_PROPERTY(bool isResizing READ isResizing WRITE setIsResizing NOTIFY isResizingChanged FINAL)
    Q_PROPERTY(bool contextMenuEnabled READ contextMenuEnabled NOTIFY contextMenuEnabledChanged FINAL)
    Q_PROPERTY(bool fashionModeEnabled READ fashionModeEnabled NOTIFY fashionModeEnabledChanged FINAL)
    Q_PROPERTY(QString cardCurrent READ cardCurrent WRITE setCardCurrent NOTIFY cardCurrentChanged FINAL)

    Q_PROPERTY(qreal devicePixelRatio READ devicePixelRatio NOTIFY devicePixelRatioChanged FINAL)

    Q_PROPERTY(bool debugMode READ debugMode FINAL CONSTANT)

    Q_PROPERTY(bool contextDragging READ contextDragging WRITE setContextDragging NOTIFY contextDraggingChanged FINAL)
    Q_PROPERTY(bool containsMouse READ containsMouse NOTIFY containsMouseChanged FINAL)
    Q_PROPERTY(QPointF cursorPosition READ cursorPosition NOTIFY cursorPositionChanged FINAL)

public:
    explicit DockPanel(QObject *parent = nullptr);

    bool load() override;
    bool init() override;
    int dockDisplayScope() const;
    int appDisplayScope() const;
    bool showTray() const;
    bool primary() const;
    bool multiple() const;
    bool compatibility() const;
    void followScreen(QScreen *screen);


    void ReloadPlugins();
    void callShow();

    QRect geometry();
    QRect contentRectInWindow();
    QRect contentRectOnScreen();
    QRect frontendWindowRect();
    void setFrontendWindowRect(int transformOffsetX, int transformOffsetY);

    HideState hideState();

    ColorTheme colorTheme();
    void setColorTheme(const ColorTheme& theme);

    uint dockSize();
    void setDockSize(const uint& size);
    Q_INVOKABLE void commitResize(QScreen *source, int size);

    HideMode hideMode();
    void setHideMode(const HideMode& mode);

    Position position() const;
    void setPosition(const Position& position);

    ItemAlignment itemAlignment();
    void setItemAlignment(const ItemAlignment& alignment);

    bool fashionMode();

    // The card shown in the card area, kept as "pluginId::itemKey" so it stays
    // valid across restarts even when the card surfaces show up in a different
    // order than before.
    QString cardCurrent() const;
    void setCardCurrent(const QString &cardCurrent);

    IndicatorStyle indicatorStyle();
    void setIndicatorStyle(const IndicatorStyle& style);

    bool launcherShown() const { return m_launcherShown; }
    void setLauncherShown(bool visible);

    bool debugMode() const;

    Q_INVOKABLE void openDockSettings();

    // All dock applets share the panel's Wayland tooltip/preview context.
    Policy taskPolicy() const override;
    bool localTaskOrder() const { return taskPolicy().localOrder; }
    QString taskOrderKey() const override;
    bool containsOutput(const QScreen *output) const override;
    bool acceptsIconGeometry(const QScreen *output) const override;
    QWindow *taskAnchor() const override;
    QObject *dockPreviewContext() override;
    uint previewDirection() const override;

    Q_INVOKABLE void notifyDockPositionChanged(int offsetX, int offsetY);
    
    // Move XEmbed window relative to anchor window's surface (Wayland only)
    // anchorWindow: the window containing the plugin item (dock panel or popup window)
    Q_INVOKABLE bool moveXEmbedWindow(uint32_t wid, double dx, double dy, QQuickWindow *anchorWindow = nullptr);

    bool showInPrimary() const;
    void setShowInPrimary(bool newShowInPrimary);

    bool locked() const;
    void setLocked(bool newLocked);
    bool contextMenuEnabled() const;
    // 时尚模式是否允许开启，对应 DConfig 的 enableFashionMode，默认开启。
    // 关闭时右键菜单不显示时尚模式入口，已保存的时尚模式也会回退成居中模式。
    bool fashionModeEnabled() const;

    void setHideState(HideState newHideState);
    QScreen* dockScreen();
    void setDockScreen(QScreen *screen);
    void restoreWindowIfNeeded();
    QString screenName() const;

    qreal devicePixelRatio() const;

    bool contextDragging() const;
    void setContextDragging(bool newContextDragging);

    bool containsMouse() const { return m_containsMouse; }
    QPointF cursorPosition() const { return m_cursorPosition; }

    bool isResizing() const;
    void setIsResizing(bool resizing);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    void onWindowGeometryChanged();
    void updateDockScreen();
    void onScreenRemoved(QScreen *screen);
    void syncSpotlightTracking();

Q_SIGNALS:
    void policyChanged();
    void viewDeactivated();
    void popupCreated(QObject *popup);
    void popupClosed();
    void popupOffsetChanged();
    void centerLayoutChanged();
    void itemMaxSizeChanged();
    void iconSizeChanged();
    void cornerRadiusChanged();
    void draggingChanged();
    void centerCountChanged();
    void centerSpaceChanged();
    void taskOverflowActiveChanged();
    void traySizeAnimationRunningChanged();
    void geometryChanged(QRect geometry);
    void frontendWindowRectChanged(QRect frontendWindowRect);
    void hideStateChanged(HideState state);
    void colorThemeChanged(ColorTheme theme);
    void launcherShownChanged();

    void dockSizeChanged(uint size);
    void hideModeChanged(HideMode mode);
    void beforePositionChanged(Position beforePosition);
    void positionChanged(Position position);
    void itemAlignmentChanged(ItemAlignment alignment);
    void fashionModeChanged();
    void cardCurrentChanged(const QString &cardCurrent);
    void indicatorStyleChanged(IndicatorStyle style);
    void showInPrimaryChanged(bool showInPrimary);
    void dockScreenChanged(QScreen *screen);
    void screenNameChanged();
    void requestClosePopup();
    void leftEdgeClicked(const QString &minOrder);
    void devicePixelRatioChanged(qreal ratio);
    void lockedChanged(bool locked);
    void contextMenuEnabledChanged(bool enabled);
    void fashionModeEnabledChanged(bool enabled);

    void contextDraggingChanged();
    void containsMouseChanged(bool containsMouse);
    void cursorPositionChanged(const QPointF &cursorPosition);
    void isResizingChanged(bool isResizing);

    // Emitted when async XEmbed window move completes
    void xembedWindowMoveResult(uint32_t wid, bool success);

private:
    void setContainsMouse(bool containsMouse);
    void setCursorPosition(const QPointF &cursorPosition);

    int m_popupOffset {};
    int m_itemMaxSize {};
    qreal m_iconSize {};
    qreal m_cornerRadius {};
    bool m_dragging {};
    int m_centerCount {};
    qreal m_centerSpace {};
    bool m_taskOverflowActive {};
    bool m_traySizeAnimationRunning {};
    bool m_spotlightTracking = false;
    bool m_containsMouse = false;
    QPointF m_cursorPosition;
    ColorTheme m_theme;
    HideState m_hideState;
    DockHelper* m_helper = nullptr;
    QPointer<QScreen> m_dockScreen;
    QMetaObject::Connection m_screenGeometry;
    bool m_retiring = false;
    bool m_launcherShown;
    bool m_contextDragging;
    bool m_isResizing;
    QRect m_frontendWindowRect;
};

}
