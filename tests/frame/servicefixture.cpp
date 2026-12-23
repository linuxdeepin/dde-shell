// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "servicefixture.h"
#include "appletbridge.h"
#include "containment.h"
#include "pluginfactory.h"

ServiceFixture &serviceFixture()
{
    static ServiceFixture fixture;
    return fixture;
}

bool TestService::load()
{
    serviceFixture().events.append("load");
    setTargets(serviceFixture().initialTargets);
    return !serviceFixture().failLoad;
}

bool TestService::init()
{
    serviceFixture().events.append("init");
    return !serviceFixture().failInit;
}

void TestService::destroy()
{
    serviceFixture().events.append(rootObject() ? "destroyWithRoot" : "destroy");
}

void TestService::addTarget(const QString &id)
{
    ds::DAppletData target(pluginId());
    target.setId(id);
    auto updated = targets();
    updated.append(target);
    setTargets(updated);
}

void TestService::removeTarget(const QString &id)
{
    auto updated = targets();
    updated.removeIf([&id](const ds::DAppletData &target) {
        return target.id() == id;
    });
    setTargets(updated);
}

class TestApplet : public ds::DContainment
{
public:
    using DContainment::DContainment;
    bool init() override
    {
        serviceFixture().peerVisibleAtInit = ds::DAppletBridge("test.other").applet() != nullptr;
        return DContainment::init();
    }
};
D_APPLET_SERVICE(TestService, TestApplet)

#include "servicefixture.moc"
