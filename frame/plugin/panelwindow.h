// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "dsglobal.h"

#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <qqml.h>

DS_BEGIN_NAMESPACE

// Bind an existing Window or ApplicationWindow to the panel of its anchor.
// Window ownership and visibility stay with the applet.
class PanelWindow : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QQuickItem *anchorItem READ anchorItem WRITE setAnchorItem NOTIFY anchorItemChanged FINAL)
    Q_PROPERTY(int spacing READ spacing WRITE setSpacing NOTIFY spacingChanged FINAL)

public:
    static PanelWindow *qmlAttachedProperties(QObject *object);
    QQuickItem *anchorItem() const { return m_anchor; }
    void setAnchorItem(QQuickItem *item);
    int spacing() const { return m_spacing; }
    void setSpacing(int spacing);

Q_SIGNALS:
    void anchorItemChanged();
    void spacingChanged();

private:
    explicit PanelWindow(QQuickWindow *target);
    void trackAnchor();
    void schedule();
    void place();

    QQuickWindow *const m_target;
    QPointer<QQuickItem> m_anchor;
    QPointer<QQuickWindow> m_source;
    QList<QMetaObject::Connection> m_connections;
    QTimer m_update;
    int m_spacing = 0;
};

DS_END_NAMESPACE

QML_DECLARE_TYPEINFO(DS_NAMESPACE::PanelWindow, QML_HAS_ATTACHED_PROPERTIES)
