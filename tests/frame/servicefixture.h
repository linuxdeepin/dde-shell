// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletservice.h"

#include <QStringList>

struct ServiceFixture {
    QStringList events;
    QList<ds::DAppletData> initialTargets;
    bool peerVisibleAtInit = false;
    bool failLoad = false;
    bool failInit = false;
};

ServiceFixture &serviceFixture();

class TestService : public ds::DAppletService
{
    Q_OBJECT
public:
    using DAppletService::DAppletService;

    bool load() override;
    bool init() override;
    void destroy() override;
    void addTarget(const QString &id);
    void removeTarget(const QString &id);
};
