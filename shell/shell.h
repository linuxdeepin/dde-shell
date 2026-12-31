// SPDX-FileCopyrightText: 2024-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "dsglobal.h"

#include <QObject>
#include <QSet>
#include <QTimer>

class QDBusMessage;

DS_BEGIN_NAMESPACE

class Shell : public QObject
{
    Q_OBJECT
public:
    explicit Shell(QObject *parent = nullptr);
    static bool hasGlenflyGpu();
    static bool hasPhytiumD3000MGpu();
    void installDtkInterceptor();
    void disableQmlCache();
    void setFlickableWheelDeceleration(const int &value);
    void dconfigsMigrate();
    bool registerDBusService(const QString &serviceName);

private Q_SLOTS:
    void onPanelVisibleChanged(bool visible, const QDBusMessage &message);

private:
    bool dconfigMigrate(const QString &newConf, const QString &oldConf);

    QTimer m_trimTimer;
    QSet<QString> m_visiblePanels;
};

DS_END_NAMESPACE
