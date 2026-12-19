// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "traysortordermodel.h"
#include <dde-dock/constants.h>
#include <QScopedValueRollback>

#include <DConfig>

namespace docktray {

const QString SECTION_TRAY_ACTION = QLatin1String("tray-action");
const QString SECTION_STASHED = QLatin1String("stashed");
const QString SECTION_COLLAPSABLE = QLatin1String("collapsable");
const QString SECTION_FIXED = QLatin1String("fixed");
const QString SECTION_PINNED = QLatin1String("pinned");

TraySortOrderModel::TraySortOrderModel(QObject *parent)
    : QStandardItemModel(parent)
    , m_dconfig(Dtk::Core::DConfig::create("org.deepin.dde.shell", "org.deepin.ds.dock.tray"))
{
    QHash<int, QByteArray> defaultRoleNames = roleNames();
    defaultRoleNames.insert({
        {TraySortOrderModel::SurfaceIdRole, QByteArrayLiteral("surfaceId")},
        {TraySortOrderModel::VisibilityRole, QByteArrayLiteral("visibility")},
        {TraySortOrderModel::DockVisibleRole, QByteArrayLiteral("dockVisible")},
        {TraySortOrderModel::SectionTypeRole, QByteArrayLiteral("sectionType")},
        {TraySortOrderModel::VisualIndexRole, QByteArrayLiteral("visualIndex")},
        {TraySortOrderModel::DelegateTypeRole, QByteArrayLiteral("delegateType")},
        {TraySortOrderModel::ForbiddenSectionsRole, QByteArrayLiteral("forbiddenSections")}
    });
    setItemRoleNames(defaultRoleNames);

    // init sort order data and hidden list data
    loadDataFromDConfig();

    // internal tray actions
    appendRow(createTrayItem("internal/action-stash-placeholder", SECTION_STASHED, "action-stash-placeholder"));
    appendRow(createTrayItem("internal/action-show-stash", SECTION_TRAY_ACTION, "action-show-stash"));
    appendRow(createTrayItem("internal/action-toggle-collapse", SECTION_TRAY_ACTION, "action-toggle-collapse"));
    appendRow(createTrayItem("internal/action-toggle-quick-settings", SECTION_TRAY_ACTION, "action-toggle-quick-settings"));

    connect(m_dconfig.get(), &Dtk::Core::DConfig::valueChanged, this, [this](const QString &key){
        if (!m_writing && (m_baseline.contains(key) || key == "isCollapsed"))
            refreshConfiguration();
    });

    connect(this, &TraySortOrderModel::availableSurfacesChanged, this, &TraySortOrderModel::onAvailableSurfacesChanged);

    connect(this, &TraySortOrderModel::collapsedChanged, this, [this](){
        qDebug() << "collapsedChanged";
        updateVisualIndexes();
        if (m_collapsed != m_dconfig->value("isCollapsed").toBool()) {
            m_dconfig->setValue("isCollapsed", m_collapsed);
            refreshConfiguration();
        }
    });
    updateVisualIndexes();
}

TraySortOrderModel::~TraySortOrderModel()
{
    // dtor
}

QString TraySortOrderModel::sectionForSurface(const QString &id) const
{
    const auto items = findItems(id);
    return items.isEmpty() ? QString() : items.first()->data(SectionTypeRole).toString();
}

bool TraySortOrderModel::dropToStashTray(const QString &id, int, bool)
{
    if (m_stashedIds.contains(id))
        return false;
    return moveSurface(id, SECTION_STASHED, m_stashedIds.size());
}

bool TraySortOrderModel::dropToDockTray(const QString &id, int visualIndex, bool before)
{
    const auto hit = getModelIndexByVisualIndex(visualIndex);
    return hit.isValid() && dropOnSurface(id, hit.data(SurfaceIdRole).toString(), before);
}

QStringList TraySortOrderModel::visualOrder(bool showActions) const
{
    QStringList result(m_visualItemCount, QString());
    for (int i = 0; i < rowCount(); ++i) {
        const auto row = item(i);
        const int position = row->data(VisualIndexRole).toInt();
        if (position >= 0 && position < result.size() && row->data(SectionTypeRole) != SECTION_STASHED)
            result[position] = row->text();
    }
    if (showActions) {
        if (!result.contains("internal/action-show-stash"))
            result.prepend("internal/action-show-stash");
        if (!result.contains("internal/action-toggle-collapse"))
            result.insert(1, "internal/action-toggle-collapse");
    }
    return result;
}

bool TraySortOrderModel::dropOnSurface(const QString &id, const QString &target, bool before)
{
    if (target.isEmpty() || target == id)
        return false;
    if (target == "internal/action-show-stash")
        return dropToStashTray(id, 0, false);
    if (target == "internal/action-toggle-collapse")
        return before ? moveSurface(id, SECTION_COLLAPSABLE, m_collapsableIds.size())
                      : moveSurface(id, SECTION_PINNED, 0);
    if (target == "internal/action-toggle-quick-settings")
        return moveSurface(id, SECTION_PINNED, m_pinnedIds.size());

    const auto section = sectionForSurface(target);
    if (section == SECTION_STASHED || !visualOrder(false).contains(target))
        return false;
    const auto list = getSection(section);
    if (!list || !list->contains(target))
        return false;
    return moveSurface(id, section, list->indexOf(target) + (before ? 0 : 1));
}

bool TraySortOrderModel::moveSurface(const QString &id, const QString &section, int position)
{
    const auto items = findItems(id);
    auto source = getSection(sectionForSurface(id));
    auto destination = getSection(section);
    if (m_writing || items.size() != 1 || id.startsWith("internal/") || !source || !destination
        || source == &m_fixedIds || destination == &m_fixedIds || !source->contains(id)
        || !isDockVisible(id) || items.first()->data(ForbiddenSectionsRole).toStringList().contains(section))
        return false;

    const int old = source->indexOf(id);
    if (source == destination && position > old)
        --position;
    if (source == destination && position == old && isDisplayedSurface(id))
        return false;

    source->removeAt(old);
    destination->insert(position, id);
    m_hiddenIds.removeAll(id);
    return commit(section + "SurfaceIds");
}

void TraySortOrderModel::setSurfaceVisible(const QString &id, bool visible)
{
    if (m_writing || isDisplayedSurface(id) == visible || id.startsWith("internal/") || findItems(id).isEmpty())
        return;
    if (visible)
        m_hiddenIds.removeAll(id);
    else
        m_hiddenIds.append(id);
    commit();
}

bool TraySortOrderModel::isDisplayedSurface(const QString &surfaceId) const
{
    return !m_hiddenIds.contains(surfaceId);
}

void TraySortOrderModel::setDockVisible(const QString &surfaceId, bool visible)
{
    if (m_writing || isDockVisible(surfaceId) == visible)
        return;
    if (visible)
        m_dockHiddenIds.removeAll(surfaceId);
    else
        m_dockHiddenIds.append(surfaceId);
    commit();
}

bool TraySortOrderModel::isDockVisible(const QString &surfaceId) const
{
    return !m_dockHiddenIds.contains(surfaceId);
}

QStandardItem *TraySortOrderModel::findItemByVisualIndex(int visualIndex, VisualSections visualSection) const
{
    QStandardItem * result = nullptr;
    const QModelIndexList matched = match(index(0, 0), VisualIndexRole, visualIndex, -1, Qt::MatchExactly);
    for (const QModelIndex & index : matched) {
        QString section(data(index, SectionTypeRole).toString());
        if (visualSection == DockTraySection) {
            if (section == SECTION_STASHED) continue;
            if (m_collapsed && section == SECTION_COLLAPSABLE) continue;
        } else {
            if (section != SECTION_STASHED) continue;
        }
        if (!data(index, VisibilityRole).toBool() || !data(index, DockVisibleRole).toBool()) continue;

        result = itemFromIndex(index);
        break;
    }
    return result;
}

QStringList *TraySortOrderModel::getSection(const QString &sectionType)
{
    if (sectionType == SECTION_PINNED) {
        return &m_pinnedIds;
    } else if (sectionType == SECTION_COLLAPSABLE) {
        return &m_collapsableIds;
    } else if (sectionType == SECTION_STASHED) {
        return &m_stashedIds;
    } else if (sectionType == SECTION_FIXED) {
        return &m_fixedIds;
    }

    return nullptr;
}

QString TraySortOrderModel::findSection(const QString &surfaceId, const QString &fallback, const QStringList &forbiddenSections, int pluginFlags)
{
    QStringList *found = nullptr;
    QString result(fallback);
    // Resolve duplicates only for online surfaces with known constraints.
    for (const auto &section : {SECTION_PINNED, SECTION_COLLAPSABLE, SECTION_STASHED, SECTION_FIXED}) {
        auto list = getSection(section);
        const int index = list->indexOf(surfaceId);
        if (index < 0)
            continue;
        if (found || forbiddenSections.contains(section)) {
            list->removeAll(surfaceId);
            continue;
        }
        found = list;
        result = section;
        for (int i = list->size() - 1; i > index; --i) {
            if (list->at(i) == surfaceId)
                list->removeAt(i);
        }
    }

    // 设置默认隐藏
    if (!found && // 不在列表中
        !(pluginFlags & Dock::Attribute_ForceDock) && // 非 forceDock
        (pluginFlags & Dock::Attribute_CanSetting) && // 可以在控制中心设置
        result != SECTION_FIXED && // 非固定位置插件（时间）
        !surfaceId.startsWith("internal/") && // 非内置插件
        !surfaceId.startsWith("application-tray::") // 非托盘图标
    ) {
        if (!m_hiddenIds.contains(surfaceId)) {
            m_hiddenIds.append(surfaceId);
        }
    }

    return result;
}

void TraySortOrderModel::registerToSection(const QString & surfaceId, const QString & sectionType)
{
    QStringList * section = getSection(sectionType);
    if (surfaceId.startsWith("internal/"))
        return;


    if (section == nullptr) {
        Q_ASSERT(sectionType == SECTION_TRAY_ACTION);
        return;
    }

    if (!section->contains(surfaceId)) {
        // 新项添加到末尾，保持已有项的位置顺序
        // 这样可以确保应用重启后，托盘图标按上次保存的顺序显示
        section->append(surfaceId);
    }
}

QStandardItem *TraySortOrderModel::createTrayItem(const QString &name,
                                                  const QString &sectionType,
                                                  const QString &delegateType,
                                                  const QStringList &forbiddenSections,
                                                  int pluginFlags)
{
    QString actualSectionType = findSection(name, sectionType, forbiddenSections, pluginFlags);
    registerToSection(name, actualSectionType);

    qDebug() << actualSectionType << name << delegateType;

    QStandardItem * item = new QStandardItem(name);
    item->setData(name, TraySortOrderModel::SurfaceIdRole);
    item->setData(true, TraySortOrderModel::VisibilityRole);
    item->setData(true, TraySortOrderModel::DockVisibleRole);
    item->setData(actualSectionType, TraySortOrderModel::SectionTypeRole);
    item->setData(delegateType, TraySortOrderModel::DelegateTypeRole);
    item->setData(forbiddenSections, TraySortOrderModel::ForbiddenSectionsRole);
    item->setData(-1, TraySortOrderModel::VisualIndexRole);
    item->setData(pluginFlags, TraySortOrderModel::PluginFlagsRole);

    return item;
}

void TraySortOrderModel::updateVisualIndexes()
{
    m_isUpdating = true;
    emit isUpdatingChanged(true);
    
    for (int i = 0; i < rowCount(); i++) {
        item(i)->setData(-1, TraySortOrderModel::VisualIndexRole);
    }

    // stashed action
    // "internal/action-stash-placeholder"
    QList<QStandardItem *> results = findItems("internal/action-stash-placeholder");
    Q_ASSERT(!results.isEmpty());
    QStandardItem * stashPlaceholder = results[0];

    // the visual index of stashed items are also for their sort order, but the index
    // number is independently from these non-stashed items.
    int stashedVisualIndex = 0;
    bool showStashActionVisible = false;
    for (const QString & id : std::as_const(m_stashedIds)) {
        QList<QStandardItem *> results = findItems(id);
        if (results.isEmpty()) continue;
        if (results[0]->data(TraySortOrderModel::VisualIndexRole).toInt() != -1) continue;
        if (stashPlaceholder == results[0]) continue;
        // forcedock and can not setting plugin need always set to visible
        auto pluginFlags = results[0]->data(TraySortOrderModel::PluginFlagsRole).toInt();
        bool itemVisible = (pluginFlags & Dock::Attribute_ForceDock) || !(pluginFlags & Dock::Attribute_CanSetting) || !m_hiddenIds.contains(id);
        bool dockVisible = !m_dockHiddenIds.contains(id);
        results[0]->setData(SECTION_STASHED, TraySortOrderModel::SectionTypeRole);
        results[0]->setData(itemVisible, TraySortOrderModel::VisibilityRole);
        results[0]->setData(dockVisible, TraySortOrderModel::DockVisibleRole);
        if (itemVisible && dockVisible) {
            showStashActionVisible = true;
            results[0]->setData(stashedVisualIndex, TraySortOrderModel::VisualIndexRole);
            stashedVisualIndex++;
        }
    }

    stashPlaceholder->setData(stashedVisualIndex == 0 && showStashActionVisible, TraySortOrderModel::VisibilityRole);

    int currentVisualIndex = 0;
    // "internal/action-show-stash"
    results = findItems("internal/action-show-stash");
    Q_ASSERT(!results.isEmpty());
    results[0]->setData(showStashActionVisible, TraySortOrderModel::VisibilityRole);
    if (showStashActionVisible) {
        results[0]->setData(currentVisualIndex, TraySortOrderModel::VisualIndexRole);
        currentVisualIndex++;
    }

    // collapsable
    bool toogleCollapseActionVisible = false;
    for (const QString & id : std::as_const(m_collapsableIds)) {
        QList<QStandardItem *> results = findItems(id);
        if (results.isEmpty()) continue;
        if (results[0]->data(TraySortOrderModel::VisualIndexRole).toInt() != -1) continue;
        auto pluginFlags = results[0]->data(TraySortOrderModel::PluginFlagsRole).toInt();
        bool itemVisible = (pluginFlags & Dock::Attribute_ForceDock) || !(pluginFlags & Dock::Attribute_CanSetting) || !m_hiddenIds.contains(id);
        bool dockVisible = !m_dockHiddenIds.contains(id);
        results[0]->setData(SECTION_COLLAPSABLE, TraySortOrderModel::SectionTypeRole);
        results[0]->setData(itemVisible, TraySortOrderModel::VisibilityRole);
        results[0]->setData(dockVisible, TraySortOrderModel::DockVisibleRole);
        if (itemVisible && dockVisible) {
            toogleCollapseActionVisible = true;
            if (!m_collapsed) {
                results[0]->setData(currentVisualIndex++, TraySortOrderModel::VisualIndexRole);
            } else {
                // When collapsed, collapsable items should be hidden (visualIndex = -1)
                results[0]->setData(-1, TraySortOrderModel::VisualIndexRole);
            }
        }
    }

    // "internal/action-toggle-collapse"
    results = findItems("internal/action-toggle-collapse");
    Q_ASSERT(!results.isEmpty());
    results[0]->setData(toogleCollapseActionVisible, TraySortOrderModel::VisibilityRole);
    if (toogleCollapseActionVisible) {
        results[0]->setData(currentVisualIndex, TraySortOrderModel::VisualIndexRole);
        currentVisualIndex++;
    }

    // pinned
    for (const QString & id : std::as_const(m_pinnedIds)) {
        QList<QStandardItem *> results = findItems(id);
        if (results.isEmpty()) continue;
        if (results[0]->data(TraySortOrderModel::VisualIndexRole).toInt() != -1) continue;
        auto flags = results[0]->data(TraySortOrderModel::PluginFlagsRole).toInt();
        bool itemVisible = (flags & Dock::Attribute_ForceDock) || !(flags & Dock::Attribute_CanSetting) || !m_hiddenIds.contains(id);
        bool dockVisible = !m_dockHiddenIds.contains(id);
        results[0]->setData(SECTION_PINNED, TraySortOrderModel::SectionTypeRole);
        results[0]->setData(itemVisible, TraySortOrderModel::VisibilityRole);
        results[0]->setData(dockVisible, TraySortOrderModel::DockVisibleRole);
        if (itemVisible && dockVisible) {
            results[0]->setData(currentVisualIndex, TraySortOrderModel::VisualIndexRole);
            currentVisualIndex++;
        }
    }

    // "internal/action-toggle-quick-settings"
    results = findItems("internal/action-toggle-quick-settings");
    Q_ASSERT(!results.isEmpty());
    results[0]->setData(SECTION_FIXED, TraySortOrderModel::SectionTypeRole);
    results[0]->setData(currentVisualIndex, TraySortOrderModel::VisualIndexRole);
    currentVisualIndex++;

    // fixed (not actually 'fixed' since it's just a section next to pinned)
    // By design, fixed items can be rearranged within the fixed section, but cannot
    // move to other sections. We archive that by setting the 'forbiddenSections' property
    // to the items in fixed sections.
    for (const QString & id : std::as_const(m_fixedIds)) {
        QList<QStandardItem *> results = findItems(id);
        if (results.isEmpty()) continue;
        if (results[0]->data(TraySortOrderModel::VisualIndexRole).toInt() != -1) continue;
        auto flags = results[0]->data(TraySortOrderModel::PluginFlagsRole).toInt();
        bool itemVisible = (flags & Dock::Attribute_ForceDock) || !(flags & Dock::Attribute_CanSetting) || !m_hiddenIds.contains(id);
        bool dockVisible = !m_dockHiddenIds.contains(id);
        results[0]->setData(SECTION_FIXED, TraySortOrderModel::SectionTypeRole);
        results[0]->setData(itemVisible, TraySortOrderModel::VisibilityRole);
        results[0]->setData(dockVisible, TraySortOrderModel::DockVisibleRole);
        if (itemVisible && dockVisible) {
            results[0]->setData(currentVisualIndex, TraySortOrderModel::VisualIndexRole);
            currentVisualIndex++;
        }
    }

    // update visible item count property
    setProperty("visualItemCount", currentVisualIndex);
    
    m_isUpdating = false;
    emit isUpdatingChanged(false);

    qDebug() << "update" << m_visualItemCount << currentVisualIndex;
}

QString TraySortOrderModel::registerSurfaceId(const QVariantMap & surfaceData)
{
    QString surfaceId(surfaceData.value("surfaceId").toString());
    QString delegateType(surfaceData.value("delegateType", "legacy-tray-plugin").toString());
    QString preferredSection(surfaceData.value("sectionType", "collapsable").toString());
    QStringList forbiddenSections(surfaceData.value("forbiddenSections").toStringList());
    int pluginFlags(surfaceData.value("pluginFlags").toInt());

    QList<QStandardItem *> results = findItems(surfaceId);
    if (!results.isEmpty()) {
        QStandardItem * result = results[0];
        const auto section = findSection(surfaceId, preferredSection, forbiddenSections, pluginFlags);
        registerToSection(surfaceId, section);
        result->setData(section, SectionTypeRole);
        result->setData(forbiddenSections, ForbiddenSectionsRole);
        result->setData(pluginFlags, PluginFlagsRole);
        return surfaceId;
    }

    appendRow(createTrayItem(surfaceId, preferredSection, delegateType, forbiddenSections, pluginFlags));
    return surfaceId;
}

QMap<QString, QStringList> TraySortOrderModel::configuration() const
{
    return {{"stashedSurfaceIds", m_stashedIds}, {"collapsableSurfaceIds", m_collapsableIds},
            {"pinnedSurfaceIds", m_pinnedIds}, {"hiddenSurfaceIds", m_hiddenIds},
            {"dockHiddenSurfaceIds", m_dockHiddenIds}};
}

void TraySortOrderModel::loadDataFromDConfig()
{
    m_stashedIds = m_dconfig->value("stashedSurfaceIds").toStringList();
    m_collapsableIds = m_dconfig->value("collapsableSurfaceIds").toStringList();
    m_pinnedIds = m_dconfig->value("pinnedSurfaceIds").toStringList();
    m_hiddenIds = m_dconfig->value("hiddenSurfaceIds").toStringList();
    m_dockHiddenIds = m_dconfig->value("dockHiddenSurfaceIds").toStringList();
    m_collapsed = m_dconfig->value("isCollapsed").toBool();
    m_baseline = configuration();
    m_stashedIds.removeAll("internal/action-stash-placeholder");
}

void TraySortOrderModel::refreshConfiguration()
{
    const auto previous = m_baseline;
    const auto collapsed = m_collapsed;
    loadDataFromDConfig();
    for (const auto &surface : std::as_const(m_availableSurfaces))
        registerSurfaceId(surface);
    if (collapsed != m_collapsed)
        Q_EMIT collapsedChanged(m_collapsed);
    else if (previous != m_baseline)
        updateVisualIndexes();
    const auto hidden = previous.value("hiddenSurfaceIds");
    for (int row = 0; row < rowCount(); ++row) {
        const auto id = item(row)->text();
        if (hidden.contains(id) != m_hiddenIds.contains(id))
            Q_EMIT surfaceVisibilityChanged(id, isDisplayedSurface(id));
    }
}

bool TraySortOrderModel::commit(const QString &destination)
{
    const auto desired = configuration();
    QStringList keys{"pinnedSurfaceIds", "collapsableSurfaceIds", "stashedSurfaceIds",
                     "hiddenSurfaceIds", "dockHiddenSurfaceIds"};
    if (keys.removeOne(destination))
        keys.prepend(destination);

    bool ok = true;
    {
        QScopedValueRollback<bool> guard(m_writing, true);
        QStringList written;
        for (const auto &key : std::as_const(keys)) {
            if (m_dconfig->value(key).toStringList() != m_baseline.value(key)) {
                ok = false;
                break;
            }
            if (desired.value(key) == m_baseline.value(key))
                continue;
            m_dconfig->setValue(key, desired.value(key));
            if (m_dconfig->value(key).toStringList() != desired.value(key)) {
                ok = false;
                break;
            }
            written.prepend(key);
        }
        // Restore only values still owned by this move. Never overwrite an
        // intervening external edit while recovering a partial write.
        if (!ok) {
            for (const auto &key : std::as_const(written)) {
                if (m_dconfig->value(key).toStringList() == desired.value(key))
                    m_dconfig->setValue(key, m_baseline.value(key));
            }
        }
    }
    refreshConfiguration();
    return ok && m_baseline == desired;
}

void TraySortOrderModel::onAvailableSurfacesChanged()
{
    QStringList availableSurfaceIds;
    // check if there is any new tray item needs to be registered, and register it.
    for (const QVariantMap & surface : m_availableSurfaces) {
        // already registered items will be checked so this is fine
        const QString surfaceId(registerSurfaceId(surface));
        availableSurfaceIds << surfaceId;
    }

    // check if there are tray items no longer availabled, and remove them.
    for (int i = rowCount() - 1; i >= 0; i--) {
        const QString surfaceId(data(index(i, 0), TraySortOrderModel::SurfaceIdRole).toString());
        if (availableSurfaceIds.contains(surfaceId)) continue;
        if (surfaceId.startsWith("internal/")) continue;
        removeRow(i);
    }
    const auto previous = m_baseline;
    commit();
    if (previous == m_baseline)
        updateVisualIndexes();
}

QModelIndex TraySortOrderModel::getModelIndexByVisualIndex(int visualIndex) const
{
    if (visualIndex < 0)
        return {};
    return indexFromItem(findItemByVisualIndex(visualIndex, DockTraySection));
}

}
