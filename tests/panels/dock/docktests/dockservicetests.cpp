// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletloader.h"
#include "appletmanager.h"
#include "containment.h"
#include "panel.h"
#include "pluginloader.h"
#include "taskmanager/taskpolicy.h"

#include <QAbstractItemModel>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QScopeGuard>
#include <QScreen>
#include <QTemporaryDir>
#include <QtTest>

class DockServiceTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void sharedOrder()
    {
        const QStringList order{"A", "hidden", "B", "C"};
        QCOMPARE(dock::TaskPolicy::mergeOrder(order, {"C", "C", "B", "running", "A"}), QStringList({"C", "hidden", "B", "A"}));
        QCOMPARE(dock::TaskPolicy::mergeOrder(order, {}), order);
    }

    void scopeChanges()
    {
        QCOMPARE(qGuiApp->screens().size(), 3);
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        ds::DAppletData dock(QStringLiteral("org.deepin.ds.dock"));
        // Do not load other Dock children from the installed desktop.
#ifdef TRAY_PACKAGE
        const ds::DAppletData tray(QStringLiteral("org.deepin.ds.dock.tray"));
        dock.setGroupList({tray});
#else
        dock.setGroupList({});
#endif
        ds::DAppletManager manager(root, {dock});
        auto cleanup = qScopeGuard([&] {
            manager.destroy();
        });
        auto loader = manager.loader(dock.pluginId());
        QVERIFY(loader);
        manager.start();
        QCOMPARE(root->applets().size(), 1);
        auto service = loader->service(dock.pluginId());
        QVERIFY(service);
        QVERIFY(service->rootObject());
        auto engine = qmlEngine(service->rootObject());
        QVERIFY(engine);
        const int typeId = qmlTypeId("org.deepin.ds.dock", 1, 0, "DockCompositor");
        QPointer<QObject> shared = engine->singletonInstance<QObject *>(typeId);
        QVERIFY(shared);
        QPointer<QObject> compositor = shared->property("compositor").value<QObject *>();
        QPointer<QObject> pluginManager = shared->property("pluginManager").value<QObject *>();
        QVERIFY(compositor && pluginManager);
        QTRY_VERIFY(compositor->property("created").toBool());
        QCOMPARE(shared->property("pluginScale").toInt(), qRound(service->property("outputScale").toReal() * 120));
        auto quickModel = shared->property("quickPluginSurfaces").value<QAbstractItemModel *>();
        QVERIFY(quickModel);
#ifdef TRAY_PACKAGE
        auto singlePanel = qobject_cast<ds::DContainment *>(root->applet("single"));
        QVERIFY(singlePanel);
        QCOMPARE(singlePanel->applets().size(), 1);
        auto trayService = loader->service(tray.pluginId());
        QVERIFY(trayService && trayService->rootObject());
        QCOMPARE(trayService->parentService(), service);
        QCOMPARE(trayService->property("quickPluginModel").value<QAbstractItemModel *>(), quickModel);
        QTRY_VERIFY(trayService->property("orderModel").value<QObject *>());
#endif
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.interface());
        const auto dockName = QStringLiteral("org.deepin.dde.Dock1");
        QTRY_COMPARE(bus.interface()->serviceOwner(dockName).value(), bus.baseService());
        auto request = QDBusMessage::createMethodCall("org.deepin.ds.Dock", "/org/deepin/ds/Dock",
                                                      "org.freedesktop.DBus.Introspectable", "Introspect");
        QDBusReply<QString> reply = bus.call(request);
        QVERIFY(reply.isValid());
        QVERIFY(!reply.value().contains("interface name=\"org.deepin.ds.Dock\""));
        QVERIFY(reply.value().contains("interface name=\"org.deepin.dde.Dock1\""));
        QCOMPARE(service->targets().size(), 1);
        QCOMPARE(service->targets().first().id(), QStringLiteral("single"));
        QSignalSpy changes(service, &ds::DAppletService::targetsChanged);
        auto set = QDBusMessage::createMethodCall("org.deepin.ds.Dock", "/org/deepin/ds/Dock", "org.freedesktop.DBus.Properties", "Set");
        set << QStringLiteral("org.deepin.dde.Dock1") << QStringLiteral("dockDisplayScope") << QVariant::fromValue(QDBusVariant(2));
        QDBusReply<void> written = bus.call(set);
        QVERIFY2(written.isValid(), qPrintable(written.error().message()));
        auto get = QDBusMessage::createMethodCall("org.deepin.ds.Dock", "/org/deepin/ds/Dock", "org.freedesktop.DBus.Properties", "GetAll");
        get << QStringLiteral("org.deepin.dde.Dock1");
        QDBusReply<QVariantMap> policy = bus.call(get);
        QVERIFY2(policy.isValid(), qPrintable(policy.error().message()));
        QCOMPARE(policy.value().value("dockDisplayScope").toInt(), 2);
        QVERIFY(policy.value().contains("showInPrimary"));
        QTRY_COMPARE(service->targets().size(), 2);
        QTRY_COMPARE(root->applets().size(), 2);
#ifdef TRAY_PACKAGE
        for (auto panel : root->applets()) {
            auto container = qobject_cast<ds::DContainment *>(panel);
            QVERIFY(container);
            QCOMPARE(container->applets().size(), 1);
            QCOMPARE(container->applets().first()->service(), trayService);
        }
#endif
        QVERIFY(!root->applet("single"));
        const auto targets = service->targets();
        QVERIFY(targets[0].id() != targets[1].id());
        QVERIFY(targets[0].value("Primary").toBool() != targets[1].value("Primary").toBool());
        for (const auto &target : targets) {
            auto panel = qobject_cast<ds::DPanel *>(root->applet(target.id()));
            QVERIFY(panel);
            auto screen = panel->property("dockScreen").value<QScreen *>();
            QVERIFY(screen);
            const bool primary = target.value("Primary").toBool();
            QCOMPARE(screen->name(), primary ? QStringLiteral("A") : QStringLiteral("B"));
            for (auto output : qGuiApp->screens())
                QCOMPARE(dock::TaskPolicy::belongsToPanel(panel, output), primary == (output->name() != "B"));
        }
        for (int scope : {1, 2, 0}) {
            QVERIFY(service->setProperty("appDisplayScope", scope));
            for (const auto &target : targets) {
                auto panel = qobject_cast<ds::DPanel *>(root->applet(target.id()));
                QVERIFY(panel);
                QVERIFY(panel->metaObject()->indexOfSignal("policyChanged()") >= 0);
                QVERIFY(panel->metaObject()->indexOfMethod("dockPreviewContext()") >= 0);
                const bool primary = target.value("Primary").toBool();
                const dock::TaskPolicy policy(panel);
                QCOMPARE(policy.showAll, scope == 0 || (scope == 1 && primary));
                QCOMPARE(policy.includePinned, primary);
                QCOMPARE(policy.includeGroupMembers, scope == 1);
                QCOMPARE(policy.localOrder, scope == 2);
                QCOMPARE(panel->appletData().value("OutputId").toString(), target.value("OutputId").toString());
            }
        }
        QCOMPARE(changes.size(), 1);
        QVERIFY(!service->property("showInPrimary").toBool());
        service->setProperty("dockDisplayScope", 9);
        QCOMPARE(service->property("dockDisplayScope").toInt(), 2);
        // A legacy write of false must exit all-screens mode even though
        // the old boolean already reads false.
        service->setProperty("showInPrimary", false);
        QTRY_COMPARE(service->targets().size(), 1);
        QTRY_COMPARE(root->applets().size(), 1);
        QPointer<ds::DApplet> single = root->applet("single");
        QVERIFY(single);
        QCOMPARE(service->property("dockDisplayScope").toInt(), 1);
        QCOMPARE(service->targets().first().id(), QStringLiteral("single"));
        service->setProperty("showInPrimary", true);
        QTRY_COMPARE(service->property("dockDisplayScope").toInt(), 0);
        QTRY_VERIFY(service->targets().first().value("Primary").toBool());
        QTRY_VERIFY(single && single->appletData().value("Primary").toBool());
        QCOMPARE(root->applet("single"), single.data());

        // Moving the single panel changes its target data but keeps its identity.
        QCoreApplication::sendPostedEvents(service, QEvent::MetaCall);
        const auto primaryTargets = service->targets();
        auto secondary = targets[0].value("Primary").toBool() ? targets[1] : targets[0];
        secondary.setId(single->id());
        service->setTargets({secondary});
        QCoreApplication::sendPostedEvents(loader, QEvent::MetaCall);
        QVERIFY(single);
        QCOMPARE(single->property("screenName").toString(), QStringLiteral("B"));
        service->setTargets(primaryTargets);
        QCoreApplication::sendPostedEvents(loader, QEvent::MetaCall);
        QVERIFY(single);
        QCOMPARE(single->property("dockScreen").value<QScreen *>(), qGuiApp->primaryScreen());
        QCOMPARE(root->applet("single"), single.data());

        for (int i = 0; i < 100; ++i) {
            service->setProperty("dockDisplayScope", 2);
            QTRY_COMPARE(service->targets().size(), 2);
            QTRY_COMPARE(root->applets().size(), 2);
            const auto panels = root->applets();
            Q_EMIT service->targetsChanged();
            QCoreApplication::sendPostedEvents(loader, QEvent::MetaCall);
            QCOMPARE(root->applets(), panels);
            service->setProperty("dockDisplayScope", i % 2);
            QTRY_COMPARE(service->targets().size(), 1);
            QTRY_COMPARE(root->applets().size(), 1);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCOMPARE(loader->service(dock.pluginId()), service);
        }
        // A service restart must keep the Wayland server and existing plugin surfaces alive.
        QObject surface;
        QVERIFY(QMetaObject::invokeMethod(shared,
                                          "registerDockPluginSurface",
                                          Q_ARG(QVariant, QVariant::fromValue(quickModel)),
                                          Q_ARG(QVariant, QVariant::fromValue(&surface))));
        QCOMPARE(quickModel->rowCount(), 1);
        manager.destroy();
        cleanup.dismiss();
        QTRY_VERIFY(!bus.interface()->isServiceRegistered(dockName).value());
        QVERIFY(shared && compositor && pluginManager);
        QCOMPARE(quickModel->rowCount(), 1);

        auto nextRoot = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(nextRoot);
        ds::DAppletManager next(nextRoot, {dock});
        auto nextCleanup = qScopeGuard([&] {
            next.destroy();
        });
        next.start();
        auto nextLoader = next.loader(dock.pluginId());
        QVERIFY(nextLoader);
        auto nextService = nextLoader->service(dock.pluginId());
        QVERIFY(nextService && nextService->rootObject());
        QTRY_COMPARE(bus.interface()->serviceOwner(dockName).value(), bus.baseService());
        QCOMPARE(qmlEngine(nextService->rootObject()), engine);
        QCOMPARE(engine->singletonInstance<QObject *>(typeId), shared.data());
        QCOMPARE(shared->property("compositor").value<QObject *>(), compositor.data());
        QCOMPARE(shared->property("pluginManager").value<QObject *>(), pluginManager.data());
        QCOMPARE(shared->property("pluginScale").toInt(), qRound(nextService->property("outputScale").toReal() * 120));
        QCOMPARE(shared->property("quickPluginSurfaces").value<QAbstractItemModel *>(), quickModel);
        QCOMPARE(quickModel->rowCount(), 1);
#ifdef TRAY_PACKAGE
        auto nextTray = nextLoader->service(tray.pluginId());
        QVERIFY(nextTray);
        QCOMPARE(nextTray->property("quickPluginModel").value<QAbstractItemModel *>(), quickModel);
#endif
        QVERIFY(QMetaObject::invokeMethod(shared,
                                          "removeDockPluginSurface",
                                          Q_ARG(QVariant, QVariant::fromValue(quickModel)),
                                          Q_ARG(QVariant, QVariant::fromValue(&surface))));
        QCOMPARE(quickModel->rowCount(), 0);
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir dir;
    const auto configs = dir.filePath("configs/org.deepin.dde.shell");
    QFile screens(dir.filePath("screens.json"));
    if (!dir.isValid() || !QDir().mkpath(configs)
        || !QFile::copy(DOCK_SERVICE_QML, dir.filePath("DockService.qml"))
        || !QFile::copy(DOCK_CONFIG, configs + "/org.deepin.ds.dock.json")
        || !screens.open(QIODevice::WriteOnly))
        return 1;
    screens.write(R"({"screens":[{"name":"A","x":0,"y":0,"width":1920,"height":1080},
                                {"name":"mirror","x":0,"y":0,"width":1920,"height":1080},
                                {"name":"B","x":1920,"y":0,"width":1280,"height":720}]})");
    screens.close();
#ifdef TRAY_PACKAGE
    if (!QDir().mkpath(dir.filePath("tray")) || !QFile::copy(TRAY_PACKAGE "/TrayService.qml", dir.filePath("tray/TrayService.qml")))
        return 1;
    QFile trayMetadata(dir.filePath("tray/metadata.json"));
    if (!trayMetadata.open(QIODevice::WriteOnly))
        return 1;
    trayMetadata.write(R"({"Plugin":{"Id":"org.deepin.ds.dock.tray","Version":"1.0","Parent":"org.deepin.ds.dock","ServiceUrl":"TrayService.qml"}})");
    trayMetadata.close();
#endif
    QFile metadata(dir.filePath("metadata.json"));
    if (!metadata.open(QIODevice::WriteOnly))
        return 1;
    metadata.write(R"({"Plugin":{"Id":"org.deepin.ds.dock","Version":"1.0","ServiceUrl":"DockService.qml","ContainmentType":"Panel"}})");
    metadata.close();
    qputenv("DDE_SHELL_PACKAGE_PATH", dir.path().toUtf8());
    qputenv("DDE_SHELL_PLUGIN_PATH", QFileInfo(DOCK_PLUGIN).absolutePath().toUtf8());
    for (auto key : {"XDG_RUNTIME_DIR", "HOME", "DSG_DATA_DIRS", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"})
        qputenv(key, dir.path().toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen:configfile=" + screens.fileName().toUtf8());
    QGuiApplication app(argc, argv);
    DockServiceTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "dockservicetests.moc"
