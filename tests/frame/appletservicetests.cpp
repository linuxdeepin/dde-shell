// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "applet.h"
#include "appletloader.h"
#include "appletmanager.h"
#include "containment.h"
#include "pluginloader.h"
#include "qmlengine.h"
#include "servicefixture.h"

#include <QtTest>
#include <memory>

using namespace ds;

class AppletServiceTest : public QObject
{
    Q_OBJECT

    QTemporaryDir packages;
    const QString plugin = QStringLiteral("org.deepin.ds.test.service");

    DContainment *root() const
    {
        return qobject_cast<DContainment *>(DPluginLoader::instance()->rootApplet());
    }

    void writeFile(const QString &path, const QByteArray &content)
    {
        QFile file(packages.filePath(path));
        QVERIFY(QDir().mkpath(QFileInfo(file).absolutePath()));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(content), content.size());
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(packages.isValid());
        writeFile("metadata.json", R"({"Plugin":{
            "Id":"org.deepin.ds.test.service", "ServiceUrl":"Shared.qml", "Url":"View.qml"
        }})");
        writeFile("Shared.qml", R"(import QtQuick
            import org.deepin.ds 1.0
            ServiceItem {
                readonly property string owner: Service.pluginId
                Component.onCompleted: objectName = qsTranslate("Fixture", "Ready")
            })");
        writeFile("View.qml", R"(import QtQuick
            import org.deepin.ds 1.0
            Item { readonly property QtObject sharedRoot: Service.rootObject })");
        writeFile("child/metadata.json", R"({"Plugin":{
            "Id":"test.child", "Parent":"org.deepin.ds.test.service", "ServiceUrl":"Child.qml"
        }})");
        writeFile("child/Child.qml", R"(import QtQuick
            import org.deepin.ds 1.0
            ServiceItem { readonly property QtObject parentRoot: Service.parentService.rootObject })");
        writeFile("broken/metadata.json", R"({"Plugin":{"Id":"test.broken","ServiceUrl":"Missing.qml"}})");
        writeFile("a/metadata.json", R"({"Plugin":{"Id":"test.a","Parent":"test.b"}})");
        writeFile("b/metadata.json", R"({"Plugin":{"Id":"test.b","Parent":"test.a"}})");
        writeFile("retry/metadata.json", R"({"Plugin":{"Id":"test.retry"}})");
        QVERIFY(QDir(packages.path()).mkdir("translations"));
        const auto locale = QLocale::system().name();
        QVERIFY(QFile::copy(SERVICE_QM, packages.filePath("translations/" + plugin + "_" + locale + ".qm")));
        qputenv("DDE_SHELL_PACKAGE_PATH", packages.path().toUtf8());
        qputenv("DDE_SHELL_PLUGIN_PATH", QCoreApplication::applicationDirPath().toUtf8());
    }

    void init()
    {
        serviceFixture() = {};
    }

    void targetChanges()
    {
        auto loader = DPluginLoader::instance();
        QObject owner;
        auto service = loader->createService(loader->plugin("test.child"), &owner);
        QVERIFY(service);
        QSignalSpy changed(service, &DAppletService::targetsChanged);
        const DAppletData defaultTarget("test.child");
        QCOMPARE(service->targets().size(), 1);
        QCOMPARE(service->targets().first().toMap(), defaultTarget.toMap());
        service->setTargets({defaultTarget});
        QCOMPARE(changed.count(), 0);

        DAppletData target({{"PluginId", "test.child"}, {"Id", "A"}, {"Live", true}});
        service->setTargets({target});
        QCOMPARE(changed.count(), 1);
        service->setTargets({target});
        QCOMPARE(changed.count(), 1);
        target.setId("B");
        auto snapshot = service->targets();
        QCOMPARE(snapshot.first().id(), QStringLiteral("A"));
        snapshot.first().setId("C");
        QCOMPARE(service->targets().first().id(), QStringLiteral("A"));
        QCOMPARE(changed.count(), 1);

        DAppletData updated({{"PluginId", "test.child"}, {"Id", "A"}, {"Live", false}});
        service->setTargets({updated});
        QCOMPARE(changed.count(), 2);
        QCOMPARE(service->targets().first().toMap(), updated.toMap());
        service->setTargets({});
        QVERIFY(service->targets().isEmpty());
        QCOMPARE(changed.count(), 3);
        service->setTargets({});
        QCOMPARE(changed.count(), 3);
    }

    void sharedService()
    {
        auto loader = DPluginLoader::instance();
        DAppletManager manager(root(), {DAppletData(plugin)});
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        QPointer<DAppletService> child = tree->loadService("test.child");
        QVERIFY(child);
        QVERIFY(child->rootObject());
        auto service = child->parentService();
        QVERIFY(service);
        QCOMPARE(child->parent(), tree);
        QCOMPARE(service->parent(), tree);
        QCOMPARE(tree->loadService(plugin), service);
        QVERIFY(!service->parentService());
        QPointer<QObject> root = service->rootObject();
        QVERIFY(root);
        QCOMPARE(root->property("owner").toString(), plugin);
        QCOMPARE(child->rootObject()->property("parentRoot").value<QObject *>(), root.data());

        for (int i = 0; i < 2; ++i) {
            std::unique_ptr<DApplet> applet(loader->loadApplet(DAppletData(plugin), service));
            QVERIFY(applet);
            QCOMPARE(applet->service(), service);
            DQmlEngine engine(applet.get(), nullptr);
            QSignalSpy created(&engine, &DQmlEngine::createFinished);
            QVERIFY(engine.create());
            QTRY_COMPARE(created.count(), 1);
            std::unique_ptr<QObject> view(engine.rootObject());
            engine.completeCreate();
            QVERIFY(view);
            QCOMPARE(view->property("sharedRoot").value<QObject *>(), root.data());
        }
        QVERIFY(root);
        bool parentAlive = false;
        connect(child, &QObject::destroyed, this, [&] {
            parentAlive = !root.isNull();
        });
        manager.destroy();
        QVERIFY(parentAlive);
        QVERIFY(!child && !root);
        QCOMPARE(serviceFixture().events, QStringList({"load", "init", "destroy"}));
    }

    void failedInitializationCanRetry()
    {
        DAppletManager manager(root(), {DAppletData(plugin)});
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        serviceFixture().failLoad = true;
        QVERIFY(!tree->loadService(plugin));
        QVERIFY(!tree->service(plugin));
        serviceFixture().failLoad = false;
        serviceFixture().failInit = true;
        QVERIFY(!tree->loadService(plugin));
        QVERIFY(!tree->service(plugin));
        serviceFixture().failInit = false;
        auto service = tree->loadService(plugin);
        QVERIFY(service);
        std::unique_ptr<DApplet> applet(DPluginLoader::instance()->loadApplet(DAppletData(plugin), service));
        QVERIFY(applet && applet->service());
        applet.reset();
        manager.destroy();
        QCOMPARE(serviceFixture().events, QStringList({"load", "destroy", "load", "init", "destroy", "load", "init", "destroy"}));
    }

    void invalidService()
    {
        QPointer<DContainment> container = root();
        DAppletLoader broken(container, "test.broken");
        QVERIFY(!broken.loadService("test.broken"));
        QVERIFY(!broken.service("test.broken"));
        DAppletLoader tree(container, "test.b");
        QVERIFY(!tree.loadService("test.a"));
        QVERIFY(!tree.service("test.a"));
        QVERIFY(!tree.service("test.b"));

        writeFile("b/metadata.json", R"({"Plugin":{"Id":"test.b"}})");
        DPluginLoader::instance()->addPackageDir(packages.filePath("b"));
        QPointer<DAppletService> service = tree.loadService("test.a");
        QVERIFY(service && service->parentService());
        QCOMPARE(service->parentService()->pluginId(), QStringLiteral("test.b"));
        tree.destroy();
        QVERIFY(!service);
        QVERIFY(container);
        DPluginLoader::instance()->destroy();
    }

    void failedFactoryCanRetry()
    {
        const QString id = QStringLiteral("test.retry");
        const auto name = id + ".so";
        writeFile("invalid/" + name, "invalid library");
        QVERIFY(QDir(packages.path()).mkdir("valid"));
        QVERIFY(QFile::link(QCoreApplication::applicationDirPath() + "/" + plugin + ".so", packages.filePath("valid/" + name)));
        auto loader = DPluginLoader::instance();
        DAppletManager manager(root(), {DAppletData(id)});
        auto tree = manager.loader(id);
        QVERIFY(tree);
        loader->addPluginDir(packages.filePath("invalid"));
        QVERIFY(!tree->loadService(id));
        QVERIFY(!tree->service(id));
        loader->addPluginDir(packages.filePath("valid"));
        QVERIFY(tree->loadService(id));
        QCOMPARE(serviceFixture().events, QStringList({"load", "init"}));
        manager.destroy();
    }

    void translationBeforeFirstInstance()
    {
        auto container = root();
        QVERIFY(container);
        DAppletManager manager(container, {DAppletData(plugin)});
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        manager.start();
        QTRY_VERIFY(tree->service(plugin));
        QVERIFY(container->applets().isEmpty());
        auto view = tree->service(plugin)->rootObject();
        QVERIFY(view);
        QCOMPARE(view->objectName(), QStringLiteral("就绪"));
        manager.destroy();
    }

    void loaderDestructorLeavesRootIntact()
    {
        QPointer<DApplet> applet;
        {
            DPluginLoader loader;
            applet = loader.rootApplet();
            QVERIFY(applet);
        }
        QVERIFY(applet);
        delete applet.data();
    }

    void explicitShutdownReleasesLiveTrees()
    {
        QPointer<DContainment> container = root();
        DAppletManager manager(container, {DAppletData(plugin)});
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        QPointer<DAppletService> service = tree->loadService(plugin);
        QVERIFY(container && service);
        QPointer<QObject> view = service->rootObject();
        QVERIFY(view);
        QCOMPARE(serviceFixture().events, QStringList({"load", "init"}));
        manager.destroy();
        QVERIFY(!container && !service && !view);
    }
};

QTEST_MAIN(AppletServiceTest)
#include "appletservicetests.moc"
