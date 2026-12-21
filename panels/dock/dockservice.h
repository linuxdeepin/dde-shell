// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletservice.h"
#include "docksettings.h"

#include <QPointer>
#include <QScreen>

namespace dock
{
class DockDBusProxy;

class DockService final : public ds::DAppletService
{
    Q_OBJECT
    Q_PROPERTY(qreal outputScale READ outputScale NOTIFY outputScaleChanged FINAL)
    Q_PROPERTY(bool enableShowDesktop READ enableShowDesktop NOTIFY enableShowDesktopChanged FINAL)
    Q_PROPERTY(QRect geometry READ geometry)
    Q_PROPERTY(int position READ position WRITE setPosition)
    Q_PROPERTY(bool showInPrimary READ showInPrimary WRITE setShowInPrimary)
    Q_PROPERTY(int dockDisplayScope READ dockDisplayScope WRITE setDockDisplayScope NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool dockDisplayScopeVisible READ dockDisplayScopeVisible NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool dockDisplayScopeEnabled READ dockDisplayScopeEnabled NOTIFY policyChanged FINAL)
    Q_PROPERTY(int appDisplayScope READ appDisplayScope WRITE setAppDisplayScope NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool appDisplayScopeVisible READ appDisplayScopeVisible NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool appDisplayScopeEnabled READ appDisplayScopeEnabled NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool showRightPluginsOnAll READ showRightPluginsOnAll WRITE setShowRightPluginsOnAll NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool showRightPluginsOnAllVisible READ showRightPluginsOnAllVisible NOTIFY policyChanged FINAL)
    Q_PROPERTY(bool showRightPluginsOnAllEnabled READ showRightPluginsOnAllEnabled NOTIFY policyChanged FINAL)
public:
    explicit DockService(QObject *parent = nullptr);
    bool init() override;
    void destroy() override;
    QList<ds::DAppletData> targets() const override { return m_targets; }

    QScreen *screenFor(const QString &id) const { return m_outputs.value(id); }
    qreal outputScale() const;
    bool multiple() const { return m_targets.size() > 1; }
    void follow(QScreen *screen);
    Q_INVOKABLE void compositorReady();
    DockDBusProxy *dbusProxy() const
    {
        return m_proxy;
    }
    QRect geometry() const;
    int position() const { return m_settings->position(); }
    void setPosition(int value);
    bool enableShowDesktop() const { return m_settings->enableShowDesktop(); }
    bool showInPrimary() const { return m_settings->showInPrimary(); }
    void setShowInPrimary(bool value) { m_settings->setShowInPrimary(value); }
    int dockDisplayScope() const { return m_settings->dockDisplayScope(); }
    void setDockDisplayScope(int value) { m_settings->setDockDisplayScope(value); }
    int appDisplayScope() const { return m_settings->appDisplayScope(); }
    void setAppDisplayScope(int value) { m_settings->setAppDisplayScope(value); }
    bool showRightPluginsOnAll() const { return m_settings->showRightPluginsOnAll(); }
    void setShowRightPluginsOnAll(bool value) { m_settings->setShowRightPluginsOnAll(value); }
    bool dockDisplayScopeVisible() const { return m_settings->policyFlag("Dock_Display_Scope_Visible"); }
    bool dockDisplayScopeEnabled() const { return m_settings->policyFlag("Dock_Display_Scope_Enabled"); }
    bool appDisplayScopeVisible() const { return m_settings->policyFlag("App_Display_Scope_Visible"); }
    bool appDisplayScopeEnabled() const { return m_settings->policyFlag("App_Display_Scope_Enabled"); }
    bool showRightPluginsOnAllVisible() const { return m_settings->policyFlag("Show_Right_Plugins_On_All_Visible"); }
    bool showRightPluginsOnAllEnabled() const { return m_settings->policyFlag("Show_Right_Plugins_On_All_Enabled"); }
    void ReloadPlugins() {}
    void callShow() {}

Q_SIGNALS:
    void enableShowDesktopChanged();
    void policyChanged();
    void outputsChanged();
    void outputScaleChanged();

private:
    void scheduleRefresh();
    void refresh();
    void notifyPolicy();
    DockSettings *m_settings = DockSettings::instance();
    DockDBusProxy *m_proxy = nullptr;
    QList<ds::DAppletData> m_targets;
    QMap<QString, QPointer<QScreen>> m_outputs;
    QPointer<QScreen> m_single;
    QVariantMap m_policy;
    QStringList m_names;
    QStringList m_paths;
    bool m_pending = false;
};
}
