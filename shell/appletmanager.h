// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletdata.h"

#include <DObject>
#include <QObject>

DS_BEGIN_NAMESPACE

class DApplet;
class DContainment;
class DAppletManagerPrivate;
class DAppletManager : public QObject, public DTK_CORE_NAMESPACE::DObject
{
    Q_OBJECT
    D_DECLARE_PRIVATE(DAppletManager)
public:
    explicit DAppletManager(DContainment *root, QObject *parent = nullptr);
    ~DAppletManager() override;

    static QList<DApplet *> reconcile(DContainment *parent, const DAppletData &declaration);

    // Compose the requested root plugins, then track their changing targets.
    void compose(const QList<DAppletData> &declarations);

Q_SIGNALS:
    void failed(const QString &pluginId);
};

DS_END_NAMESPACE
