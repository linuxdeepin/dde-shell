// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "applet.h"
#include "pluginfactory.h"

class TestService : public ds::DAppletService
{
public:
    using DAppletService::DAppletService;
    QList<ds::DAppletData> targets() const override
    {
        QList<ds::DAppletData> result;
        const auto ids = property("ids").toStringList();
        for (const auto &id : ids)
            result.append(ds::DAppletData(QVariantMap{{"PluginId", pluginId()}, {"Id", id}}));
        return result;
    }
};

using TestApplet = ds::DApplet;
D_APPLET_SERVICE(TestService, TestApplet)

#include "multitargetfixture.moc"
