// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "containment.h"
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
        metadata.write(R"({"Plugin":{"Version":"1.0","Id":"org.deepin.ds.test.targets"}})");
        metadata.close();

        qputenv("DDE_SHELL_PACKAGE_PATH", packages.path().toUtf8());
        qputenv("DDE_SHELL_PLUGIN_PATH", QCoreApplication::applicationDirPath().toUtf8());
        auto loader = ds::DPluginLoader::instance();
        auto root = qobject_cast<ds::DContainment *>(loader->rootApplet());
        QVERIFY(root);
        const QString plugin = QStringLiteral("org.deepin.ds.test.targets");
        const ds::DAppletData declaration(plugin);
        QVERIFY(loader->reconcile(root, declaration).isEmpty());
        auto service = loader->service(plugin);
        QVERIFY(service);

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

        service->setProperty("ids", QStringList{"B", "C"});
        QCOMPARE(loader->reconcile(root, declaration).size(), 1);
        QCOMPARE(removing.count(), 1);
        QVERIFY(!root->applet("A"));
        QCOMPARE(root->applet("B"), second);
        loader->setEnabled(plugin, false);
        loader->reconcile(root, declaration);
        QVERIFY(root->applets().isEmpty());
        loader->setEnabled(plugin, true);
        QCOMPARE(loader->reconcile(root, declaration).size(), 2);
        QCOMPARE(loader->service(plugin), service);
        service->setProperty("ids", QStringList{});
        loader->reconcile(root, declaration);
        QVERIFY(root->applets().isEmpty());
        loader->destroy();
    }
};

QTEST_GUILESS_MAIN(MultiTargetTest)
#include "multitargettests.moc"
