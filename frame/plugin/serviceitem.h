// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletservice.h"

#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>

DS_BEGIN_NAMESPACE

class DServiceItem : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(DAppletService *service MEMBER m_service REQUIRED FINAL)
public:
    static DAppletService *qmlAttachedProperties(QObject *object)
    {
        for (auto context = qmlContext(object); context; context = context->parentContext()) {
            if (auto item = qobject_cast<DServiceItem *>(context->contextObject()))
                return item->m_service;
        }
        return nullptr;
    }

private:
    DAppletService *m_service = nullptr;
};

DS_END_NAMESPACE

QML_DECLARE_TYPEINFO(DS_NAMESPACE::DServiceItem, QML_HAS_ATTACHED_PROPERTIES)
