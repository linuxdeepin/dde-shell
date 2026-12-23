// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QMap>
#include <QPointer>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTimer>
#include <QtWaylandCompositor/QWaylandOutput>
#include <QtWaylandCompositor/QWaylandCompositor>
#include <QtWaylandCompositor/QWaylandCompositorExtensionTemplate>
#include <QtWaylandCompositor/QWaylandQuickExtension>
#include <QtWaylandCompositor/QWaylandResource>
#include <QtWaylandCompositor/QWaylandSeat>
#include <QtWaylandCompositor/QWaylandShellSurface>
#include <QtWaylandCompositor/QWaylandSurface>

#include <cstdint>
#include <limits>

#include "qwayland-server-fractional-scale-v1.h"
#include "qwayland-server-plugin-manager-v1.h"

class PluginSurface;
class PluginPopup;
class PluginScale;
class PluginScaleManager : public QWaylandCompositorExtension, public QtWaylandServer::wp_fractional_scale_manager_v1
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(uint32_t pluginScale READ pluginScale WRITE setPluginScale NOTIFY pluginScaleChanged)

public:
    PluginScaleManager(QWaylandCompositor *compositor = nullptr);
    const struct wl_interface *extensionInterface() const override
    {
        return QtWaylandServer::wp_fractional_scale_manager_v1::interface();
    }
    uint32_t pluginScale();
    void setPluginScale(const uint32_t &scale);

    void initialize() override;
    void wp_fractional_scale_manager_v1_get_fractional_scale(Resource *resource, uint32_t id, struct ::wl_resource *surface) override;

Q_SIGNALS:
    void pluginScaleChanged(uint32_t scale);

private:
    uint32_t m_scale = 120; // 1x until DockService publishes the output scale.
    QWaylandCompositor *m_compositor;
};

class PluginScale : public QWaylandCompositorExtensionTemplate<PluginScale>, public QtWaylandServer::wp_fractional_scale_v1
{
    Q_OBJECT
public:
    PluginScale(PluginScaleManager *manager, QWaylandSurface *surface, const QWaylandResource &resource);
    const struct wl_interface *extensionInterface() const override
    {
        return QtWaylandServer::wp_fractional_scale_v1::interface();
    }
    void wp_fractional_scale_v1_destroy(Resource *resource) override;
};

class PluginManager : public QWaylandCompositorExtension, public QtWaylandServer::plugin_manager_v1
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(uint32_t dockPosition READ dockPosition WRITE setDockPosition)
    Q_PROPERTY(uint32_t dockColorTheme READ dockColorTheme WRITE setDockColorTheme)
    Q_PROPERTY(QSize dockSize READ dockSize WRITE setDockSize NOTIFY dockSizeChanged FINAL)
    Q_PROPERTY(bool fashionMode READ fashionMode WRITE setFashionMode NOTIFY fashionModeChanged FINAL)

public:
    PluginManager(QWaylandCompositor *compositor = nullptr);
    const struct wl_interface *extensionInterface() const override
    {
        return QtWaylandServer::plugin_manager_v1::interface();
    }
    void initialize() override;

    Q_INVOKABLE void updateDockOverflowState(int state);
    Q_INVOKABLE void setPopupMinHeight(int height);
    
    // Called from QML when moveXEmbedWindowRequested is handled
    // wid: the XEmbed window ID from the original request
    // result: true = success, false = error
    Q_INVOKABLE void notifyXEmbedWindowMoveResult(uint32_t wid, bool result, QQuickWindow *panel);

    // Called from QML to synthesize a right-click (mouse press + release)
    // on the given Wayland surface, e.g. on long press from touch input
    Q_INVOKABLE void sendRightClickForSurface();

    uint32_t dockPosition() const;
    void setDockPosition(uint32_t dockPosition);

    uint32_t dockColorTheme() const;
    void setDockColorTheme(uint32_t type);

    void setEmbedPanelMinHeight(int height);

    QSize dockSize() const;
    void setDockSize(const QSize &newDockSize);

    bool fashionMode() const;
    void setFashionMode(bool newFashionMode);

    void removePluginSurface(PluginSurface *plugin);
    uint32_t nextSerial();
    Q_INVOKABLE void cancelQuickInput(QQuickWindow *panel);
    Q_INVOKABLE void cancelPanelInput(QQuickWindow *panel);

    //处理鼠标焦点给到相应插件
    void setupMouseFocusListener();
    //处理 IME 输入代理：将插件进程的 text input 请求透传给外层 compositor
    void setupTextInputProxy(QWaylandCompositor *compositor);

Q_SIGNALS:
    void pluginPopupCreated(PluginPopup*);
    void pluginCloseQuickPanelPopup(QQuickWindow *panel);
    void pluginSurfaceCreated(PluginSurface*);
    void pluginSurfaceDestroyed(PluginSurface*);
    void messageRequest(PluginSurface *, const QString &msg);
    void dockSizeChanged();
    void fashionModeChanged();
    void requestShutdown(const QString &type);
    // Signal emitted when XEmbed window move is requested
    // Parameters: wid (window ID), pluginId, itemKey, dx, dy, anchorWindow (the window containing the plugin item)
    void moveXEmbedWindowRequested(uint32_t wid, const QString &pluginId, const QString &itemKey, double dx, double dy, QQuickWindow *anchorWindow, QQuickWindow *panelWindow);

private Q_SLOTS:
    void onFontChanged();
    void onActiveColorChanged();
    void onThemeChanged();
    void onTextInputSurfaceEnabled(QWaylandSurface *surface);

protected:
    Resource *plugin_manager_v1_allocate() override;
    void plugin_manager_v1_destroy_resource(Resource *resource) override;
    void plugin_manager_v1_bind_resource(Resource *resource) override;
    virtual void plugin_manager_v1_request_message(Resource *resource, const QString &plugin_id, const QString &item_key, const QString &msg) override;
    virtual void plugin_manager_v1_create_popup_at(Resource *resource, const QString &plugin_id, const QString &item_key, int32_t type, int32_t x, int32_t y,
        wl_resource *output, uint32_t serial, wl_resource *parentPopup, wl_resource *surface, uint32_t id) override;
    virtual void plugin_manager_v1_create_plugin(Resource *resource, const QString &plugin_id, const QString &item_key, const QString &display_name, int32_t plugin_flags, int32_t type, int32_t size_policy, struct ::wl_resource *surface, uint32_t id) override;
    virtual void plugin_manager_v1_move_xembed_window(Resource *resource, uint32_t xembed_winid, const QString &plugin_id, const QString &item_key, wl_resource *output, uint32_t serial, uint32_t callback) override;

private:
    static QJsonObject getRootObj(const QString &jsonStr);
    static QString toJson(const QJsonObject &jsonObj);
    void sendEventMsg(const QString &msg);
    void sendEventMsg(Resource *target, const QString &msg);
    QString dockSizeMsg() const;
    QString fashionModeMsg() const;
    QString popupMinHeightMsg() const;
    using PluginSurfaceCallback = std::function<void(Resource *)>;
    void foreachPluginSurface(PluginSurfaceCallback callback);
    PluginSurface *inputSource(wl_client *client, const QString &pluginId, const QString &itemKey,
                               wl_resource *output, uint32_t serial, bool embed = false) const;
    uint32_t m_serial = 0;

private:
    struct PendingXEmbedCallback {
        QPointer<QQuickWindow> panel;
        uint32_t callback;
        struct ::wl_resource *resource; // Store resource instead of client for lifecycle safety
    };

    QList<PluginSurface*> m_pluginSurfaces;

    uint32_t m_dockPosition = 0;
    uint32_t m_dockColorTheme = 0;
    QSize m_dockSize;
    bool m_fashionMode = false;
    int m_popupMinHeight = 0;
    
    // Map of pending XEmbed callbacks: wid -> callback info
    // Supports multiple concurrent requests from different clients
    QMap<uint32_t, PendingXEmbedCallback> m_pendingXEmbedCallbacks;
};

class PluginSurface : public QWaylandShellSurface, public QtWaylandServer::plugin
{
    Q_OBJECT
    Q_PROPERTY(QString pluginId READ pluginId CONSTANT)
    Q_PROPERTY(QString itemKey READ itemKey CONSTANT)
    Q_PROPERTY(uint32_t pluginFlags READ pluginFlags CONSTANT)
    Q_PROPERTY(uint32_t pluginType READ pluginType CONSTANT)
    Q_PROPERTY(uint32_t pluginSizePolicy READ pluginSizePolicy CONSTANT)
    Q_PROPERTY(QString displayName READ displayName CONSTANT)
    Q_PROPERTY(int height READ height NOTIFY heightChanged)
    Q_PROPERTY(int width READ width NOTIFY widthChanged)
    Q_PROPERTY(bool isItemActive WRITE setItemActive READ isItemActive NOTIFY itemActiveChanged)
    Q_PROPERTY(int cardOrder READ cardOrder NOTIFY cardOrderChanged)
    Q_PROPERTY(QString dccIcon READ dccIcon CONSTANT)
    Q_PROPERTY(int margins READ margins WRITE setMargins NOTIFY marginsChanged FINAL)
    QML_ELEMENT
    QML_UNCREATABLE("PluginSurface is not creatable in QML.")

public:
    PluginSurface(const PluginSurface &) = delete;
    PluginSurface(PluginSurface &&) = delete;
    PluginSurface &operator=(const PluginSurface &) = delete;
    PluginSurface &operator=(PluginSurface &&) = delete;
    PluginSurface(PluginManager *shell, const QString &pluginId,
                  const QString &itemKey, const QString &displayName,
                  int pluginFlags, int pluginType, int sizePolicy,
                  QWaylandSurface *surface, const QWaylandResource &resource);
    const struct wl_interface *extensionInterface() const override
    {
        return QtWaylandServer::plugin::interface();
    }
    QWaylandQuickShellIntegration *
    createIntegration(QWaylandQuickShellSurfaceItem *item) override;

    QWaylandSurface *surface() const;

    QString pluginId() const;
    QString itemKey() const;
    QString displayName() const;
    QString contextMenu() const;
    uint32_t pluginType() const;
    uint32_t pluginFlags() const;
    uint32_t pluginSizePolicy() const;

    QString dccIcon() const;

    int height() const;
    int width() const;

    void setItemActive(bool isActive);
    bool isItemActive() const;

    // Sort order of a card surface, reported by the plugin.  Smaller comes
    // first; cards sharing a value keep the order their surfaces were created
    // in.  Until a plugin reports its order the card sorts last.
    int cardOrder() const;
    void setCardOrder(int order);

    Q_INVOKABLE void updatePluginGeometry(const QRect &geometry, QQuickWindow *panel);
    bool beginInput(QQuickItem *item, QQuickWindow *panel);
    void cancelInput();
    void retire();
    bool matchesInput(wl_resource *output, uint32_t serial) const;
    QQuickWindow *panelWindow() const { return m_panel; }
    uint32_t inputSerial() const { return m_serial; }
    Q_INVOKABLE void setGlobalPos(const QPoint &pos);
    Q_INVOKABLE void setAnchorWindow(QQuickWindow *window);

    // Position relative to the containing window, set from QML via updatePluginGeometry
    QPoint itemPosition() const;

    QQuickWindow *anchorWindow() const;

    int margins() const;
    void setMargins(int newMargins);

signals:
    void itemActiveChanged();
    void cardOrderChanged();
    void heightChanged();
    void widthChanged();
    void recvMouseEvent(QEvent::Type type);

    void marginsChanged();
    void aboutToDestroy();

protected:
    virtual void plugin_mouse_event(Resource *resource, int32_t type) override;
    virtual void plugin_dcc_icon(Resource *resource, const QString &icon) override;
    virtual void plugin_request_shutdown(Resource *resource, const QString &type) override;
    virtual void plugin_close_quick_panel(Resource *resource, wl_resource *output, uint32_t serial) override;
    virtual void plugin_destroy_resource(Resource *resource) override;
    virtual void plugin_destroy(Resource *resource) override;
    virtual void plugin_source_size(Resource *resource, int32_t width, int32_t height) override;

private:
    PluginManager* m_manager;
    QPointer<QWaylandSurface> m_surface;

    QString m_itemKey;
    QString m_pluginId;
    QString m_displayName;
    QString m_dccIcon;

    uint32_t m_flags;
    uint32_t m_pluginType;
    uint32_t m_sizePolicy;

    bool m_isItemActive = false;
    int m_cardOrder = std::numeric_limits<int>::max();
    int m_margins = 0;
    int m_height;
    int m_width;
    QPoint m_itemPosition;
    QPointer<QQuickWindow> m_anchorWindow;
    QPointer<QQuickWindow> m_panel;
    QPointer<QQuickItem> m_inputItem;
    QPointer<QWaylandOutput> m_output;
    QMetaObject::Connection m_screenChanged;
    bool m_retired = false;
    QTimer m_inputTimeout;
    uint32_t m_serial = 0;
};

class PluginPopup : public QWaylandShellSurface, public QtWaylandServer::plugin_popup
{
    Q_OBJECT
    Q_PROPERTY(int32_t x READ x WRITE setX NOTIFY xChanged)
    Q_PROPERTY(int32_t y READ y WRITE setY NOTIFY yChanged)
    Q_PROPERTY(QString pluginId READ pluginId)
    Q_PROPERTY(QString itemKey READ itemKey)
    Q_PROPERTY(int32_t popupType READ popupType)
    Q_PROPERTY(QQuickWindow *panelWindow READ panelWindow NOTIFY panelWindowChanged)
    Q_PROPERTY(int height READ height NOTIFY heightChanged)
    Q_PROPERTY(int width READ width NOTIFY widthChanged)
    QML_ELEMENT
    QML_UNCREATABLE("PluginPopup is not creatable in QML.")

public:
    PluginPopup(PluginManager* shell, const QString &pluginId, const QString &itemKey, int x, int y, int popupType,
                QWaylandSurface *surface, const QWaylandResource &resource);
    const struct wl_interface *extensionInterface() const override
    {
        return QtWaylandServer::plugin_popup::interface();
    }
    QWaylandQuickShellIntegration *createIntegration(QWaylandQuickShellSurfaceItem *item) override;

    QWaylandSurface *surface() const;

    void bindOrigin(QQuickWindow *panel, uint32_t serial, const QPoint &anchor);
    QQuickWindow *panelWindow() const { return m_panel; }
    uint32_t inputSerial() const { return m_serial; }
    Q_INVOKABLE bool moveToPanel(QQuickWindow *panel);
    Q_INVOKABLE void close();
    Q_SIGNAL void panelWindowChanged();
    Q_INVOKABLE void updatePluginGeometry(const QRect &geometry);
    Q_INVOKABLE void setEmbedPanelMinHeight(int height);

    QString pluginId() const;
    QString itemKey() const;

    int32_t x() const;
    int32_t y() const;

    void setX(int32_t x);
    void setY(int32_t y);

    int32_t popupType() const;

    int height() const;
    int width() const;

signals:
    void aboutToDestroy();

protected:
    virtual void plugin_popup_set_position(Resource *resource, int32_t x, int32_t y) override;
    virtual void plugin_popup_destroy_resource(Resource *resource) override;
    virtual void plugin_popup_destroy(Resource *resource) override;
    virtual void plugin_popup_source_size(Resource *resource, int32_t width, int32_t height) override;
    virtual void plugin_popup_set_cursor(Resource *resource, int32_t cursor_shape) override;

Q_SIGNALS:
    void xChanged();
    void yChanged();
    void heightChanged();
    void widthChanged();
    void cursorShapeRequested(int cursorShape);

private:
    PluginManager* m_manager;
    QPointer<QWaylandSurface> m_surface;

    QString m_itemKey;
    QString m_pluginId;
    QPointer<QQuickWindow> m_panel;
    bool m_closed = false;
    QMetaObject::Connection m_screenChanged;
    QMetaObject::Connection m_panelDestroyed;
    QPoint m_anchor;
    uint32_t m_serial = 0;
    int32_t m_popupType;

    int32_t m_x;
    int32_t m_y;
    int m_height;
    int m_width;
};

Q_COMPOSITOR_DECLARE_QUICK_EXTENSION_CLASS(PluginManager)
Q_COMPOSITOR_DECLARE_QUICK_EXTENSION_CLASS(PluginScaleManager)
