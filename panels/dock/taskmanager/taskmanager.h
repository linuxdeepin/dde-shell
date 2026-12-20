// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "abstracttaskmanagerinterface.h"
#include "abstractwindow.h"
#include "containment.h"
#include "appletservice.h"
#include "dockcombinemodel.h"
#include "dockglobalelementmodel.h"
#include "dockitemmodel.h"
#include "hoverpreviewproxymodel.h"
#include "foldermenuregistry.h"

#include <QPointer>
#include <QSortFilterProxyModel>

namespace dock {
class AppItem;
class AbstractWindowMonitor;
class TaskPanel;
class TaskManager;
class TaskManagerService : public ds::DAppletService
{
    Q_OBJECT
    Q_PROPERTY(bool windowSplit READ windowSplit NOTIFY windowSplitChanged)
    Q_PROPERTY(bool allowForceQuit READ allowForceQuit NOTIFY allowedForceQuitChanged)
public:
    explicit TaskManagerService(QObject *parent);
    ~TaskManagerService() override;
    bool load() override;
    void destroy() override;
    bool windowSplit() const;
    bool allowForceQuit() const;

Q_SIGNALS:
    void windowSplitChanged();
    void allowedForceQuitChanged();
    void outputsChanged();

private Q_SLOTS:
    void handleWindowAdded(QPointer<AbstractWindow> window);
    void modifyOpacityChanged();

private:
    friend class TaskManager;
    bool ensureModels();
    QScopedPointer<AbstractWindowMonitor> m_windowMonitor;
    DockCombineModel *m_activeAppModel = nullptr;
    DockGlobalElementModel *m_dockGlobalElementModel = nullptr;
    QPointer<TaskManager> m_previewOwner;
    QHash<QString, QStringList> m_sessionOrders;
    bool m_registered = false;
};

class TaskManager : public DS_NAMESPACE::DContainment, public AbstractTaskManagerInterface
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *dataModel READ dataModel NOTIFY dataModelChanged)

    Q_PROPERTY(bool windowSplit READ windowSplit NOTIFY windowSplitChanged)
    Q_PROPERTY(bool windowFullscreen READ windowFullscreen NOTIFY windowFullscreenChanged)
    Q_PROPERTY(bool allowForceQuit READ allowForceQuit NOTIFY allowedForceQuitChanged)
    Q_PROPERTY(bool showAttentionAnimation READ showAttentionAnimation NOTIFY showAttentionAnimationChanged)
    Q_PROPERTY(bool fashionMode READ fashionMode NOTIFY fashionModeChanged)

public:
    enum Roles {
        // abstract window
        WinIdRole = Qt::UserRole + 1,
        PidRole,
        IdentityRole,
        WinIconRole,
        WinTitleRole,
        ActiveRole,
        ShouldSkipRole,
        AttentionRole,

        // item
        ItemIdRole,
        MenusRole,
        WindowsRole,
        ApplicationFolderContentsRole,
        FolderTypeRole,
        FolderPresentationRole,

        // from dde-apps
        DesktopIdRole = 0x1000,
        NameRole,
        IconNameRole,
        StartUpWMClassRole,
        NoDisplayRole,
        ActionsRole,
        DDECategoryRole,
        InstalledTimeRole,
        LastLaunchedTimeRole,
        LaunchedTimesRole,
        DockedRole,
        OnDesktopRole,
        AutoStartRole,
        AppTypeRole,
        XLingLongRole,
        IdRole,
        XCreatedByRole,
        ExecsRole,
        CategoriesRole,
        DesktopSourcePathRole,
    };
    Q_ENUM(Roles)

    explicit TaskManager(QObject* parent = nullptr);

    DockItemModel *dataModel() const;
    HoverPreviewProxyModel *hoverPreviewModel() const;

    virtual bool init() override;
    virtual bool load() override;

    bool windowSplit();
    bool windowFullscreen();
    bool allowForceQuit();
    bool showAttentionAnimation();
    // Synced from QML (Panel.fashionMode); the window split is not applied in fashion mode.
    Q_INVOKABLE void setFashionMode(bool fashionMode);
    bool fashionMode();

    Q_INVOKABLE void requestActivate(const QModelIndex &index) const override;
    Q_INVOKABLE void requestNewInstance(const QModelIndex &index, const QString &action = QString()) const override;

    Q_INVOKABLE void requestOpenUrls(const QModelIndex &index, const QList<QUrl> &urls) const override;
    Q_INVOKABLE void requestClose(const QModelIndex &index, bool force = false) const override;
    Q_INVOKABLE void requestUpdateWindowIconGeometry(const QModelIndex &index, const QRect &geometry, QObject *delegate = nullptr) const override;
    Q_INVOKABLE void
    requestPreview(const QModelIndex &index, int32_t previewXoffset, int32_t previewYoffset);
    Q_INVOKABLE void requestWindowsView(const QModelIndexList &indexes) const override;

    Q_INVOKABLE QString desktopIdToAppId(const QString& desktopId);
    Q_INVOKABLE bool requestDockByDesktopId(const QString& desktopID);
    Q_INVOKABLE bool requestUndockByDesktopId(const QString& desktopID);
    Q_INVOKABLE bool RequestDock(QString appID);
    Q_INVOKABLE bool IsDocked(QString appID);
    Q_INVOKABLE bool RequestUndock(QString appID);

    Q_INVOKABLE void dropFilesOnItem(const QString &itemId, const QStringList &urls);
    Q_INVOKABLE void hideItemPreview();

    Q_INVOKABLE void activateWindow(uint32_t windowID);
    Q_INVOKABLE QStringList sessionOrder() const;
    Q_INVOKABLE void saveSessionOrder(const QStringList &keys);
    Q_INVOKABLE void saveDockElementsOrder(const QStringList &appIds);
    Q_INVOKABLE void moveItem(int from, int to);
    Q_INVOKABLE QString getTrashTipText();

    // A folder-source plugin can append actions without changing the dock UI.
    Q_INVOKABLE bool registerFolderMenuProvider(const QString &folderType, QObject *provider);
    Q_INVOKABLE void unregisterFolderMenuProvider(const QString &folderType, QObject *provider);
    Q_INVOKABLE QVariantList folderMenuItems(const QString &folderType, const QString &folderId, const QString &folderName) const;
    Q_INVOKABLE bool triggerFolderMenuAction(const QString &folderType, const QString &folderId, const QString &actionId) const;
    Q_INVOKABLE QObject *folderApplicationBackend() const;
    Q_INVOKABLE void launchFolderApplication(const QString &id) const;
    Q_INVOKABLE bool isTrashEmpty() const;
Q_SIGNALS:
    void dataModelChanged();
    void windowSplitChanged();
    void windowFullscreenChanged(bool);
    void allowedForceQuitChanged();
    void showAttentionAnimationChanged();
    void fashionModeChanged();

private:
    QString sessionOrderKey() const;
    Q_SLOT void refreshFullscreen();
    FolderMenuRegistry m_folderMenuRegistry;
    AbstractWindowMonitor *m_windowMonitor = nullptr;
    TaskPanel *m_taskPanel = nullptr;
    QSortFilterProxyModel *m_projection = nullptr;
    bool m_windowFullscreen;
    DockGlobalElementModel *m_dockGlobalElementModel = nullptr;
    DockItemModel *m_itemModel = nullptr;
    HoverPreviewProxyModel *m_hoverPreviewModel = nullptr;
    int queryTrashCount() const;
};

}

