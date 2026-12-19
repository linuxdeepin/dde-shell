// SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "showdesktop.h"
#include "applet.h"
#include "pluginfactory.h"
#include "treelandcompositoraction.h"

#include <QProcess>
#include <QGuiApplication>
#include <QDBusInterface>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(showDesktop, "org.deepin.dde.shell.dock.showdesktop")

namespace dock {

ShowDesktop::ShowDesktop(QObject *parent)
    : DApplet(parent)
    , m_visible(true)
{
}

bool ShowDesktop::load()
{
    return true;
}

bool ShowDesktop::init()
{
    if (auto panel = parentApplet(); panel && panel->service()) {
        connect(panel->service(), SIGNAL(enableShowDesktopChanged()), this, SLOT(onEnableShowDesktopChanged()));
        onEnableShowDesktopChanged();
    }
    return DApplet::init();
}

void ShowDesktop::toggleShowDesktop()
{
    static_cast<ShowDesktopService *>(service())->toggle();
}

bool ShowDesktopService::init()
{
    if (QGuiApplication::platformName() == "wayland")
        m_compositorAction = new TreelandCompositorAction(this);
    return true;
}

void ShowDesktopService::toggle()
{
    if (m_compositorAction) {
        m_compositorAction->desktopToggle();
        return;
    }

    QProcess::startDetached("/usr/lib/deepin-daemon/desktop-toggle", QStringList());
}

bool ShowDesktop::checkNeedShowDesktop()
{
    QDBusInterface wmInter("com.deepin.wm", "/com/deepin/wm", "com.deepin.wm");
    QList<QVariant> argumentList;
    QDBusMessage reply = wmInter.callWithArgumentList(QDBus::Block, QStringLiteral("GetIsShowDesktop"), argumentList);
    if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().count() == 1) {
        return !reply.arguments().at(0).toBool();
    }

    qCWarning(showDesktop) << "wm call GetIsShowDesktop fail, res:" << reply.type();
    return false;
}

bool ShowDesktop::visible() const
{
    return m_visible;
}

void ShowDesktop::setVisible(bool visible)
{
    if (m_visible != visible) {
        m_visible = visible;
        Q_EMIT visibleChanged();
    }
}

void ShowDesktop::onEnableShowDesktopChanged()
{
    const auto value = parentApplet()->service()->property("enableShowDesktop");
    setVisible(!value.isValid() || value.toBool());
}

D_APPLET_SERVICE(ShowDesktopService, ShowDesktop)
}


#include "showdesktop.moc"
