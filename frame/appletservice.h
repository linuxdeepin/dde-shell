// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletdata.h"
#include <DObject>

DS_BEGIN_NAMESPACE

class DAppletServicePrivate;

// One service per plugin, independent of the number of parent containments.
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
    virtual bool load();
    virtual bool init();
    virtual void destroy();
    virtual QList<DAppletData> targets() const;

Q_SIGNALS:
    void rootObjectChanged();
    void targetsChanged();

private:
    friend class DPluginLoader;
    void setPluginId(const QString &id);
    void setRootObject(QObject *root);
};

DS_END_NAMESPACE
