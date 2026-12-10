// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "dsglobal.h"
#include "dlayershellwindow.h"

#include <QObject>
#include <QPointer>
#include <QScreen>
#include <QString>
#include <QWindow>
#include <QTimer>

#include <xcb/xcb.h>
#include <xcb/xproto.h>

class xcb_connection_t;
DS_BEGIN_NAMESPACE
class LayerShellEmulation : public QObject
{
    Q_OBJECT
public:
    explicit LayerShellEmulation(QWindow* window, QObject* parent = nullptr);

private slots:
    void onLayerChanged();
    // margins or anchor changed
    void onPositionChanged();
    void onExclusionZoneChanged();
    void onScopeChanged();
    void onInputRegionChanged();
    // void onKeyboardInteractivityChanged();

private:
    // 背景层使用锁存输出，其他层兼容 QWindow::screen() 的动态选屏。
    QScreen *targetScreen() const;

    QWindow* m_window;
    DLayerShellWindow* m_dlayerShellWindow;
    // 背景层的期望绑定；QScreen 删除后通过名称识别重新加入的同一输出。
    QPointer<QScreen> m_screen;
    QString m_screenName;
    // 期望输出暂时不可用时使用，不覆盖期望绑定。
    QPointer<QScreen> m_fallbackScreen;
    QTimer m_exclusionZoneChangedTimer;
};
DS_END_NAMESPACE
