// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "appletconfigmanager.h"
#include "appletloader.h"
#include "containment.h"
#include "pluginloader.h"

#include <QSignalSpy>
#include <QTest>

using namespace ds;

class LoaderTests : public QObject
{
    Q_OBJECT
    const QString provider = QStringLiteral("org.test.provider");
    const QString consumer = QStringLiteral("org.test.consumer");
    const QString independent = QStringLiteral("org.test.independent");
    AppletConfigManager config;
    std::unique_ptr<DContainment> root;
    std::unique_ptr<DAppletLoader> loader;

    DApplet *child(const QString &id)
    {
        for (auto item : root->applets()) {
            if (item->pluginId() == id)
                return item;
        }
        return nullptr;
    }

    void setup(const QList<DAppletData> &groups)
    {
        DAppletData data(QStringLiteral("org.test.root"));
        data.setGroupList(groups);
        root.reset(qobject_cast<DContainment *>(DPluginLoader::instance()->loadApplet(data)));
        QVERIFY(root);
        loader.reset(new DAppletLoader(root.get(), &config));
    }

private Q_SLOTS:
    void queuedAndChained()
    {
        DAppletData item(consumer);
        item.setId("configured");
        setup({DAppletData("org.test.last"), item, DAppletData(provider), DAppletData(independent)});
        loader->exec();
        QVERIFY(child(provider) && child(independent));
        QCOMPARE(child(independent)->property("calls").toInt(), 1);
        QCOMPARE(child(provider)->property("calls").toInt(), 0);
        QVERIFY(!child(consumer));
        loader->exec();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QCOMPARE(root->applets().size(), 4);
        QCOMPARE(child(consumer)->id(), QString("configured"));
        QCOMPARE(child(provider)->property("calls").toInt(), 1);
        QVERIFY(child(provider)->property("onOwnerThread").toBool());
        QCOMPARE(child("org.test.last")->property("calls").toInt(), 1);
        QCOMPARE(child(independent)->property("calls").toInt(), 1);
        auto parent = qobject_cast<DContainment *>(child(provider));
        QCOMPARE(parent->applets().size(), 1);
        QCOMPARE(parent->applets().first()->property("calls").toInt(), 1);
    }

    void invalidDependencies()
    {
        setup(
            {DAppletData("org.test.a"), DAppletData("org.test.b"), DAppletData("org.test.missing"), DAppletData("org.test.foreign"), DAppletData(independent)});
        QSignalSpy failed(loader.get(), &DAppletLoader::failed);
        loader->exec();
        QCOMPARE(failed.size(), 4);
        QCOMPARE(root->applets().size(), 1);
        QVERIFY(child(independent));
    }

    void failure_data()
    {
        QTest::addColumn<QString>("id");
        QTest::newRow("queued") << provider;
        QTest::newRow("synchronous") << independent;
    }

    void failure()
    {
        QFETCH(QString, id);
        QList<DAppletData> groups{DAppletData(QVariantMap{{"PluginId", id}, {"fail", true}})};
        if (id == provider)
            groups.append(DAppletData(consumer));
        setup(groups);
        QSignalSpy failed(loader.get(), &DAppletLoader::failed);
        loader->exec();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QVERIFY(!child(id) && !child(consumer));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().first().toString(), id);
    }

    void destroyedWhileWaiting()
    {
        setup({DAppletData(provider)});
        loader->exec();
        root.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QVERIFY(!loader->applet());
    }

    void reenable()
    {
        setup({DAppletData(provider), DAppletData(consumer)});
        loader->exec();
        auto old = child(provider);
        QVERIFY(old);
        loader->remove(provider);
        loader->setPluginId(provider);
        loader->exec();
        QVERIFY(!child(consumer));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QCOMPARE(old->property("calls").toInt(), 0);
        QVERIFY(child(provider) && child(provider) != old);
        QVERIFY(child(consumer));
        loader->remove(provider);
        QVERIFY(root->applets().isEmpty());
    }
};

QTEST_GUILESS_MAIN(LoaderTests)
#include "appletloadertests.moc"
