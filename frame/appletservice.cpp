// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletservice.h"
#include <QQmlEngine>

#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <dobject_p.h>

DS_BEGIN_NAMESPACE
DCORE_USE_NAMESPACE

class DAppletServicePrivate : public DObjectPrivate
{
public:
    explicit DAppletServicePrivate(DAppletService *service)
        : DObjectPrivate(service) {}
    QString id;
    QPointer<QObject> root;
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

QObject *DAppletService::rootObject() const
{
    D_DC(DAppletService);
    return d->root;
}

bool DAppletService::createRootObject(QQmlEngine *engine, const QString &path)
{
    D_D(DAppletService);
    // Services are published only after their QML entry is ready. No
    // per-panel Applet or Panel context is inherited by this component.
    QQmlComponent component(engine, QUrl::fromLocalFile(path), QQmlComponent::PreferSynchronous);
    auto context = new QQmlContext(engine->rootContext(), this);
    context->setContextProperty(QStringLiteral("appletService"), this);
    if (!component.isReady() || !(d->root = component.beginCreate(context))) {
        qWarning() << "Could not create service QML" << path << component.errors();
        return false;
    }
    QQmlEngine::setObjectOwnership(d->root, QQmlEngine::CppOwnership);
    d->root->setParent(this);
    component.completeCreate();
    if (!d->root || component.isError()) {
        qWarning() << "Could not complete service QML" << path << component.errors();
        return false;
    }
    Q_EMIT rootObjectChanged();
    return true;
}

void DAppletService::destroyRootObject()
{
    D_D(DAppletService);
    if (d->root) {
        delete d->root.data();
        Q_EMIT rootObjectChanged();
    }
}

bool DAppletService::load() { return true; }
bool DAppletService::init() { return true; }
void DAppletService::destroy() {}

QList<DAppletData> DAppletService::targets() const
{
    return {DAppletData(pluginId())};
}

DS_END_NAMESPACE
