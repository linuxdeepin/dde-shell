// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletservice.h"
#include "qmlengine.h"

#include <QLoggingCategory>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <dobject_p.h>

#include <algorithm>
#include <optional>

DS_BEGIN_NAMESPACE
DCORE_USE_NAMESPACE

Q_DECLARE_LOGGING_CATEGORY(dsLog)

class DAppletServicePrivate : public DObjectPrivate
{
public:
    explicit DAppletServicePrivate(DAppletService *service)
        : DObjectPrivate(service)
    {
    }
    QString id;
    QPointer<DAppletService> parentService;
    QPointer<QObject> root;
    std::optional<QList<DAppletData>> targets;
    D_DECLARE_PUBLIC(DAppletService)
};

DAppletService::DAppletService(QObject *parent)
    : QObject(parent)
    , DObject(*new DAppletServicePrivate(this))
{
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
}

DAppletService::~DAppletService() = default;

void DAppletService::setPluginId(const QString &id)
{
    D_D(DAppletService);
    d->id = id;
}

void DAppletService::setParentService(DAppletService *parentService)
{
    D_D(DAppletService);
    d->parentService = parentService;
}

DAppletService *DAppletService::parentService() const
{
    D_DC(DAppletService);
    return d->parentService;
}

QString DAppletService::pluginId() const
{
    D_DC(DAppletService);
    return d->id;
}

QObject *DAppletService::rootObject() const
{
    D_DC(DAppletService);
    return d->root;
}

void DAppletService::setRootObject(QObject *root)
{
    D_D(DAppletService);
    if (d->root == root)
        return;
    delete d->root.data();
    d->root = root;
    if (root)
        root->setParent(this);
    Q_EMIT rootObjectChanged();
}

bool DAppletService::createRootObject(const QUrl &url)
{
    if (url.isEmpty())
        return true;

    auto engine = DQmlEngine().engine();
    auto context = new QQmlContext(engine, this);
    context->setContextProperty("_ds_service", this);
    QQmlComponent component(engine, url, QQmlComponent::PreferSynchronous);
    auto root = component.isReady() ? component.create(context) : nullptr;
    if (!root) {
        qCWarning(dsLog) << "Service root creation failed:" << url << component.errorString();
        return false;
    }
    setRootObject(root);
    return true;
}

bool DAppletService::load()
{
    return true;
}
bool DAppletService::init()
{
    return true;
}
void DAppletService::destroy()
{
}

QList<DAppletData> DAppletService::targets() const
{
    D_DC(DAppletService);
    if (d->targets)
        return *d->targets;
    return {DAppletData(d->id)};
}

void DAppletService::setTargets(const QList<DAppletData> &targets)
{
    D_D(DAppletService);
    const auto current = this->targets();
    // DAppletData::operator== only compares instance IDs.
    const auto sameConfig = [](const DAppletData &a, const DAppletData &b) {
        return a.toMap() == b.toMap();
    };
    if (std::equal(current.cbegin(), current.cend(), targets.cbegin(), targets.cend(), sameConfig))
        return;
    d->targets = targets;
    Q_EMIT targetsChanged();
}

DS_END_NAMESPACE
