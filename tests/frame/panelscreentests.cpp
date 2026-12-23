// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panel.h"
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScreen>
#include <QtTest>

class PanelScreenTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void followsPanel()
    {
        const auto screens = qGuiApp->screens();
        QCOMPARE(screens.size(), 2);
        QQmlEngine engine;
        ds::DPanel panel;
        engine.rootContext()->setContextProperty("_ds_applet", QVariant::fromValue<ds::DApplet *>(&panel));
        QQmlComponent view(&engine);
        view.setData("import QtQuick\nWindow {}", QUrl());
        auto first = qobject_cast<QQuickWindow *>(view.create());
        auto second = qobject_cast<QQuickWindow *>(view.create());
        QVERIFY2(first && second, qPrintable(view.errorString()));
        first->setScreen(screens.last());
        panel.setRootObject(first);

        QQmlComponent popup(&engine);
        popup.setData(R"(
            import QtQuick
            import org.deepin.ds 1.0
            Window {
                screen: Panel.rootObject.screen
                DLayerShellWindow.scope: "test/panel-screen"
            })",
                      QUrl());
        QScopedPointer<QQuickWindow> window(qobject_cast<QQuickWindow *>(popup.create()));
        QVERIFY2(window, qPrintable(popup.errorString()));
        QCOMPARE(window->screen(), screens.last());
        first->setScreen(screens.first());
        QTRY_COMPARE(window->screen(), screens.first());
        second->setScreen(screens.last());
        panel.setRootObject(second);
        QTRY_COMPARE(window->screen(), screens.last());
        first->setScreen(screens.last());
        first->setScreen(screens.first());
        QCOMPARE(window->screen(), screens.last());
        delete first;
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir dir;
    QFile screens(dir.filePath("screens.json"));
    if (!dir.isValid() || !screens.open(QIODevice::WriteOnly))
        return 1;
    screens.write(R"({"screens":[{"name":"A","x":0,"y":0,"width":1920,"height":1080},
                                {"name":"B","x":1920,"y":0,"width":1280,"height":720}]})");
    screens.close();
    qputenv("QT_QPA_PLATFORM", "offscreen:configfile=" + screens.fileName().toUtf8());
    QGuiApplication app(argc, argv);
    PanelScreenTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "panelscreentests.moc"
