// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "applet.h"
#include "dsglobal.h"
#include "treelandcompositoraction.h"

namespace dock {

class ShowDesktopService : public DS_NAMESPACE::DAppletService
{
    Q_OBJECT
public:
    using DAppletService::DAppletService;
    bool init() override;
    void toggle();

private:
    TreelandCompositorAction *m_compositorAction = nullptr;
};

class ShowDesktop : public DS_NAMESPACE::DApplet
{
    Q_OBJECT
    Q_PROPERTY(bool visible READ visible WRITE setVisible NOTIFY visibleChanged)
    
public:
    explicit ShowDesktop(QObject *parent = nullptr);
    virtual bool init() override;
    virtual bool load() override;

    Q_INVOKABLE void toggleShowDesktop();
    Q_INVOKABLE bool checkNeedShowDesktop();
    
    bool visible() const;
    void setVisible(bool visible);

Q_SIGNALS:
    void visibleChanged();

private slots:
    void onEnableShowDesktopChanged();

private:
    bool m_visible;
};

}
