// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletdata.h"

#include <QMap>

DS_BEGIN_NAMESPACE

class DAppletLoader;
class DContainment;

class DAppletManager : public QObject
{
    Q_OBJECT
public:
    DAppletManager(DContainment *rootContainment, const QList<DAppletData> &appletConfigs);
    DAppletLoader *loader(const QString &pluginId) const;
    void start();
    void destroy();
    void setEnabled(const QString &pluginId, bool enabled);

private:
    QMap<QString, DAppletLoader *> m_loaders;
};

DS_END_NAMESPACE
