// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "containment_p.h"
#include "panel.h"
#include "qmlengine.h"

#include <QPointer>
#include <dobject_p.h>

DS_BEGIN_NAMESPACE
/**
 * @brief 插件项
 */
class DPanelPrivate : public DContainmentPrivate
{
public:
    explicit DPanelPrivate(DPanel *qq)
        : DContainmentPrivate(qq)
    {

    }

    void initDciSearchPaths();
    QQuickWindow *createWindow(const QUrl &url, const QString &name) const;

    mutable QPointer<QQuickWindow> m_popupWindow;
    mutable QPointer<QQuickWindow> m_toolTipWindow;
    mutable QPointer<QQuickWindow> m_menuWindow;

    D_DECLARE_PUBLIC(DPanel)
};

DS_END_NAMESPACE

