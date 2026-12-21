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
        metadata.write(R"({"Plugin":{"Version":"1.0","Id":"org.deepin.ds.test.targets","Url":"Applet.qml","ServiceUrl":"Service.qml"}})");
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
        childMetadata.write(R"({"Plugin":{"Version":"1.0","Id":"org.deepin.ds.test.child","Parent":"org.deepin.ds.test.targets"}})");
        childMetadata.close();

        qputenv("DDE_SHELL_PACKAGE_PATH", packages.path().toUtf8());
        qputenv("DDE_SHELL_PLUGIN_PATH", QCoreApplication::applicationDirPath().toUtf8());
        auto loader = ds::DPluginLoader::instance();
        auto root = qobject_cast<ds::DContainment *>(loader->rootApplet());
        QVERIFY(root);
        const QString plugin = QStringLiteral("org.deepin.ds.test.targets");
        const ds::DAppletData declaration(plugin);
        QPointer<ds::DAppletService> child = loader->loadService(QStringLiteral("org.deepin.ds.test.child"));
        QVERIFY(child && child->parentService());
        QCOMPARE(child->parentService()->pluginId(), plugin);
        ds::DAppletManager manager(root);
        manager.compose({declaration});
        QVERIFY(root->applets().isEmpty());
        auto service = loader->service(plugin);
        QVERIFY(service);
        QVERIFY(!service->parentService());
        QCOMPARE(child->parentService(), service);
        QPointer<QObject> serviceRoot = service->rootObject();
        QVERIFY(serviceRoot);
        QCOMPARE(serviceRoot->parent(), service);
        QCOMPARE(serviceRoot->metaObject()->indexOfProperty("service"), -1);
        QCOMPARE(serviceRoot->property("owner").toString(), plugin);

        service->setProperty("ids", QStringList{"A", "B"});
        Q_EMIT service->targetsChanged();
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
        QSignalSpy removing(first, &ds::DApplet::aboutToRemove);
        QVERIFY(ds::DAppletManager::reconcile(root, declaration).isEmpty());

        // Invalid snapshots cannot retire healthy panels.
        service->setProperty("ids", QStringList{"B", "B"});
        QVERIFY(ds::DAppletManager::reconcile(root, declaration).isEmpty());
        QCOMPARE(root->applet("A"), first);
        QCOMPARE(removing.count(), 0);

        QPointer<ds::DApplet> retiring = first;
        QPointer<QObject> view = first->rootObject();
        bool contextAlive = false;
        connect(view, &QObject::destroyed, retiring, [&] {
            contextAlive = retiring && retiring->parentApplet() == root;
        });
        service->setProperty("ids", QStringList{"B", "C"});
        QCOMPARE(ds::DAppletManager::reconcile(root, declaration).size(), 1);
        QCOMPARE(removing.count(), 1);
        QVERIFY(!root->applet("A"));
        QCOMPARE(root->applet("B"), second);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!view && !retiring);
        QVERIFY(contextAlive);
        loader->setEnabled(plugin, false);
        QTRY_VERIFY(root->applets().isEmpty());
        loader->setEnabled(plugin, true);
        QTRY_COMPARE(root->applets().size(), 2);
        QCOMPARE(loader->service(plugin), service);
        service->setProperty("ids", QStringList{});
        Q_EMIT service->targetsChanged();
        QTRY_VERIFY(root->applets().isEmpty());
        QCOMPARE(service->rootObject(), serviceRoot.data());
        QCOMPARE(serviceRoot->property("starts").toInt(), 1);
        service->setProperty("ids", QStringList{"D"});
        Q_EMIT service->targetsChanged();
        QTRY_VERIFY(root->applet("D"));
        QCOMPARE(service->rootObject(), serviceRoot.data());
        loader->destroy();
        QVERIFY(!serviceRoot);
        QVERIFY(!child);
    }
};

QTEST_MAIN(MultiTargetTest)
#include "multitargettests.moc"
