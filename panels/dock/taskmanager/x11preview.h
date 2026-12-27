// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

#include <DBlurEffectWidget>
#include <DGuiApplicationHelper>
#include <DIconButton>
#include <DLabel>
#include <DToolButton>
#include <QListView>
#include <QPointer>
#include <QVBoxLayout>
#include <QWidget>
#include <QWindow>

DWIDGET_USE_NAMESPACE

class QVariantAnimation;

namespace dock {
class X11WindowMonitor;
class DockItemWindowModel;
class AppItemWindowDeletegate;
class PreviewsListView;

class DIconButtonHoverFilter : public QObject
{
    Q_OBJECT public:
    explicit DIconButtonHoverFilter(QObject* parent = nullptr) : QObject(parent)
    {
    }

    void setButtonColor(QObject* watched, QColor color)
    {
        DIconButton* button = qobject_cast<DIconButton*>(watched);
        if (button) {
            QPalette pt = button->palette();
            pt.setColor(QPalette::Button, color);
            button->setPalette(pt);
        }
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::HoverEnter) {
            // 处理 HoverEnter 事件
            QColor color = DGuiApplicationHelper::instance()->themeType() == DGuiApplicationHelper::DarkType ? Qt::white : Qt::black;
            color.setAlphaF(0.1);
            setButtonColor(watched, color);
        } else if (event->type() == QEvent::HoverLeave || event->type() == QEvent::Show) {
            // 处理 HoverLeave 和 show事件
            setButtonColor(watched, Qt::transparent);
        }
        return QObject::eventFilter(watched, event);
    }
};


class X11WindowPreviewContainer: public DBlurEffectWidget
{
    Q_OBJECT

public:
    explicit X11WindowPreviewContainer(X11WindowMonitor* monitor, QWidget *parent = nullptr);

    void
    showPreviewWithModel(QAbstractItemModel *sourceModel, const QPointer<QWindow> &window, int32_t previewXoffset, int32_t previewYoffset, uint32_t direction);

    void hidePreView();
    qreal previewDevicePixelRatio() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    inline void updatePreviewTitle(const QString& title);
    inline void initUI();
    inline void updateSize(int windowCount = -1);
    void setPreviewFrame(const QRect &frame);
    void setUseFixedSurface(bool enabled);
    void updatePreviewIconFromString(const QString &stringData);

public Q_SLOTS:
    void updatePosition();

private Q_SLOTS:
    void updateOrientation();
    void callHide();

private:
    bool m_isPreviewEntered;
    int32_t m_isDockPreviewCount;

    QPointer<X11WindowMonitor> m_monitor;
    QPointer<QAbstractItemModel> m_sourceModel; // may be destroyed while a layout pass is pending
    PreviewsListView* m_view;
    QWidget *m_contentWidget;
    QWidget *m_titleWidget;
    QVariantAnimation *m_geometryAnimation;
    QSize m_targetSize;
    QRect m_previewFrame;
    QRect m_paintedFrame; // last frame painted, in widget coordinates
    QRect m_startFrame;
    QRect m_targetFrame;
    bool m_useFixedSurface = false;

    QLabel* m_previewIcon;
    DLabel* m_previewTitle;
    DIconButton* m_closeAllButton;

    QTimer* m_hideTimer;
    QTimer* m_layoutTimer;
    QTimer* m_previewDelayTimer;
    uint32_t m_pendingPreviewWinId;

    int32_t m_previewXoffset;
    int32_t m_previewYoffset;
    uint32_t m_direction;

    QPointer<QWindow> m_baseWindow;

    QString m_previewTitleStr;
};

}
