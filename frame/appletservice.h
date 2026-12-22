// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletdata.h"
#include <DObject>

DS_BEGIN_NAMESPACE

class DAppletServicePrivate;

/**
 * Shared by all instances of a plugin in one host, even across periods
 * without applets. The host sets pluginId and parentService before load().
 * ServiceUrl is instantiated after init(). destroy() runs after the QML
 * root is gone, including on failure to load or initialize the service.
 */
class DS_SHARE DAppletService : public QObject, public DTK_CORE_NAMESPACE::DObject
{
    Q_OBJECT
    Q_PROPERTY(DAppletService *parentService READ parentService CONSTANT FINAL)
    Q_PROPERTY(QString pluginId READ pluginId CONSTANT FINAL)
    Q_PROPERTY(QObject *rootObject READ rootObject NOTIFY rootObjectChanged FINAL)
    D_DECLARE_PRIVATE(DAppletService)
public:
    explicit DAppletService(QObject *parent = nullptr);
    ~DAppletService() override;
    DAppletService *parentService() const;
    QString pluginId() const;
    QObject *rootObject() const;
    void setRootObject(QObject *root);
    virtual bool load();
    virtual bool init();
    virtual void destroy();

    // An empty list removes all instances. Multiple targets need distinct IDs.
    QList<DAppletData> targets() const;
    void setTargets(const QList<DAppletData> &targets);

Q_SIGNALS:
    void rootObjectChanged();
    void targetsChanged();

private:
    friend class DAppletLoader;
    friend class DPluginLoader;
    bool createRootObject(const QUrl &url);
    void setPluginId(const QString &id);
    void setParentService(DAppletService *parentService);
};

DS_END_NAMESPACE
