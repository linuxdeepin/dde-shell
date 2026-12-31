// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "dsglobal.h"
#include <QPointer>
#include <QtQuickTemplates2/private/qquickapplicationwindow_p.h>

DS_BEGIN_NAMESPACE
class PopupWindow : public QQuickApplicationWindow
{
    Q_OBJECT
    Q_PROPERTY(QWindow *transientParent READ transientParent WRITE setTransientParent NOTIFY transientParentChanged)
    Q_PROPERTY(QWindow *anchorWindow READ anchorWindow WRITE setAnchorWindow NOTIFY anchorWindowChanged)
    Q_PROPERTY(bool x11GrabFocusTransition READ x11GrabFocusTransition NOTIFY x11GrabFocusTransitionChanged)
    QML_NAMED_ELEMENT(PopupWindow)

public:
    PopupWindow(QWindow *parent = nullptr);

    QWindow *anchorWindow() const { return m_anchorWindow; }
    void setAnchorWindow(QWindow *anchor);

    bool x11GrabFocusTransition() const { return m_x11GrabFocusTransition; }
    void setX11KeyboardGrabbed(bool grabbed) { m_x11KeyboardGrabbed = grabbed; }
    Q_INVOKABLE void setWindowGeometry(int px, int py, int pw, int ph);

protected:
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;

signals:
    void anchorWindowChanged();
    void x11GrabFocusTransitionChanged();
    void x11FocusOutByGrab();
    void x11FocusInByUngrab();

private:
    void setX11GrabFocusTransition(bool transition);
    QPointer<QWindow> m_anchorWindow;
    bool m_dragging = false;
    bool m_pressing = false;
    bool m_x11GrabFocusTransition = false;
    bool m_x11KeyboardGrabbed = false;
};
DS_END_NAMESPACE
