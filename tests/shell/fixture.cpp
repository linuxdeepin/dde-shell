// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "containment.h"
#include "pluginfactory.h"
#include <QThread>

class Fixture : public ds::DContainment
{
public:
    explicit Fixture(QObject *parent)
        : DContainment(parent)
    {
    }

    bool init() override
    {
        setProperty("calls", property("calls").toInt() + 1);
        setProperty("onOwnerThread", QThread::currentThread() == thread());
        return !appletData().value("fail").toBool();
    }
};

D_APPLET_CLASS(Fixture)
#include "fixture.moc"
