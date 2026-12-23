// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "serviceitem.h"
#include "applet.h"
#include "appletitem.h"

#include <QQmlContext>
#include <QQmlEngine>

DS_BEGIN_NAMESPACE

DAppletService *DServiceItem::qmlAttachedProperties(QObject *object)
{
    if (auto applet = DAppletItem::qmlAttachedProperties(object))
        return applet->service();

    auto context = qmlContext(object);
    if (!context || !context->isValid())
        return nullptr;
    return context->contextProperty("_ds_service").value<DAppletService *>();
}

DS_END_NAMESPACE
