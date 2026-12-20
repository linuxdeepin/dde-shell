// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "abstracttaskmanagerinterface.h"
#include "appitem.h"

#include "abstractwindow.h"
#include "abstractwindowmonitor.h"
#include "desktopfileamparser.h"
#include "desktopfileparserfactory.h"
#include "dockcombinemodel.h"
#include "dockglobalelementmodel.h"
#include "dsglobal.h"
#include "foldercontent.h"
#include "globals.h"
#include "hoverpreviewproxymodel.h"
#include "itemmodel.h"
#include "pluginfactory.h"
#include "taskmanager.h"
#include "taskmanageradaptor.h"
#include "taskoverflowcontroller.h"
#include "taskmanagersettings.h"
#include "textcalculator.h"
#include "treelandwindowmonitor.h"

#ifdef HAVE_DDE_API_EVENTLOGGER
#include <dde-api/eventlogger.hpp>
#endif

#include <QGuiApplication>
#include <QTimer>
#include <QProcess>
#include <QStandardPaths>
#include <QStringLiteral>
#include <QUrl>
#include <QtQml/QtQml>

#include <appletbridge.h>
#include <appletservice.h>
#include <DSGApplication>

#ifdef BUILD_WITH_X11
#include "x11windowmonitor.h"
#include "x11utils.h"
#endif

Q_LOGGING_CATEGORY(taskManagerLog, "org.deepin.dde.shell.dock.taskmanager", QtDebugMsg)

#define Settings TaskManagerSettings::instance()

#define DESKTOPFILEFACTORY DesktopfileParserFactory<    \
                            DesktopFileAMParser,        \
                            DesktopfileAbstractParser   \
                        >

namespace dock {

// 通过AM(Application Manager)匹配应用程序的辅助函数
static QString getDesktopIdByPid(const QStringList &identifies)
{
    if (identifies.isEmpty())
        return {};

    pid_t windowPid = identifies.last().toInt();
    if (windowPid <= 0)
        return {};

    auto appId = DSGApplication::getId(windowPid);
    if (appId.isEmpty()) {
        qCDebug(taskManagerLog) << "appId is empty, AM failed to identify window with pid:" << windowPid;
        return {};
    }

    return QString::fromUtf8(appId);
}

// 尝试通过 AM(Application Manager) 匹配应用程序
static QModelIndex tryMatchByApplicationManager(const QStringList &identifies,
                                                  QAbstractItemModel *model,
                                                  const QHash<int, QByteArray> &roleNames)
{
    Q_ASSERT(model);

    if (!Settings->cgroupsBasedGrouping()) {
        return QModelIndex();
    }

    auto desktopId = getDesktopIdByPid(identifies);
    if (desktopId.isEmpty() || Settings->cgroupsBasedGroupingSkipIds().contains(desktopId)) {
        return QModelIndex();
    }

    // 先在 model 中查找 desktopId 对应的 item
    auto res = model->match(model->index(0, 0), roleNames.key(MODEL_DESKTOPID),
                           desktopId, 1, Qt::MatchFixedString | Qt::MatchWrap).value(0);

    if (!res.isValid()) {
        return QModelIndex();
    }

    // 检查应用的 Categories 是否在跳过列表中
    auto skipCategories = Settings->cgroupsBasedGroupingSkipCategories();
    if (!skipCategories.isEmpty()) {
        QStringList categories = res.data(TaskManager::CategoriesRole).toStringList();
        if (!categories.isEmpty()) {
            // 检查是否有任何 skipCategory 在应用的 categories 中
            for (const QString &skipCategory : skipCategories) {
                if (categories.contains(skipCategory)) {
                    qCDebug(taskManagerLog) << "Skipping cgroups grouping for" << desktopId
                                           << "due to category:" << skipCategory;
                    return QModelIndex();
                }
            }
        }
    }

    qCDebug(taskManagerLog) << "matched by AM desktop ID:" << desktopId << res;
    return res;
}

class BoolFilterModel : public QSortFilterProxyModel, public AbstractTaskManagerInterface
{
    Q_OBJECT
public:
    explicit BoolFilterModel(QAbstractItemModel *sourceModel, int role, QObject *parent = nullptr)
        : QSortFilterProxyModel(parent)
        , AbstractTaskManagerInterface(this)
        , m_role(role)
    {
        setSourceModel(sourceModel);
        setDynamicSortFilter(false);
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        if (sourceRow >= sourceModel()->rowCount())
            return false;

        QModelIndex index = sourceModel()->index(sourceRow, 0, sourceParent);
        return !sourceModel()->data(index, m_role).toBool();
    }

private:
    int m_role;
};

// Keep the action forwarding chain intact. Grouping and preview both consume
// this projection, so a split item cannot expose windows from another output.
class ScreenFilterModel : public QSortFilterProxyModel, public AbstractTaskManagerInterface
{
    Q_OBJECT
public:
    ScreenFilterModel(QAbstractItemModel *model, AbstractWindowMonitor *monitor, QObject *panel, QObject *parent)
        : QSortFilterProxyModel(parent), AbstractTaskManagerInterface(this), m_monitor(monitor), m_panel(panel)
    {
        setSourceModel(model);
        connect(panel, SIGNAL(policyChanged()), this, SLOT(refresh()));
        connect(Settings, &TaskManagerSettings::windowSplitChanged, this, &ScreenFilterModel::refresh);
        // Adding/removing the last local window changes other rows of the same app.
        connect(model, &QAbstractItemModel::rowsInserted, this, &ScreenFilterModel::scheduleRefresh);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &ScreenFilterModel::scheduleRefresh);
        connect(model, &QAbstractItemModel::dataChanged, this, &ScreenFilterModel::scheduleRefresh);
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (placeholder(mapToSource(index))) {
            switch (role) {
            case TaskManager::WindowsRole: return QStringList();
            case TaskManager::WinIdRole:
            case TaskManager::WinTitleRole:
            case TaskManager::WinIconRole: return {};
            case TaskManager::AttentionRole:
            case TaskManager::ActiveRole: return false;
            }
        }
        return QSortFilterProxyModel::data(index, role);
    }

    void requestActivate(const QModelIndex &index) const override
    {
        if (placeholder(mapToSource(index)))
            requestNewInstance(index, {});
        else
            AbstractTaskManagerInterface::requestActivate(index);
    }

    void requestClose(const QModelIndex &index, bool force) const override
    {
        if (!placeholder(mapToSource(index)))
            AbstractTaskManagerInterface::requestClose(index, force);
    }

    void requestUpdateWindowIconGeometry(const QModelIndex &index, const QRect &rect, QObject *delegate) const override
    {
        auto screen = m_panel->property("dockScreen").value<QScreen *>();
        auto window = m_monitor->getWindowByWindowId(index.data(TaskManager::WinIdRole).toUInt());
        if (window && (!m_panel->property("multiple").toBool() || window->ownerScreen() == screen))
            AbstractTaskManagerInterface::requestUpdateWindowIconGeometry(index, rect, delegate);
    }

public Q_SLOTS:
    void scheduleRefresh()
    {
        if (m_pending || !m_panel->property("appDisplayScope").toInt())
            return;
        m_pending = true;
        QTimer::singleShot(0, this, &ScreenFilterModel::refresh);
    }

    void refresh()
    {
        m_pending = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        endFilterChange(Direction::Rows);
#else
        invalidateRowsFilter();
#endif
        if (rowCount())
            Q_EMIT dataChanged(index(0, 0), index(rowCount() - 1, 0));
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const auto scope = m_panel->property("appDisplayScope").toInt();
        const bool primary = m_panel->property("primary").toBool();
        if (!scope || (primary && scope == 1))
            return true;

        auto source = sourceModel()->index(row, 0, parent);
        if (local(source))
            return true;
        const bool pinned = primary && source.data(TaskManager::DockedRole).toBool();
        const bool combined = scope == 1 && !Settings->isWindowSplit();
        if (!pinned && !combined)
            return false;

        const auto id = source.data(TaskManager::DesktopIdRole).toString();
        if (id.isEmpty())
            return pinned;
        bool first = true;
        for (int i = 0; i < sourceModel()->rowCount(); ++i) {
            const auto other = sourceModel()->index(i, 0);
            if (other.data(TaskManager::DesktopIdRole).toString() != id)
                continue;
            if (local(other))
                return combined;
            if (i < row)
                first = false;
        }
        return pinned && first;
    }

private:
    bool local(const QModelIndex &index) const
    {
        auto window = m_monitor->getWindowByWindowId(index.data(TaskManager::WinIdRole).toUInt());
        return window && window->ownerScreen() == m_panel->property("dockScreen").value<QScreen *>();
    }

    bool placeholder(const QModelIndex &index) const
    {
        return index.isValid() && m_panel->property("appDisplayScope").toInt() == 2
            && index.data(TaskManager::WinIdRole).toUInt() && !local(index);
    }

    AbstractWindowMonitor *m_monitor;
    QObject *m_panel;
    bool m_pending = false;
};

TaskManagerService::TaskManagerService(QObject *parent)
    : DAppletService(parent)
{
    qmlRegisterType<TaskOverflowController>("org.deepin.ds.dock.taskmanager", 1, 0, "TaskOverflowController");
    qmlRegisterType<TextCalculator>("org.deepin.ds.dock.taskmanager", 1, 0, "TextCalculator");
    qmlRegisterUncreatableType<TextCalculatorAttached>("org.deepin.ds.dock.taskmanager", 1, 0, "TextCalculatorAttached", "TextCalculator Attached");

    connect(Settings, &TaskManagerSettings::windowSplitChanged, this, &TaskManagerService::windowSplitChanged);
    connect(Settings, &TaskManagerSettings::allowedForceQuitChanged, this, &TaskManagerService::allowedForceQuitChanged);
}

TaskManagerService::~TaskManagerService() = default;

bool TaskManagerService::windowSplit() const { return Settings->isWindowSplit(); }
bool TaskManagerService::allowForceQuit() const { return Settings->isAllowedForceQuit(); }

void TaskManagerService::destroy()
{
    if (m_registered) {
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterObject("/org/deepin/ds/Dock/TaskManager");
        bus.unregisterService("org.deepin.ds.Dock.TaskManager");
        m_registered = false;
    }
}

TaskManager::TaskManager(QObject *parent)
    : DContainment(parent)
    , AbstractTaskManagerInterface(nullptr)
    , m_folderMenuRegistry(this)
    , m_windowFullscreen(false)
{
    connect(Settings, &TaskManagerSettings::allowedForceQuitChanged, this, &TaskManager::allowedForceQuitChanged);
    connect(Settings, &TaskManagerSettings::showAttentionAnimationChanged, this, &TaskManager::showAttentionAnimationChanged);
    connect(Settings, &TaskManagerSettings::windowSplitChanged, this, &TaskManager::windowSplitChanged);
    connect(Settings, &TaskManagerSettings::fashionModeChanged, this, &TaskManager::fashionModeChanged);
}

bool TaskManagerService::load()
{
    auto platformName = QGuiApplication::platformName();
    if (QStringLiteral("wayland") == platformName) {
        m_windowMonitor.reset(new TreeLandWindowMonitor(nullptr));
    }

#ifdef BUILD_WITH_X11
    else if (QStringLiteral("xcb") == platformName) {
        m_windowMonitor.reset(new X11WindowMonitor());
    }
#endif

    if (!m_windowMonitor)
        return false;
    connect(m_windowMonitor.get(), &AbstractWindowMonitor::windowAdded, this, &TaskManagerService::handleWindowAdded);
    new TaskManagerAdaptor(this);
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        if (!bus.registerService("org.deepin.ds.Dock.TaskManager"))
            return false;
        if (!bus.registerObject("/org/deepin/ds/Dock/TaskManager", "org.deepin.ds.Dock.TaskManager", this)) {
            bus.unregisterService("org.deepin.ds.Dock.TaskManager");
            return false;
        }
        m_registered = true;
    }
    return true;
}

bool TaskManagerService::ensureModels()
{
    if (m_dockGlobalElementModel)
        return true;

    Settings->logMergeAppModel(!Settings->isWindowSplit());
    DS_NAMESPACE::DAppletBridge bridge("org.deepin.ds.dde-apps");
    BoolFilterModel *leftModel = new BoolFilterModel(m_windowMonitor.data(), m_windowMonitor->roleNames().key("shouldSkip"), this);
    if (auto applet = bridge.applet()) {
        auto model = applet->property("appModel").value<QAbstractItemModel *>();
        Q_ASSERT(model);
        m_activeAppModel = new DockCombineModel(leftModel, model, TaskManager::IdentityRole, [](QVariant data, QAbstractItemModel *model) -> QModelIndex {
            auto roleNames = model->roleNames();
            QList<QByteArray> identifiedOrders = {MODEL_DESKTOPID, MODEL_STARTUPWMCLASS, MODEL_NAME, MODEL_ICONNAME};

            auto identifies = data.toStringList();
            for (auto id : identifies) {
                if (id.isEmpty()) {
                    continue;
                }

                for (auto identifiedOrder : identifiedOrders) {
                    auto res = model->match(model->index(0, 0), roleNames.key(identifiedOrder), id, 1, Qt::MatchFixedString | Qt::MatchWrap).value(0);
                    if (res.isValid()) {
                        qCDebug(taskManagerLog) << "matched" << res;
                        return res;
                    }
                }
            }

            // 尝试通过AM(Application Manager)匹配应用程序
            auto amMatchResult = tryMatchByApplicationManager(identifies, model, roleNames);
            if (amMatchResult.isValid()) {
                return amMatchResult;
            }

            auto res = model->match(model->index(0, 0), roleNames.key(MODEL_DESKTOPID), identifies.value(0), 1, Qt::MatchEndsWith);
            qCDebug(taskManagerLog) << "matched" << res.value(0);
            return res.value(0);
        });

        m_dockGlobalElementModel = new DockGlobalElementModel(model, m_activeAppModel, this);
        m_dockGlobalElementModel->setApplicationFolderModel(applet->property("appGroupModel").value<QAbstractItemModel *>());
        connect(applet, SIGNAL(appModelReadyChanged(bool)), m_dockGlobalElementModel, SLOT(initDockedElements(bool)));
    }

    if (!m_dockGlobalElementModel) {
        delete leftModel;
        return false;
    }

    // 设置preview opacity
    DS_NAMESPACE::DAppletBridge appearanceBridge("org.deepin.ds.dde-appearance");
    auto appearanceApplet = appearanceBridge.applet();
    if (appearanceApplet) {
        modifyOpacityChanged();
        connect(appearanceApplet, SIGNAL(opacityChanged()), this, SLOT(modifyOpacityChanged()));
    }
    QTimer::singleShot(500, this, [this]() {
        if (m_windowMonitor)
            m_windowMonitor->start();
    });

    return true;
}

bool TaskManager::load()
{
    auto shared = qobject_cast<TaskManagerService *>(service());
    if (!shared)
        return false;
    m_windowMonitor = shared->m_windowMonitor.data();
    return DContainment::load();
}

bool TaskManager::init()
{
    auto shared = static_cast<TaskManagerService *>(service());
    if (!DApplet::init() || !shared->ensureModels())
        return false;

    m_dockGlobalElementModel = shared->m_dockGlobalElementModel;
    m_projection = new ScreenFilterModel(m_dockGlobalElementModel, m_windowMonitor, parentApplet(), this);
    m_itemModel = new DockItemModel(m_projection, this);
    m_hoverPreviewModel = new HoverPreviewProxyModel(this);
    m_hoverPreviewModel->setSourceModel(m_projection);
    connect(shared, &TaskManagerService::outputsChanged, static_cast<ScreenFilterModel *>(m_projection), &ScreenFilterModel::scheduleRefresh);
    connect(this, &DApplet::aboutToRemove, this, &TaskManager::hideItemPreview);
    connect(parentApplet(), SIGNAL(policyChanged()), this, SLOT(refreshFullscreen()));
    connect(shared, &TaskManagerService::outputsChanged, this, &TaskManager::refreshFullscreen);
    connect(m_windowMonitor, &QAbstractItemModel::dataChanged, this, &TaskManager::refreshFullscreen);
    connect(m_windowMonitor, &QAbstractItemModel::rowsInserted, this, &TaskManager::refreshFullscreen);
    connect(m_windowMonitor, &QAbstractItemModel::rowsRemoved, this, &TaskManager::refreshFullscreen);
    connect(m_windowMonitor, &QAbstractItemModel::modelReset, this, &TaskManager::refreshFullscreen);
    refreshFullscreen();

    connect(m_windowMonitor, &AbstractWindowMonitor::previewShouldClear, this, [this]() {
        // 当预览窗口真正隐藏时，清空过滤条件
        if (m_hoverPreviewModel) {
            m_hoverPreviewModel->clearFilter();
        }
    });

    return true;
}

DockItemModel *TaskManager::dataModel() const
{
    return m_itemModel;
}

HoverPreviewProxyModel *TaskManager::hoverPreviewModel() const
{
    return m_hoverPreviewModel;
}

void TaskManager::requestActivate(const QModelIndex &index) const
{
    dataModel()->requestActivate(index);
}

void TaskManager::requestOpenUrls(const QModelIndex &index, const QList<QUrl> &urls) const
{
    dataModel()->requestOpenUrls(index, urls);
}

void TaskManager::requestNewInstance(const QModelIndex &index, const QString &action) const
{
    dataModel()->requestNewInstance(index, action);
}

void TaskManager::requestClose(const QModelIndex &index, bool force) const
{
    dataModel()->requestClose(index, force);
}

void TaskManager::requestUpdateWindowIconGeometry(const QModelIndex &index, const QRect &geometry, QObject *delegate) const
{
    dataModel()->requestUpdateWindowIconGeometry(index, geometry, delegate);
}

void TaskManager::requestPreview(const QModelIndex &index, QObject *relativePositionItem, int32_t previewXoffset, int32_t previewYoffset, uint32_t direction)
{
    if (!m_hoverPreviewModel) {
        qCWarning(taskManagerLog) << "TaskManager::requestPreview: m_hoverPreviewModel is null";
        return;
    }

    // Set the preview filter condition based on the incoming model index
    if (windowSplit()) {
        QString winId = index.data(TaskManager::WinIdRole).toString();
        m_hoverPreviewModel->setFilter(winId, HoverPreviewProxyModel::FilterByWinId);
    } else {
        QString appId = index.data(TaskManager::DesktopIdRole).toString();
        m_hoverPreviewModel->setFilter(appId, HoverPreviewProxyModel::FilterByAppId);
    }

    // Check if there are any windows after filtering
    if (m_hoverPreviewModel->rowCount() == 0) {
        qCDebug(taskManagerLog) << "TaskManager::requestPreview: No windows found for index";
        hideItemPreview();
        return;
    }

    auto shared = static_cast<TaskManagerService *>(service());
    if (shared->m_previewOwner && shared->m_previewOwner != this)
        shared->m_previewOwner->hideItemPreview();
    shared->m_previewOwner = this;
    if (auto monitor = qobject_cast<TreeLandWindowMonitor *>(m_windowMonitor))
        monitor->setPreviewPanel(parentApplet());
    m_windowMonitor->requestPreview(m_hoverPreviewModel, qobject_cast<QWindow *>(relativePositionItem), previewXoffset, previewYoffset, direction);
}

void TaskManager::requestWindowsView(const QModelIndexList &indexes) const
{
    dataModel()->requestWindowsView(indexes);
}

void TaskManagerService::handleWindowAdded(QPointer<AbstractWindow> window)
{
    if (window)
        connect(window, &AbstractWindow::outputsChanged, this, &TaskManagerService::outputsChanged);
    if (!window || window->shouldSkip() || window->getAppItem() != nullptr) return;

    // TODO: remove below code and use use model replaced.
    QModelIndexList res;
    if (m_activeAppModel && m_activeAppModel->rowCount() > 0) {
        auto startIndex = m_activeAppModel->index(0, 0);
        if (startIndex.isValid()) {
            res = m_activeAppModel->match(startIndex, TaskManager::WinIdRole, window->id());
        }
    }

    QSharedPointer<DesktopfileAbstractParser> desktopfile = nullptr;
    QString desktopId;
    if (res.size() > 0) {
        desktopId = res.first().data(m_activeAppModel->roleNames().key("desktopId")).toString();
        qCDebug(taskManagerLog()) << "identify by model:" << desktopId;
    }

    if (!desktopId.isEmpty()) {
        desktopfile = DESKTOPFILEFACTORY::createById(desktopId, "amAPP");
        qCDebug(taskManagerLog()) << "identify by AM:" << desktopId;
    }

    if (Settings->cgroupsBasedGrouping() && (desktopfile.isNull() || !desktopfile->isValied().first)) {
        desktopfile = DESKTOPFILEFACTORY::createByWindow(window);
        qCDebug(taskManagerLog()) << "identify by Fallback:" << desktopId;
    }

    if (desktopfile.isNull()) {
        qCWarning(taskManagerLog()) << "Failed to identify window, desktopfile is null, skip window:" << window->id();
        return;
    }

    auto appitem = desktopfile->getAppItem();

    if (appitem.isNull() || (appitem->hasWindow() && windowSplit())) {
        auto id = windowSplit() ? QString("%1@%2").arg(desktopfile->id()).arg(window->id()) : desktopfile->id();
        appitem = new AppItem(id);
    }

    appitem->appendWindow(window);
    appitem->setDesktopFileParser(desktopfile);

    ItemModel::instance()->addItem(appitem);
}

void TaskManager::dropFilesOnItem(const QString& itemId, const QStringList& urls)
{
    auto indexes = m_itemModel->match(m_itemModel->index(0, 0), TaskManager::ItemIdRole, itemId, 1, Qt::MatchExactly);
    if (indexes.isEmpty()) {
        return;
    }

    QList<QUrl> urlList;
    for (const QString &url : urls) {
        urlList.append(QUrl::fromLocalFile(url));
    }

    dataModel()->requestOpenUrls(indexes.first(), urlList);
}

void TaskManager::hideItemPreview()
{
    auto shared = static_cast<TaskManagerService *>(service());
    if (!shared || shared->m_previewOwner != this)
        return;
    shared->m_previewOwner.clear();
    m_windowMonitor->hideItemPreview();
}

bool TaskManager::allowForceQuit()
{
    return Settings->isAllowedForceQuit();
}

bool TaskManager::showAttentionAnimation()
{
    return Settings->showAttentionAnimation();
}

QString TaskManager::desktopIdToAppId(const QString& desktopId)
{
    return Q_LIKELY(desktopId.endsWith(".desktop")) ? desktopId.chopped(8) : desktopId;
}

bool TaskManager::requestDockByDesktopId(const QString& desktopID)
{
    if (!Settings->dockedApplicationsEnabled()) return false;
    QString appId = desktopIdToAppId(desktopID);
    // 检查应用是否已经在任务栏中，如果是则返回 false
    if (IsDocked(appId))
        return false;

    return RequestDock(appId);
}

bool TaskManager::requestUndockByDesktopId(const QString& desktopID)
{
    return RequestUndock(desktopIdToAppId(desktopID));
}

bool TaskManager::RequestDock(QString appID)
{
    if (!Settings->dockedApplicationsEnabled())
        return false;

    if ((appID.startsWith("folder/") || appID.startsWith("internal/folders/"))
        && !Settings->dockedFoldersEnabled())
        return false;

    if (appID.startsWith("folder/")) {
        const auto normalized = FolderContentRegistry::instance()->normalizeReference(appID);
        if (normalized != appID) return false;
        if (!Settings->isDocked(appID)) Settings->appendDockedElement(appID);
        return true;
    }
    if (appID.startsWith("internal/folders/")) {
        if (!m_dockGlobalElementModel || !m_dockGlobalElementModel->containsApplicationFolder(appID)) return false;
        if (!Settings->isDocked(appID)) Settings->appendDockedElement(appID);
        return true;
    }
    if (appID.startsWith("internal/")) return false;

    auto desktopfileParser = DESKTOPFILEFACTORY::createById(appID, "amAPP");

    auto res = desktopfileParser->isValied();
    if (!res.first) {
        qCWarning(taskManagerLog) << res.second;
        return false;
    }

    QPointer<AppItem> appitem = desktopfileParser->getAppItem();
    if (appitem.isNull()) {
        appitem = new AppItem(appID);
        appitem->setDesktopFileParser(desktopfileParser);
        ItemModel::instance()->addItem(appitem);
    }
    appitem->setDocked(true);
    return true;
}

bool TaskManager::IsDocked(QString appID)
{
    if (appID.startsWith("folder/"))
        return FolderContentRegistry::isReference(appID) && Settings->isDocked(appID);
    if (appID.startsWith("internal/folders/")) {
        return Settings->isDocked(appID);
    }
    if (appID.startsWith("internal/")) return false;

    auto desktopfileParser = DESKTOPFILEFACTORY::createById(appID, "amAPP");

    auto res = desktopfileParser->isValied();
    if (!res.first) {
        qCWarning(taskManagerLog) << res.second;
        return false;
    }

    return desktopfileParser->isDocked();
}

bool TaskManager::RequestUndock(QString appID)
{
    if (!Settings->dockedApplicationsEnabled())
        return false;

    if (appID.startsWith("folder/")) {
        if (!FolderContentRegistry::isReference(appID)) return false;
        Settings->removeDockedElement(appID);
        return true;
    }
    if (appID.startsWith("internal/folders/")) {
        Settings->removeDockedElement(appID);
        return true;
    }
    if (appID.startsWith("internal/")) return false;

    auto desktopfileParser = DESKTOPFILEFACTORY::createById(appID, "amAPP");
    auto res = desktopfileParser->isValied();
    if (!res.first) {
        qCWarning(taskManagerLog) << res.second;
        return false;
    }
    QPointer<AppItem> appitem = desktopfileParser->getAppItem();
    if (appitem.isNull()) {
        desktopfileParser->setDocked(false);
        return true;
    }
    appitem->setDocked(false);
    return true;
}

bool TaskManager::windowSplit()
{
    return Settings->isWindowSplit();
}

void TaskManager::setFashionMode(bool fashionMode)
{
    Settings->setFashionMode(fashionMode);
}

bool TaskManager::fashionMode()
{
    return Settings->fashionMode();
}

void TaskManager::refreshFullscreen()
{
    auto screen = parentApplet()->property("dockScreen").value<QScreen *>();
    bool fullscreen = false;
    for (int row = 0; screen && row < m_windowMonitor->rowCount(); ++row) {
        auto id = m_windowMonitor->index(row, 0).data(WinIdRole).toUInt();
        auto window = m_windowMonitor->getWindowByWindowId(id);
        if (window && window->isActive() && !window->isMinimized() && window->isFullscreen()
            && window->ownerScreen() == screen) {
            fullscreen = true;
            break;
        }
    }
    if (m_windowFullscreen != fullscreen) {
        m_windowFullscreen = fullscreen;
        Q_EMIT windowFullscreenChanged(fullscreen);
    }
}

bool TaskManager::windowFullscreen()
{
    return m_windowFullscreen;
}

void TaskManager::activateWindow(uint32_t windowID)
{
#ifdef BUILD_WITH_X11
    X11Utils::instance()->setActiveWindow(static_cast<xcb_window_t>(windowID));
#else
    qCWarning(taskManagerLog) << "activateWindow not supported on this platform";
    Q_UNUSED(windowID)
#endif
}

QString TaskManager::sessionOrderKey() const
{
    auto output = parentApplet()->appletData().value("OutputId").toString();
    return output + (Settings->isWindowSplit() ? "/split" : "/group");
}

QStringList TaskManager::sessionOrder() const
{
    return static_cast<TaskManagerService *>(service())->m_sessionOrders.value(sessionOrderKey());
}

void TaskManager::saveSessionOrder(const QStringList &keys)
{
    if (parentApplet()->property("appDisplayScope").toInt() == 2)
        static_cast<TaskManagerService *>(service())->m_sessionOrders.insert(sessionOrderKey(), keys);
}

void TaskManager::saveDockElementsOrder(const QStringList &appIds)
{
    if (!Settings->dockedApplicationsEnabled()
        || (parentApplet()->property("appDisplayScope").toInt() && !parentApplet()->property("primary").toBool()))
        return;

    const QStringList &dockedElements = TaskManagerSettings::instance()->dockedElements();
    QStringList newDockedElements;
    for (const auto &appId : appIds) {
        auto desktopElement = appId.startsWith("internal/folders/") || FolderContentRegistry::isReference(appId)
            ? appId : QString("desktop/%1").arg(appId);
        if (dockedElements.contains(desktopElement)) {
            newDockedElements.append(desktopElement);
        }
    }
    // Keep configured entries that are temporarily absent while sources load.
    newDockedElements.append(dockedElements);
    newDockedElements.removeDuplicates();
    TaskManagerSettings::instance()->setDockedElements(newDockedElements);
}

void TaskManager::moveItem(int from, int to)
{
    if (!m_projection)
        return;
    auto source = m_projection->mapToSource(m_projection->index(from, 0));
    auto destination = m_projection->mapToSource(m_projection->index(to, 0));
    if (source.isValid() && destination.isValid())
        m_dockGlobalElementModel->moveItem(source.row(), destination.row());
}

bool TaskManager::registerFolderMenuProvider(const QString &folderType, QObject *provider)
{
    return m_folderMenuRegistry.registerProvider(folderType, provider);
}

void TaskManager::unregisterFolderMenuProvider(const QString &folderType, QObject *provider)
{
    m_folderMenuRegistry.unregisterProvider(folderType, provider);
}

QVariantList TaskManager::folderMenuItems(const QString &folderType, const QString &folderId, const QString &folderName) const
{
    return m_folderMenuRegistry.menuItems(folderType, folderId, folderName);
}

bool TaskManager::triggerFolderMenuAction(const QString &folderType, const QString &folderId, const QString &actionId) const
{
    return m_folderMenuRegistry.trigger(folderType, folderId, actionId);
}

QObject *TaskManager::folderApplicationBackend() const
{
    DS_NAMESPACE::DAppletBridge bridge("org.deepin.ds.dock.launcherapplet");
    if (auto service = bridge.service()) {
        if (auto backend = service->property("folderApplicationBackend").value<QObject *>())
            return backend;
    }
    auto launcher = bridge.applet();
    return launcher ? launcher->property("folderApplicationBackend").value<QObject *>() : nullptr;
}

void TaskManager::launchFolderApplication(const QString &id) const
{
    if (id.isEmpty() || id.startsWith("internal/")) return;
    QProcess::startDetached("dde-am", {"--by-user", id});
}

QString TaskManager::getTrashTipText()
{
    const auto count = queryTrashCount();
    return tr("%1 files").arg(count);
}

bool TaskManager::isTrashEmpty() const
{
    return queryTrashCount() == 0;
}

int TaskManager::queryTrashCount() const
{
    int count = 0;

    QProcess gio;
    gio.start("gio", QStringList() << "trash" << "--list");
    if (gio.waitForFinished(1000) && gio.exitStatus() == QProcess::NormalExit && gio.exitCode() == 0) {
        const QByteArray &out = gio.readAllStandardOutput();
        const QList<QByteArray> lines = out.split('\n');
        for (const QByteArray &l : lines) {
            if (!l.trimmed().isEmpty()) count++;
        }
        return count;
    }
    return count;
}

void TaskManagerService::modifyOpacityChanged()
{
    DS_NAMESPACE::DAppletBridge appearanceBridge("org.deepin.ds.dde-appearance");
    auto appearanceApplet = appearanceBridge.applet();
    if (appearanceApplet) {
        if (auto x11Monitor = qobject_cast<X11WindowMonitor*>(m_windowMonitor.data())) {
            double opacity = appearanceApplet->property("opacity").toReal();
            x11Monitor->setPreviewOpacity(opacity);
        }
    } else {
        qCWarning(taskManagerLog) << "modifyOpacityChanged: appearanceApplet is null";
    }
}

D_APPLET_SERVICE(TaskManagerService, TaskManager)
}

#include "taskmanager.moc"
