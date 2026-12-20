// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QtTest>

class PanelWindowTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void localWindows()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import org.deepin.ds 1.0
            Window {
                width: screen.width
                height: 40
                DLayerShellWindow.anchors: DLayerShellWindow.AnchorTop
                    | DLayerShellWindow.AnchorLeft | DLayerShellWindow.AnchorRight
                DLayerShellWindow.topMargin: 4
                Item {
                    id: icon
                    objectName: "icon"
                    x: 50
                }
                Window {
                    objectName: "popup"
                    width: 100
                    height: 60
                    transientParent: null
                    DLayerShellWindow.scope: "test/panel-popup"
                    PanelWindow.anchorItem: icon
                    PanelWindow.spacing: 8
                }
            })", QUrl());
        QScopedPointer<QObject> first(component.create());
        QVERIFY2(first, qPrintable(component.errorString()));
        QScopedPointer<QObject> second(component.create());
        QVERIFY(second);
        auto a = first->findChild<QQuickWindow *>("popup");
        auto b = second->findChild<QQuickWindow *>("popup");
        auto icon = second->findChild<QQuickItem *>("icon");
        QVERIFY(a && b && a != b && icon);
        a->show();
        b->show();
        const QRect output = b->screen()->geometry();
        QTRY_COMPARE(a->position(), output.topLeft() + QPoint(50, 52));
        icon->setX(output.width() - 1);
        QTRY_COMPARE(b->geometry().right(), output.right() - 8);
        QCOMPARE(a->position(), output.topLeft() + QPoint(50, 52));
        QVERIFY(a->isVisible() && b->isVisible());
        // Removing a panel must not transfer its popup to the other panel.
        QPointer<QWindow> retired = b;
        second.reset();
        QVERIFY(!retired);
        QVERIFY(a->isVisible());
    }
};

QTEST_MAIN(PanelWindowTest)
#include "panelwindowtests.moc"
