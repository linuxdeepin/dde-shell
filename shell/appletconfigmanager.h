// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "dsglobal.h"

#include <QMap>
#include <QObject>

namespace Dtk::Core {
class DConfig;
}

DS_BEGIN_NAMESPACE

class AppletConfigManager : public QObject
{
    Q_OBJECT
public:
    explicit AppletConfigManager(QObject *parent = nullptr);

    void ensureAppletConfigs();

Q_SIGNALS:
    void appletEnabledChanged(const QString &pluginId, bool enabled);

private:
    QMap<QString, Dtk::Core::DConfig *> m_appletConfigs;
};

DS_END_NAMESPACE
