// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "serviceitem.h"
#include "appletservice.h"

#include <QQmlContext>
#include <QQmlEngine>

DS_BEGIN_NAMESPACE

DAppletService *DServiceItem::qmlAttachedProperties(QObject *object)
{
    auto context = qmlContext(object);
    if (!context || !context->isValid())
        return nullptr;
    return context->contextProperty("_ds_service").value<DAppletService *>();
}

DS_END_NAMESPACE
