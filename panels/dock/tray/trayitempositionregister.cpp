// SPDX-FileCopyrightText: 2024 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "trayitempositionregister.h"

#include "trayitempositionmanager.h"

namespace docktray {

TrayItemPositionRegisterAttachedType::TrayItemPositionRegisterAttachedType(QObject *parent)
    : QObject(parent)
{
    // register / update visual position
    connect(this, &TrayItemPositionRegisterAttachedType::visualIndexChanged,
            this, [this](){
                registerVisualSize();
                emit visualPositionChanged();
            });
    connect(this, &TrayItemPositionRegisterAttachedType::visualSizeChanged,
            this, [this](){
                registerVisualSize();
                emit visualPositionChanged();
            });
}

void TrayItemPositionRegisterAttachedType::setManager(TrayItemPositionManager *manager)
{
    if (m_manager == manager)
        return;
    if (m_manager)
        disconnect(m_manager, nullptr, this, nullptr);
    m_manager = manager;
    Q_EMIT managerChanged();
    if (!manager)
        return;
    registerVisualSize();
    Q_EMIT visualPositionChanged();
    connect(manager, &TrayItemPositionManager::orientationChanged,
            this, &TrayItemPositionRegisterAttachedType::visualPositionChanged);
    connect(manager, &TrayItemPositionManager::dockHeightChanged,
            this, &TrayItemPositionRegisterAttachedType::visualPositionChanged);
    connect(manager, &TrayItemPositionManager::visualItemCountChanged,
            this, &TrayItemPositionRegisterAttachedType::visualPositionChanged);
    connect(manager, &TrayItemPositionManager::visualItemSizeChanged,
            this, &TrayItemPositionRegisterAttachedType::visualPositionChanged);
}

QPoint TrayItemPositionRegisterAttachedType::visualPosition() const
{
    if (!m_manager || m_visualIndex < 0)
        return {};
    auto &pm = *m_manager;
    if (pm.orientation() == Qt::Horizontal) {
        int width = m_visualIndex == 0 ? 0 : pm.visualSize(m_visualIndex - 1).width();
        return QPoint(width, (pm.dockHeight() - m_visualSize.height()) / 2);
    } else {
        int height = m_visualIndex == 0 ? 0 : pm.visualSize(m_visualIndex - 1).height();
        return QPoint((pm.dockHeight() - m_visualSize.width()) / 2, height);
    }
}

void TrayItemPositionRegisterAttachedType::registerVisualSize()
{
    if (!m_manager || m_visualIndex < 0 || m_visualSize.isEmpty()) return;
    m_manager->registerVisualItemSize(m_visualIndex, m_visualSize);
}

}
