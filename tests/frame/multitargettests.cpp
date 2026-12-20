// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "containment.h"
#include "appletmanager.h"
#include "pluginloader.h"

#include <QTemporaryDir>
#include <QtTest>

class MultiTargetTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void snapshots()
    {
        QTemporaryDir packages;
        QVERIFY(packages.isValid());
        QFile metadata(packages.filePath("metadata.json"));
        QVERIFY(metadata.open(QIODevice::WriteOnly));
        metadata.write(R"({"Plugin":{"Version":"1.0","Id":"org.deepin.ds.test.targets","ServiceUrl":"Service.qml"}})");
        metadata.close();
        QFile qml(packages.filePath("Service.qml"));
        QVERIFY(qml.open(QIODevice::WriteOnly));
        qml.write(R"(import QtQml
            QtObject {
                readonly property string owner: appletService.pluginId
                property int starts: 0
                Component.onCompleted: ++starts
            })");
        qml.close();

        qputenv("DDE_SHELL_PACKAGE_PATH", packages.path().toUtf8());
        qputenv("DDE_SHELL_PLUGIN_PATH", QCoreApplication::applicationDirPath().toUtf8());
        auto loader = ds::DPluginLoader::instance();
        auto root = qobject_cast<ds::DContainment *>(loader->rootApplet());
        QVERIFY(root);
        const QString plugin = QStringLiteral("org.deepin.ds.test.targets");
        const ds::DAppletData declaration(plugin);
        int creates = 0;
        ds::DAppletManager manager(root, [&](ds::DContainment *parent, const ds::DAppletData &data) {
            ++creates;
            return loader->reconcile(parent, data);
        });
        manager.compose({declaration});
        QCOMPARE(creates, 1);
        QVERIFY(root->applets().isEmpty());
        auto service = loader->service(plugin);
        QVERIFY(service);
        QPointer<QObject> serviceRoot = service->rootObject();
        QVERIFY(serviceRoot);
        QCOMPARE(serviceRoot->property("owner").toString(), plugin);

        service->setProperty("ids", QStringList{"A", "B"});
        QCOMPARE(loader->reconcile(root, declaration).size(), 2);
        auto first = root->applet("A");
        auto second = root->applet("B");
        QVERIFY(first && second && first != second);
        QCOMPARE(first->service(), service);
        QCOMPARE(second->service(), service);
        QSignalSpy removing(first, &ds::DApplet::aboutToRemove);
        QVERIFY(loader->reconcile(root, declaration).isEmpty());

        // Invalid snapshots cannot retire healthy panels.
        service->setProperty("ids", QStringList{"B", "B"});
        QVERIFY(loader->reconcile(root, declaration).isEmpty());
        QCOMPARE(root->applet("A"), first);
        QCOMPARE(removing.count(), 0);

        QPointer<ds::DApplet> retiring = first;
        QPointer<QObject> view = new QObject;
        first->setRootObject(view);
        bool contextAlive = false;
        connect(view, &QObject::destroyed, retiring, [&] {
            contextAlive = retiring && retiring->parentApplet() == root;
        });
        service->setProperty("ids", QStringList{"B", "C"});
        QCOMPARE(loader->reconcile(root, declaration).size(), 1);
        QCOMPARE(removing.count(), 1);
        QVERIFY(!root->applet("A"));
        QCOMPARE(root->applet("B"), second);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!view && !retiring);
        QVERIFY(contextAlive);
        loader->setEnabled(plugin, false);
        loader->reconcile(root, declaration);
        QVERIFY(root->applets().isEmpty());
        loader->setEnabled(plugin, true);
        QCOMPARE(loader->reconcile(root, declaration).size(), 2);
        QCOMPARE(loader->service(plugin), service);
        service->setProperty("ids", QStringList{});
        loader->reconcile(root, declaration);
        QVERIFY(root->applets().isEmpty());
        QCOMPARE(service->rootObject(), serviceRoot.data());
        QCOMPARE(serviceRoot->property("starts").toInt(), 1);
        service->setProperty("ids", QStringList{"D"});
        Q_EMIT service->targetsChanged();
        QTRY_VERIFY(root->applet("D"));
        QCOMPARE(service->rootObject(), serviceRoot.data());
        loader->destroy();
        QVERIFY(!serviceRoot);
    }
};

QTEST_GUILESS_MAIN(MultiTargetTest)
#include "multitargettests.moc"
