// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "globals.h"
#include "taskmanagersettings.h"
#include "desktopfileabstractparser.h"

#include <QPointer>
#include <QJsonObject>
#include <QStringLiteral>
#include <QLoggingCategory>

#include <fstream>

Q_LOGGING_CATEGORY(abstractdesktopfileLog, "org.deepin.dde.shell.dock.abstractdesktopfile")

namespace dock {

DesktopfileAbstractParser::DesktopfileAbstractParser(QString id, QObject* parent)
    : QObject(parent)
    , m_id(id)
{
}

DesktopfileAbstractParser::~DesktopfileAbstractParser()
{
}

void DesktopfileAbstractParser::launch()
{

}

void DesktopfileAbstractParser::launchWithAction(const QString& action)
{
    Q_UNUSED(action)
}

void DesktopfileAbstractParser::launchWithUrls(const QStringList & urls)
{
    Q_UNUSED(urls)
}

void DesktopfileAbstractParser::requestQuit()
{

}


QString DesktopfileAbstractParser::id()
{
    return m_id;
}

QString DesktopfileAbstractParser::name()
{
    return "";
}

QString DesktopfileAbstractParser::desktopIcon()
{
    return DEFAULT_APP_ICONNAME;
}

QString DesktopfileAbstractParser::xDeepinVendor()
{
    return "";
}

QList<QPair<QString, QString>> DesktopfileAbstractParser::actions()
{
    return QList<QPair<QString, QString>>();
}

QString DesktopfileAbstractParser::genericName()
{
    return "";
}

QString DesktopfileAbstractParser::identifyWindow(QPointer<AbstractWindow> window)
{
    QString res = QStringLiteral("asbtractAPP:://");
    do {
        if (window->pid() == 0) break;

        auto filePath = QStringLiteral("/proc/%1/cmdline").arg(QString::number(window->pid()));
        std::ifstream fs(filePath.toStdString());
        if (!fs.is_open()) break;
        std::string tmp;
        while (std::getline(fs, tmp, '\0')) {
            res.append(QString::fromStdString(tmp));
        }
    } while(false);

    return res;
}

QString DesktopfileAbstractParser::identifyType()
{
    return QStringLiteral("asbtractAPP");
}

QString DesktopfileAbstractParser::type()
{
    return identifyType();
}

std::pair<bool, QString> DesktopfileAbstractParser::isValied()
{
    return std::make_pair(false, QStringLiteral("abstractdesktopfile has no desktopfile backend"));
}

void DesktopfileAbstractParser::addAppItem(QPointer<AppItem> item)
{
    if (m_appitems.contains(item)) return;

    connect(item.get(), &QObject::destroyed, this, [this](){
        auto item = qobject_cast<AppItem*>(sender());
        m_appitems.removeAll(item);
    });

    m_appitems.append(item);
}

QPointer<AppItem> DesktopfileAbstractParser::getAppItem()
{
    return m_appitems.size() > 0 ? m_appitems.first() : nullptr;
}

bool DesktopfileAbstractParser::isDocked()
{
    if (!isValied().first) {
        qDebug() << isValied().second;
        return false;
    }

    return TaskManagerSettings::instance()->isDocked(QStringLiteral("desktop/%1").arg(id()));
}

void DesktopfileAbstractParser::setDocked(bool docked)
{
    if (!TaskManagerSettings::instance()->dockedApplicationsEnabled()) {
        qDebug() << "Docked application changes are disabled by DConfig";
        return;
    }

    if (!isValied().first && docked) {
        qDebug() << isValied().second;
        return;
    }

    auto desktopElement = QStringLiteral("desktop/%1").arg(id());

    if (docked) {
        TaskManagerSettings::instance()->appendDockedElement(desktopElement);
    } else {
        TaskManagerSettings::instance()->removeDockedElement(desktopElement);
    }

    Q_EMIT dockedChanged();
}

}
