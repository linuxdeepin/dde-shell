// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "dsglobal.h"

#include <QQuickItem>

DS_BEGIN_NAMESPACE

class DAppletService;

class DServiceItem : public QQuickItem
{
    Q_OBJECT
public:
    static DAppletService *qmlAttachedProperties(QObject *object);
};

DS_END_NAMESPACE

QML_DECLARE_TYPEINFO(DS_NAMESPACE::DServiceItem, QML_HAS_ATTACHED_PROPERTIES)
