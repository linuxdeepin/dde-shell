// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletbridge.h"
#include "appletconfigmanager.h"
#include "appletloader.h"
#include "appletmanager.h"
#include "containment.h"
#include "pluginloader.h"
#include "qmlengine.h"
#include "servicefixture.h"

#include <QQmlComponent>
#include <QTemporaryDir>
#include <QtTest>

class MultiTargetTest : public QObject
{
    Q_OBJECT
    QTemporaryDir packages;
    const QString plugin = QStringLiteral("org.deepin.ds.test.service");
    const QString childPlugin = QStringLiteral("org.deepin.ds.test.child");

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(packages.isValid());
        QFile metadata(packages.filePath("metadata.json"));
        QVERIFY(metadata.open(QIODevice::WriteOnly));
        metadata.write(R"({"Plugin":{"Version":"1.0","Id":"org.deepin.ds.test.service","Url":"Applet.qml","ServiceUrl":"Service.qml"}})");
        metadata.close();
        QFile qml(packages.filePath("Service.qml"));
        QVERIFY(qml.open(QIODevice::WriteOnly));
        qml.write(R"(import QtQuick
            import org.deepin.ds 1.0
            ServiceItem {
                id: root
                readonly property string owner: Service.pluginId
                property int starts: 0
                ServiceItem {
                    Component.onCompleted: if (Service.pluginId === root.owner) ++root.starts
                }
            })");
        qml.close();
        QFile applet(packages.filePath("Applet.qml"));
        QVERIFY(applet.open(QIODevice::WriteOnly));
        applet.write(R"(import QtQuick
            import org.deepin.ds 1.0
            Item { readonly property QtObject sharedRoot: Service.rootObject })");
        applet.close();

        QVERIFY(QDir(packages.path()).mkdir("child"));
        QFile childMetadata(packages.filePath("child/metadata.json"));
        QVERIFY(childMetadata.open(QIODevice::WriteOnly));
        childMetadata.write(R"({"Plugin":{"Version":"1.0","Id":"org.deepin.ds.test.child","Parent":"org.deepin.ds.test.service"}})");
        childMetadata.close();

        QVERIFY(QDir(packages.path()).mkdir("extra"));
        QFile extra(packages.filePath("extra/metadata.json"));
        QVERIFY(extra.open(QIODevice::WriteOnly));
        extra.write(R"({"Plugin":{"Id":"test.extra","Parent":"org.deepin.ds.test.service"}})");
        extra.close();

        QVERIFY(QDir(packages.path()).mkdir("other"));
        QFile other(packages.filePath("other/metadata.json"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write(R"({"Plugin":{"Id":"test.other"}})");
        other.close();

        QVERIFY(QDir(packages.path()).mkdir("cycle"));
        QFile cycle(packages.filePath("cycle/metadata.json"));
        QVERIFY(cycle.open(QIODevice::WriteOnly));
        cycle.write(R"({"Plugin":{"Id":"test.cycle","Parent":"test.cycle"}})");
        cycle.close();

        qputenv("DDE_SHELL_PACKAGE_PATH", packages.path().toUtf8());
        qputenv("DDE_SHELL_PLUGIN_PATH", QCoreApplication::applicationDirPath().toUtf8());
    }

    void init()
    {
        serviceFixture() = {};
    }

    void removeBeforeExec()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        serviceFixture().initialTargets = {ds::DAppletData(plugin)};
        ds::DAppletManager manager(root, {ds::DAppletData(plugin)});
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        tree->prepare();
        QCOMPARE(root->applets().size(), 1);
        QPointer<ds::DApplet> applet = root->applets().first();
        tree->service(plugin)->setTargets({});
        QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!applet);
        tree->exec();
        QVERIFY(root->applets().isEmpty());
        manager.destroy();
    }

    void removeWhileLoading()
    {
        // A cached component can finish synchronously when another test ran first.
        ds::DQmlEngine().engine()->clearComponentCache();
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        ds::DAppletManager manager(root, {ds::DAppletData(plugin)});
        manager.start();
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        auto service = qobject_cast<TestService *>(tree->service(plugin));
        QVERIFY(service);
        service->addTarget("A");
        QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        auto applet = root->applet("A");
        QVERIFY(applet);
        auto engine = applet->findChild<ds::DQmlEngine *>();
        QVERIFY(engine);
        QSignalSpy created(engine, &ds::DQmlEngine::createFinished);
        QCoreApplication::sendPostedEvents(engine, QEvent::MetaCall);
        auto component = engine->findChild<QQmlComponent *>();
        QVERIFY(component && component->isLoading());
        // Finish the asynchronous load after invalidation, before removeApplet() posts deleteLater().
        QSignalSpy status(component, &QQmlComponent::statusChanged);
        connect(applet, &ds::DApplet::aboutToRemove, this, [&] {
            QVERIFY(status.wait());
            QVERIFY(component->isReady());
            QVERIFY(!engine->rootObject());
        });
        service->removeTarget("A");
        QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        QVERIFY(root->applets().isEmpty());
        QCOMPARE(status.count(), 1);
        QCOMPARE(created.count(), 0);
        manager.destroy();
    }

    void serviceTargetsAndConfig()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        ds::DAppletManager manager(root, {ds::DAppletData(plugin)});
        ds::AppletConfigManager config;
        connect(&config, &ds::AppletConfigManager::appletEnabledChanged, &manager, &ds::DAppletManager::setEnabled);
        Q_EMIT config.appletEnabledChanged(plugin, false);
        manager.start();
        QVERIFY(root->applets().isEmpty());
        QVERIFY(serviceFixture().events.isEmpty());
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        Q_EMIT config.appletEnabledChanged(plugin, true);
        QTRY_VERIFY(tree->service(plugin));
        QPointer<TestService> service = qobject_cast<TestService *>(tree->service(plugin));
        QVERIFY(service && service->rootObject());
        QPointer<QObject> serviceRoot = service->rootObject();
        ds::DAppletBridge bridge(plugin);
        QVERIFY(root->applets().isEmpty());
        QVERIFY(!bridge.service());
        service->addTarget("A");
        service->addTarget("B");
        QTRY_COMPARE(root->applets().size(), 2);
        QPointer<ds::DContainment> a = qobject_cast<ds::DContainment *>(root->applet("A"));
        QPointer<ds::DApplet> b = root->applet("B");
        QVERIFY(a && b);
        QTRY_VERIFY(a->rootObject() && b->rootObject());
        QPointer<QObject> view = a->rootObject();
        QPointer<ds::DApplet> child = a->applets().value(0);
        QVERIFY(child);
        QPointer<ds::DAppletService> childService = child->service();
        QVERIFY(childService && childService->parentService() == service);
        QStringList released;
        QObject observer;
        auto recordRelease = [&](QObject *object, const QString &name) {
            connect(object, &QObject::destroyed, &observer, [name, &released] {
                released.append(name);
            });
        };
        recordRelease(child, "child");
        recordRelease(view, "view");
        recordRelease(a, "applet");
        recordRelease(childService, "childService");
        recordRelease(serviceRoot, "serviceRoot");
        recordRelease(service, "service");
        service->removeTarget("A");
        QTRY_VERIFY(!a);
        QCOMPARE(released, QStringList({"child", "view", "applet"}));
        QCOMPARE(bridge.service(), service.data());
        QCOMPARE(root->applet("B"), b.data());
        service->addTarget("A");
        QTRY_VERIFY(root->applet("A"));
        QCOMPARE(root->applet("A")->service(), service.data());
        QCOMPARE(root->applet("B"), b.data());

        Q_EMIT config.appletEnabledChanged(plugin, false);
        QTRY_VERIFY(root->applets().isEmpty() && !b);
        QVERIFY(service && serviceRoot && childService);
        QVERIFY(!bridge.service());
        service->removeTarget("B");
        service->addTarget("C");
        QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        QVERIFY(root->applets().isEmpty());
        Q_EMIT config.appletEnabledChanged(plugin, true);
        QTRY_COMPARE(root->applets().size(), 2);
        QVERIFY(root->applet("A") && root->applet("C"));
        QCOMPARE(tree->service(plugin), service.data());
        service->removeTarget("A");
        service->removeTarget("C");
        QTRY_VERIFY(root->applets().isEmpty());
        QCOMPARE(service->rootObject(), serviceRoot.data());
        QCOMPARE(serviceFixture().events, QStringList({"load", "init"}));
        manager.destroy();
        QCOMPARE(released, QStringList({"child", "view", "applet", "childService", "serviceRoot", "service"}));
        QCOMPARE(serviceFixture().events, QStringList({"load", "init", "destroy"}));
    }

    void explicitChildOnly()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        serviceFixture().initialTargets = {ds::DAppletData(plugin)};
        ds::DAppletManager manager(root, {ds::DAppletData(childPlugin), ds::DAppletData("test.cycle")});
        auto tree = manager.loader(childPlugin);
        QVERIFY(tree);
        QCOMPARE(manager.loader(plugin), tree);
        QCOMPARE(manager.loader("test.extra"), tree);
        QVERIFY(!manager.loader("test.other"));
        QVERIFY(!manager.loader("test.cycle"));
        manager.start();
        QTRY_COMPARE(root->applets().size(), 1);
        QCOMPARE(root->applets().first()->pluginId(), childPlugin);
        QVERIFY(tree->service(plugin));
        QVERIFY(!tree->service("test.extra"));
        manager.destroy();
    }

    void peerVisibleDuringInit()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        serviceFixture().initialTargets = {ds::DAppletData(plugin)};
        ds::DAppletManager manager(root, {ds::DAppletData(plugin), ds::DAppletData("test.other")});
        manager.start();
        QCOMPARE(root->applets().size(), 2);
        QVERIFY(serviceFixture().peerVisibleAtInit);
        manager.destroy();
    }

    void independentTrees()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        ds::DAppletData child({{"PluginId", childPlugin}, {"Id", "child"}});
        ds::DAppletData sibling({{"PluginId", "test.extra"}, {"Id", "sibling"}});
        ds::DAppletData other({{"PluginId", "test.other"}, {"Id", "other"}});
        ds::DAppletManager manager(root, {child, other, sibling});
        auto tree = manager.loader(childPlugin);
        auto otherTree = manager.loader(other.pluginId());
        QVERIFY(tree && otherTree && tree != otherTree);
        QCOMPARE(manager.loader(sibling.pluginId()), tree);
        manager.start();
        QTRY_COMPARE(root->applets().size(), 3);
        auto first = root->applet("child");
        auto second = root->applet("sibling");
        auto independent = root->applet("other");
        QVERIFY(first && second && independent);
        auto parent = tree->service(plugin);
        QVERIFY(parent && first->service() && second->service());
        QCOMPARE(first->service()->parentService(), parent);
        QCOMPARE(second->service()->parentService(), parent);
        QCOMPARE(serviceFixture().events, QStringList({"load", "init"}));
        QPointer<ds::DAppletService> otherService = independent->service();
        QVERIFY(otherService);
        QCOMPARE(otherService->parent(), otherTree);
        QVERIFY(!tree->loadService(other.pluginId()));
        QVERIFY(!tree->service(other.pluginId()));
        QVERIFY(!otherTree->service(plugin));

        manager.setEnabled(childPlugin, false);
        QTRY_VERIFY(!root->applet("child"));
        QCOMPARE(root->applet("sibling"), second);
        QCOMPARE(root->applet("other"), independent);
        manager.setEnabled(other.pluginId(), false);
        QTRY_VERIFY(!root->applet("other"));
        QCOMPARE(root->applet("sibling"), second);
        manager.setEnabled(other.pluginId(), true);
        QTRY_VERIFY(root->applet("other"));
        QCOMPARE(root->applet("other")->service(), otherService.data());
        QCOMPARE(root->applet("sibling"), second);
        QPointer<ds::DApplet> liveSibling = second;
        QPointer<ds::DApplet> liveOther = root->applet("other");
        auto verifyInstancesReleased = [liveSibling, liveOther] {
            QVERIFY(!liveSibling && !liveOther);
        };
        connect(parent, &QObject::destroyed, this, verifyInstancesReleased);
        connect(otherService, &QObject::destroyed, this, verifyInstancesReleased);
        manager.destroy();
        QVERIFY(!otherService);
        QCOMPARE(serviceFixture().events, QStringList({"load", "init", "destroy"}));
    }

    void snapshots()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        ds::DAppletData declaration(plugin);
        ds::DAppletData left(childPlugin);
        left.setId("left");
        ds::DAppletData right(childPlugin);
        right.setId("right");
        declaration.setGroupList({left, right});
        ds::DAppletManager manager(root, {declaration});
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        QCOMPARE(manager.loader(childPlugin), tree);
        QPointer<ds::DAppletService> child = tree->loadService(childPlugin);
        QVERIFY(child && child->parentService());
        QCOMPARE(child->parentService()->pluginId(), plugin);
        manager.start();
        manager.setEnabled("test.cycle", false);
        QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        QVERIFY(root->applets().isEmpty());
        auto service = tree->service(plugin);
        QVERIFY(service);
        QVERIFY(!service->parentService());
        QCOMPARE(child->parentService(), service);
        QPointer<QObject> serviceRoot = service->rootObject();
        QVERIFY(serviceRoot);
        QCOMPARE(serviceRoot->parent(), service);
        QCOMPARE(serviceRoot->metaObject()->indexOfProperty("service"), -1);
        QCOMPARE(serviceRoot->property("owner").toString(), plugin);

        auto publish = [&](const QStringList &ids) {
            QList<ds::DAppletData> targets;
            for (const auto &id : ids) {
                ds::DAppletData data(plugin);
                if (!id.isEmpty())
                    data.setId(id);
                targets.append(data);
            }
            service->setTargets(targets);
            QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        };
        publish({"A", "B"});
        QTRY_COMPARE(root->applets().size(), 2);
        auto first = root->applet("A");
        auto second = root->applet("B");
        QVERIFY(first && second && first != second);
        QCOMPARE(first->service(), service);
        QCOMPARE(second->service(), service);
        for (auto instance : {first, second}) {
            QTRY_VERIFY(instance->rootObject());
            QCOMPARE(instance->rootObject()->property("sharedRoot").value<QObject *>(), serviceRoot.data());
        }
        auto firstContainer = qobject_cast<ds::DContainment *>(first);
        auto secondContainer = qobject_cast<ds::DContainment *>(second);
        QVERIFY(firstContainer && secondContainer);
        QCOMPARE(firstContainer->applets().size(), 2);
        QCOMPARE(secondContainer->applets().size(), 2);
        auto firstChild = firstContainer->applet("left");
        auto secondChild = secondContainer->applet("left");
        QVERIFY(firstChild && secondChild && firstChild != secondChild);
        auto sibling = secondContainer->applet("right");
        QVERIFY(sibling);
        child->setTargets({ds::DAppletData({{"PluginId", childPlugin}, {"Live", true}})});
        QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        QVERIFY(firstChild->appletData().value("Live").toBool());
        QVERIFY(secondChild->appletData().value("Live").toBool());
        QCOMPARE(secondContainer->applet("left"), secondChild);
        QCOMPARE(secondContainer->applet("right"), sibling);
        QCOMPARE(firstChild->service(), child.data());
        QCOMPARE(secondChild->service(), child.data());
        QSignalSpy removing(first, &ds::DApplet::aboutToRemove);
        publish({"A", "B"});
        QCOMPARE(root->applet("A"), first);
        QCOMPARE(root->applet("B"), second);

        // Invalid snapshots cannot retire healthy panels.
        publish({"B", "B"});
        publish({"B", ""});
        QCOMPARE(root->applets().size(), 2);
        QCOMPARE(root->applet("A"), first);
        QCOMPARE(removing.count(), 0);

        QPointer<ds::DApplet> retiring = first;
        QPointer<QObject> view = first->rootObject();
        bool contextAlive = false;
        connect(view, &QObject::destroyed, retiring, [&] {
            contextAlive = retiring && retiring->parentApplet() == root;
        });
        publish({"B", "C"});
        QVERIFY(root->applet("C"));
        QCOMPARE(removing.count(), 1);
        QVERIFY(!root->applet("A"));
        QCOMPARE(root->applet("B"), second);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!view && !retiring);
        QVERIFY(contextAlive);
        manager.setEnabled(child->pluginId(), false);
        QTRY_VERIFY(secondContainer->applets().isEmpty());
        manager.setEnabled(child->pluginId(), true);
        QTRY_COMPARE(secondContainer->applets().size(), 2);
        QCOMPARE(secondContainer->applets().first()->service(), child.data());
        manager.setEnabled(plugin, false);
        QTRY_VERIFY(root->applets().isEmpty());
        manager.setEnabled(plugin, true);
        QTRY_COMPARE(root->applets().size(), 2);
        QCOMPARE(tree->service(plugin), service);
        publish({});
        QTRY_VERIFY(root->applets().isEmpty());
        QCOMPARE(service->rootObject(), serviceRoot.data());
        QCOMPARE(serviceRoot->property("starts").toInt(), 1);
        publish({""});
        QTRY_COMPARE(root->applets().size(), 1);
        auto single = root->applets().first();
        const auto generatedId = single->id();
        QVERIFY(!generatedId.isEmpty());
        service->setTargets({ds::DAppletData({{"PluginId", plugin}, {"Live", true}})});
        QCoreApplication::sendPostedEvents(tree, QEvent::MetaCall);
        QCOMPARE(root->applet(generatedId), single);
        QVERIFY(single->appletData().value("Live").toBool());
        QCOMPARE(service->rootObject(), serviceRoot.data());
        // Retire a new instance before its queued QML creation starts.
        auto engine = single->findChild<ds::DQmlEngine *>();
        QVERIFY(engine);
        QSignalSpy created(engine, &ds::DQmlEngine::createFinished);
        publish({});
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QCOMPARE(created.count(), 0);
        QVERIFY(!engine->findChild<QQmlComponent *>());
        QVERIFY(!engine->rootObject());
        manager.destroy();
        QVERIFY(!serviceRoot);
        QVERIFY(!child);
    }
    void matchDeclarationsById()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        ds::DAppletData a({{"PluginId", plugin}, {"Id", "A"}, {"Saved", "alpha"}});
        ds::DAppletData b({{"PluginId", plugin}, {"Id", "B"}, {"Saved", "beta"}});
        for (auto id : {"B", "A", "C"})
            serviceFixture().initialTargets.append(ds::DAppletData({{"PluginId", plugin}, {"Id", id}, {"Live", true}}));

        ds::DAppletManager manager(root, {a, b});
        manager.start();
        QTRY_COMPARE(root->applets().size(), 3);
        for (auto id : {"A", "B", "C"}) {
            QVERIFY(root->applet(id));
            QVERIFY(root->applet(id)->appletData().value("Live").toBool());
        }
        QCOMPARE(root->applet("A")->appletData().value("Saved").toString(), QStringLiteral("alpha"));
        QCOMPARE(root->applet("B")->appletData().value("Saved").toString(), QStringLiteral("beta"));
        QVERIFY(!root->applet("C")->appletData().value("Saved").isValid());
        manager.destroy();
    }

    void updateGroupInPlace()
    {
        auto root = qobject_cast<ds::DContainment *>(ds::DPluginLoader::instance()->rootApplet());
        QVERIFY(root);
        ds::DAppletManager manager(root, {ds::DAppletData(plugin)});
        auto tree = manager.loader(plugin);
        QVERIFY(tree);
        auto service = tree->loadService(plugin);
        QVERIFY(service);
        manager.start();
        auto publish = [&](const QList<ds::DAppletData> &group) {
            ds::DAppletData target(plugin);
            target.setId("A");
            target.setGroupList(group);
            service->setTargets({target});
        };
        ds::DAppletData left({{"PluginId", childPlugin}, {"Id", "left"}});
        ds::DAppletData right({{"PluginId", childPlugin}, {"Id", "right"}});
        ds::DAppletData keep({{"PluginId", childPlugin}, {"Id", "keep"}});
        ds::DAppletData extra({{"PluginId", "test.extra"}, {"Id", "extra"}});
        publish({left, keep, extra});
        QTRY_VERIFY(root->applet("A"));
        auto parent = qobject_cast<ds::DContainment *>(root->applet("A"));
        QVERIFY(parent);
        QTRY_COMPARE(parent->applets().size(), 3);
        auto unchanged = parent->applet("keep");
        QVERIFY(unchanged && parent->applet("left") && parent->applet("extra"));

        publish({right, keep});
        QTRY_VERIFY(parent->applet("right"));
        QCOMPARE(root->applet("A"), parent);
        QCOMPARE(parent->applet("keep"), unchanged);
        QVERIFY(!parent->applet("left") && !parent->applet("extra"));
        publish({});
        QTRY_VERIFY(parent->applets().isEmpty());
        QCOMPARE(root->applet("A"), parent);
        manager.destroy();
    }
};

QTEST_MAIN(MultiTargetTest)
#include "multitargettests.moc"
