// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dock-client.h"
#include "pluginmanagerextension_p.h"

#include <QApplication>
#include <QtTest>
#include <poll.h>

class DockProtocolTest : public QObject
{
    Q_OBJECT
    struct Client {
        wl_compositor *compositor = nullptr;
        plugin_manager_v1 *manager = nullptr;
        wl_output *output = nullptr;
        uint32_t serial = 0;
        int x = 0;
        int closed = 0;
        int result = -1;
    };

private Q_SLOTS:
    void routeRequests()
    {
        QWaylandCompositor server;
        server.setSocketName("test-dock");
        PluginManager manager(&server);
        QQuickWindow a, b;
        QWaylandOutput first(&server, &a), second(&server, &b);
        server.create();
        if (!manager.isInitialized())
            manager.initialize();
        QQuickItem itemA(a.contentItem()), itemB(b.contentItem());
        itemA.setX(10);
        itemB.setX(90);

        QPointer<PluginSurface> source;
        QPointer<PluginPopup> opened;
        connect(&manager, &PluginManager::pluginSurfaceCreated, this, [&](auto item) { source = item; });
        connect(&manager, &PluginManager::pluginPopupCreated, this, [&](auto popup) { opened = popup; });
        QSignalSpy closes(&manager, &PluginManager::pluginCloseQuickPanelPopup);

        Client client;
        auto display = wl_display_connect("test-dock");
        QVERIFY(display);
        auto cleanup = qScopeGuard([&] { wl_display_disconnect(display); });
        auto drain = [&] {
            wl_display_flush(display);
            server.processWaylandEvents();
            server.processWaylandEvents();
            wl_display_flush_clients(server.display());
            pollfd fd{wl_display_get_fd(display), POLLIN, 0};
            while (poll(&fd, 1, 0) > 0 && (fd.revents & POLLIN)) {
                QVERIFY(wl_display_dispatch(display) >= 0);
                fd.revents = 0;
            }
            QCOMPARE(wl_display_get_error(display), 0);
        };
        auto registry = wl_display_get_registry(display);
        static const wl_registry_listener registryListener{
            [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t) {
                auto c = static_cast<Client *>(data);
                if (!strcmp(interface, "wl_compositor"))
                    c->compositor = static_cast<wl_compositor *>(wl_registry_bind(registry, name, &wl_compositor_interface, 1));
                if (!strcmp(interface, "wl_output"))
                    wl_registry_bind(registry, name, &wl_output_interface, 1);
                if (!strcmp(interface, "plugin_manager_v1"))
                    c->manager = static_cast<plugin_manager_v1 *>(wl_registry_bind(registry, name, &plugin_manager_v1_interface, 1));
            },
            [](void *, wl_registry *, uint32_t) {}
        };
        wl_registry_add_listener(registry, &registryListener, &client);
        drain();
        QVERIFY(client.manager && client.compositor);
        auto icon = wl_compositor_create_surface(client.compositor);
        auto quick = plugin_manager_v1_create_plugin(client.manager, "network", "quick", "Network", 0, 3, 0, icon);
        static const plugin_listener listener{
            [](void *, plugin *) {},
            [](void *data, plugin *, wl_output *output, uint32_t serial, int x, int, int, int) {
                auto c = static_cast<Client *>(data);
                if (serial) {
                    c->serial = serial;
                    c->output = output;
                    c->x = x;
                }
            },
            [](void *, plugin *, int) {},
            [](void *, plugin *, int, int) {}
        };
        plugin_add_listener(quick, &listener, &client);
        drain();
        QVERIFY(source);
        QVERIFY(source->beginInput(&itemA, &a));
        drain();
        QVERIFY(client.output && client.serial);
        QCOMPARE(client.x, 10);
        auto oldOutput = client.output;
        auto oldSerial = client.serial;

        QVERIFY(source->beginInput(&itemB, &b));
        source->updatePluginGeometry(QRect(1, 2, 30, 20), &a);
        drain();
        QVERIFY(client.output != oldOutput && client.serial != oldSerial);
        QCOMPARE(client.x, 90);

        auto request = [&](wl_output *output, uint32_t serial) {
            auto surface = wl_compositor_create_surface(client.compositor);
            auto popup = plugin_manager_v1_create_popup_at(client.manager, "network", "details", 4, 2, 3,
                                                          output, serial, nullptr, surface);
            static const plugin_popup_listener popupListener{
                [](void *data, plugin_popup *popup) {
                    ++static_cast<Client *>(data)->closed;
                    plugin_popup_destroy(popup);
                },
                [](void *, plugin_popup *, wl_output *, int, int, int, int) {}
            };
            plugin_popup_add_listener(popup, &popupListener, &client);
            drain();
        };
        request(oldOutput, oldSerial);
        request(oldOutput, client.serial);
        QCOMPARE(client.closed, 2);
        QVERIFY(!opened);
        request(client.output, client.serial);
        QVERIFY(opened);
        QCOMPARE(opened->panelWindow(), &b);
        QCOMPARE(opened->x(), 92);

        auto callback = plugin_manager_v1_move_xembed_window(client.manager, 123, "network", "quick", oldOutput, oldSerial);
        static const wl_callback_listener resultListener{
            [](void *data, wl_callback *cb, uint32_t result) {
                static_cast<Client *>(data)->result = int(result);
                wl_callback_destroy(cb);
            }
        };
        wl_callback_add_listener(callback, &resultListener, &client);
        plugin_close_quick_panel(quick, oldOutput, oldSerial);
        drain();
        QCOMPARE(client.result, 1);
        QCOMPARE(closes.size(), 0);
        plugin_close_quick_panel(quick, client.output, client.serial);
        plugin_close_quick_panel(quick, client.output, client.serial);
        drain();
        QCOMPARE(closes.size(), 1);
        QCOMPARE(closes.first().first().value<QQuickWindow *>(), &b);
        request(client.output, client.serial);
        QCOMPARE(client.closed, 3);
        QVERIFY(opened->moveToPanel(&a));
        drain();
        QCOMPARE(opened->panelWindow(), &a);
        QVERIFY(source->beginInput(&itemB, &b));
        drain();
        auto move = [&] {
            client.result = -1;
            auto cb = plugin_manager_v1_move_xembed_window(client.manager, 123, "network", "quick", client.output, client.serial);
            wl_callback_add_listener(cb, &resultListener, &client);
            drain();
            QCOMPARE(client.result, -1);
        };
        move();
        manager.cancelPanelInput(&b);
        drain();
        QCOMPARE(client.result, 1);
        QVERIFY(source->beginInput(&itemA, &a));
        drain();
        move();
        manager.notifyXEmbedWindowMoveResult(123, false, &b);
        drain();
        QCOMPARE(client.result, -1);
        manager.notifyXEmbedWindowMoveResult(123, true, &a);
        drain();
        QCOMPARE(client.result, 0);
        QVERIFY(source->beginInput(&itemB, &b));
        drain();
        QPointer<PluginSurface> old = source;
        auto replacementIcon = wl_compositor_create_surface(client.compositor);
        auto replacement = plugin_manager_v1_create_plugin(client.manager, "network", "quick", "Network", 0, 3, 0, replacementIcon);
        plugin_add_listener(replacement, &listener, &client);
        drain();
        QVERIFY(source && source != old);
        QVERIFY(!old->beginInput(&itemB, &b));
        plugin_destroy(quick);
        drain();
        QVERIFY(!old);
        QVERIFY(source);
        const int before = client.closed;
        request(client.output, client.serial);
        QCOMPARE(client.closed, before + 1);
        plugin_destroy(replacement);
        drain();
        QVERIFY(!source);
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir runtime;
    if (!runtime.isValid())
        return 1;
    qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QApplication app(argc, argv);
    DockProtocolTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "dockprotocoltests.moc"
