// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletservice.h"
#include <dobject_p.h>

DS_BEGIN_NAMESPACE
DCORE_USE_NAMESPACE

class DAppletServicePrivate : public DObjectPrivate
{
public:
    explicit DAppletServicePrivate(DAppletService *service)
        : DObjectPrivate(service) {}
    QString id;
    D_DECLARE_PUBLIC(DAppletService)
};

DAppletService::DAppletService(QObject *parent)
    : QObject(parent), DObject(*new DAppletServicePrivate(this))
{
}

DAppletService::~DAppletService() = default;

void DAppletService::setPluginId(const QString &id)
{
    D_D(DAppletService);
    d->id = id;
}

QString DAppletService::pluginId() const
{
    D_DC(DAppletService);
    return d->id;
}

bool DAppletService::load() { return true; }
bool DAppletService::init() { return true; }
void DAppletService::destroy() {}

QList<DAppletData> DAppletService::targets() const
{
    return {DAppletData(pluginId())};
}

DS_END_NAMESPACE
