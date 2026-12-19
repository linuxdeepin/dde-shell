// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "trayitem.h"
#include "traysortordermodel.h"

#include <DConfig>
#include <QtTest>

using docktray::TraySortOrderModel;

class TrayServiceTest : public QObject
{
    Q_OBJECT

    static QVariantMap surface(const QString &id, const QStringList &forbidden = {})
    {
        return {{"surfaceId", id}, {"pluginFlags", int(Dock::Attribute_CanDrag | Dock::Attribute_CanSetting)}, {"forbiddenSections", forbidden}};
    }

    static void publish(TraySortOrderModel &model, const QList<QVariantMap> &items)
    {
        QVERIFY(model.setProperty("availableSurfaces", QVariant::fromValue(items)));
    }

    static int position(TraySortOrderModel &model, const QString &id)
    {
        const auto rows = model.findItems(id);
        return rows.isEmpty() ? -1 : rows.first()->data(TraySortOrderModel::VisualIndexRole).toInt();
    }

private Q_SLOTS:
    void legacyVisibility()
    {
        TraySortOrderModel order;
        const QString id = "first::same";
        publish(order, {surface(id), surface(id), surface("second::same")});
        QCOMPARE(order.findItems(id).size(), 1);
        QStandardItemModel tray;
        tray.setItemRoleNames({{Qt::UserRole, "shellSurface"}});
        tray.appendRow(new QStandardItem);
        for (const auto &name : {"first", "first", "second"}) {
            auto plugin = new QObject(&tray);
            plugin->setProperty("pluginId", name);
            plugin->setProperty("pluginFlags", int(Dock::Attribute_CanDrag | Dock::Attribute_CanSetting));
            plugin->setProperty("itemKey", "same");
            auto row = new QStandardItem;
            row->setData(QVariant::fromValue(plugin), Qt::UserRole);
            tray.appendRow(row);
        }
        dock::TrayService service;
        service.setOrderModel(&order);
        service.setTrayPluginModel(&tray);
        service.setQuickPluginModel(&tray);
        QCOMPARE(service.dockItemInfos().size(), 2);
        QSignalSpy changed(&service, &dock::TrayService::pluginVisibleChanged);
        QSignalSpy plugins(&service, &dock::TrayService::pluginsChanged);
        service.setItemOnDock("Dock_Quick_Plugins", "same", true);
        QVERIFY(!order.isDisplayedSurface(id));
        tray.removeRow(3);
        service.setItemOnDock("unknown", "same", true);
        QCOMPARE(changed.size(), 0);
        service.setItemOnDock("Dock_Quick_Plugins", "same", true);
        service.setItemOnDock("Dock_Quick_Plugins", "same", true);
        service.emitPluginsChanged();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(plugins.size(), 1);
        QVERIFY(order.isDisplayedSurface(id));
        QVERIFY(service.dockItemInfos().first().visible);
    }

    void dragAndStash()
    {
        TraySortOrderModel order;
        const QString id = "network-test::tray";
        const QString blocked = "restricted::tray";
        const QString quick = "internal/action-toggle-quick-settings";
        publish(order, {surface(id), surface(blocked, {"pinned"})});
        QSignalSpy changed(&order, &TraySortOrderModel::surfaceVisibilityChanged);
        QVERIFY(!order.dropToDockTray(blocked, position(order, quick), true));
        QVERIFY(!order.dropToDockTray(id, -1, true));
        QVERIFY(!order.dropToDockTray("offline::missing", position(order, quick), true));
        QVERIFY(!order.isDisplayedSurface(blocked));
        QCOMPARE(changed.size(), 0);
        order.setDockVisible(id, false);
        QVERIFY(!order.dropToDockTray(id, position(order, quick), true));
        QVERIFY(!order.isDisplayedSurface(id));
        order.setDockVisible(id, true);
        QVERIFY(order.dropToDockTray(id, position(order, quick), true));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(order.sectionForSurface(id), "pinned");
        QVERIFY(order.dropToStashTray(id, 0, false));
        QVERIFY(!order.dropToStashTray(id, 0, false));
        QCOMPARE(position(order, id), 0);
        QCOMPARE(order.getModelIndexByVisualIndex(0).data(TraySortOrderModel::SurfaceIdRole).toString(),
                 "internal/action-show-stash");
        order.setSurfaceVisible(id, false);
        QCOMPARE(position(order, id), -1);
        order.setSurfaceVisible(id, true);
        QCOMPARE(position(order, id), 0);
        order.setDockVisible(id, false);
        QCOMPARE(position(order, id), -1);
    }

    void interruptedMove()
    {
        const QString id = "conflict::tray";
        TraySortOrderModel order;
        publish(order, {surface(id)});
        auto config = order.m_dconfig.get();
        QSignalSpy writes(config, &Dtk::Core::DConfig::valueChanged);
        const auto normal = order.visualOrder(false);
        QVERIFY(order.visualOrder(true).contains("internal/action-show-stash"));
        QCOMPARE(order.visualOrder(false), normal);
        publish(order, {});
        publish(order, {surface(id)});
        QCOMPARE(writes.size(), 0);

        // A concurrent writer changes the source after the destination was
        // written. The second step must abort without overwriting that edit.
        bool injected = false;
        connect(config, &Dtk::Core::DConfig::valueChanged, &order, [&](const QString &key) {
            if (injected || key != "pinnedSurfaceIds")
                return;
            injected = true;
            auto source = config->value("collapsableSurfaceIds").toStringList();
            source.append("offline::concurrent");
            config->setValue("collapsableSurfaceIds", source);
        });
        QVERIFY(!order.dropOnSurface(id, "internal/action-toggle-quick-settings", true));
        QVERIFY(injected);
        QVERIFY(order.sectionForSurface(id) == "collapsable");
        QVERIFY(!order.isDisplayedSurface(id));
        QVERIFY(!config->value("pinnedSurfaceIds").toStringList().contains(id));
        QVERIFY(config->value("collapsableSurfaceIds").toStringList().contains("offline::concurrent"));
    }

    void offlineOrder()
    {
        const QString first = "order::first", middle = "order::offline", last = "order::last";
        const QString quick = "internal/action-toggle-quick-settings";
        const QList<QVariantMap> all{surface(first), surface(middle), surface(last)};
        {
            TraySortOrderModel order;
            publish(order, all);
            for (const auto &id : {first, middle, last})
                QVERIFY(order.dropToDockTray(id, position(order, quick), true));
            publish(order, {surface(first), surface(last)});
            QVERIFY(!order.dropToDockTray(first, position(order, first), true));
        }
        TraySortOrderModel restart;
        publish(restart, {surface(last), surface(first), surface(middle)});
        QCOMPARE(restart.sectionForSurface(middle), "pinned");
        QVERIFY(position(restart, first) < position(restart, middle));
        QVERIFY(position(restart, middle) < position(restart, last));
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir dir;
    const auto configs = dir.filePath("configs/org.deepin.dde.shell");
    if (!dir.isValid() || !QDir().mkpath(configs)
        || !QFile::copy(TRAY_CONFIG, configs + "/org.deepin.ds.dock.tray.json"))
        return 1;
    for (auto key : {"XDG_RUNTIME_DIR", "HOME", "DSG_DATA_DIRS", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"})
        qputenv(key, dir.path().toUtf8());
    QCoreApplication app(argc, argv);
    TrayServiceTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "trayservicetests.moc"
