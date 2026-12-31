// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "abstractwindow.h"
#include "abstractwindowmonitor.h"
#include "x11preview.h"
#include "x11window.h"

#include <cstdint>
#include <memory>
#include <xcb/xcb.h>
#include <xcb/xproto.h>

#include <QHash>
#include <QScopedPointer>
#include <QAbstractNativeEventFilter>

namespace dock {
class X11WindowMonitor;

class XcbEventFilter: public QAbstractNativeEventFilter
{
public:
    explicit XcbEventFilter(X11WindowMonitor *monitor);
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *) override;

private:
    QPointer<X11WindowMonitor> m_monitor;
};

class X11WindowMonitor : public AbstractWindowMonitor
{
    Q_OBJECT

public:
    explicit X11WindowMonitor(QObject* parent = nullptr);
    ~X11WindowMonitor() override;
    virtual void start() override;
    virtual void stop() override;
    virtual void clear() override;

    virtual QPointer<AbstractWindow> getWindowByWindowId(ulong windowId) override;
    virtual void presentWindows(QList<uint32_t> windows) override;
    virtual void hideItemPreview() override;
    virtual void hideItemPreviewImmediately() override;
    void previewWindow(uint32_t winId);
    void cancelPreviewWindow();
    void setPreviewOpacity(double opacity);
    void clearPreviewState();

    void
    requestPreview(QAbstractItemModel *sourceModel, QWindow *relativePositionItem, int32_t previewXoffset, int32_t previewYoffset, uint32_t direction) override;
    void requestUpdateWindowIconGeometry(const QModelIndex &index, const QRect &geometry, QObject *delegate = nullptr) const override;

Q_SIGNALS:
    void windowMapped(xcb_window_t window);
    void windowDestroyed(xcb_window_t window);
    void windowPropertyChanged(xcb_window_t window, xcb_atom_t atom);

private Q_SLOTS:
    void onWindowMapped(xcb_window_t window);
    void onWindowDestroyed(xcb_window_t window);
    void onWindowPropertyChanged(xcb_window_t window, xcb_atom_t atom);

private:
    void monitorX11Event();
    void handleRootWindowPropertyNotifyEvent(xcb_atom_t atom);
    void handleRootWindowClientListChanged();

private:
    xcb_window_t m_rootWindow;
    QScopedPointer<XcbEventFilter> m_xcbEventFilter;
    std::unique_ptr<X11WindowPreviewContainer> m_windowPreview;
    QHash<xcb_window_t, QSharedPointer<X11Window>> m_windows;
    double m_opacity;

};
}
