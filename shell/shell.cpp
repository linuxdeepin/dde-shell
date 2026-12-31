// SPDX-FileCopyrightText: 2024-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shell.h"
#include "treelandoutputwatcher.h"

#include <DConfig>
#include <DSysInfo>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QQmlAbstractUrlInterceptor>
#include <memory>
#include <qmlengine.h>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

DS_BEGIN_NAMESPACE

Q_DECLARE_LOGGING_CATEGORY(dsLoaderLog)

class DtkInterceptor : public QObject, public QQmlAbstractUrlInterceptor
{
public:
    DtkInterceptor(QObject *parent = nullptr)
        : QObject(parent)
    {
    }
    QUrl intercept(const QUrl &path, DataType type)
    {
        if (type != DataType::QmlFile)
            return path;
        if (path.path().endsWith("overridable/InWindowBlur.qml")) {
            qDebug() << "Override dtk's InWindowBlur";
            return QStringLiteral("qrc:/shell/override/dtk/InWindowBlur.qml");
        }

        return path;
    }
};

Shell::Shell(QObject *parent)
    : QObject(parent)
{
    // Since Wayland has no concept of primaryScreen, it is necessary to rely on wayland private protocols
    // to update the client's primaryScreen information

    auto platformName = QGuiApplication::platformName();
    if (QStringLiteral("wayland") == platformName) {
        new TreelandOutputWatcher(this);
    }

#if defined(__GLIBC__)
    // Only reclaim memory for panels hosted by this shell process.
    auto bus = QDBusConnection::sessionBus();
    bus.connect(bus.baseService(),
                "/org/deepin/dde/Launcher1",
                "org.deepin.dde.Launcher1",
                "VisibleChanged",
                this,
                SLOT(onPanelVisibleChanged(bool, QDBusMessage)));
    bus.connect(bus.baseService(),
                "/org/deepin/dde/Widgets1",
                "org.deepin.dde.Widgets1",
                "VisibleChanged",
                this,
                SLOT(onPanelVisibleChanged(bool, QDBusMessage)));

    m_trimTimer.setSingleShot(true);
    connect(&m_trimTimer, &QTimer::timeout, this, [lastTrim = QElapsedTimer()]() mutable {
        if (lastTrim.isValid() && lastTrim.elapsed() < 60000)
            return;

        lastTrim.start();
        const int released = malloc_trim(0);
        qCDebug(dsLoaderLog) << "malloc_trim returned" << released << "in" << lastTrim.nsecsElapsed() / 1000 << "us";
    });
#endif
}

void Shell::onPanelVisibleChanged(bool visible, const QDBusMessage &message)
{
    if (visible) {
        m_visiblePanels.insert(message.path());
        m_trimTimer.stop();
    } else {
        m_visiblePanels.remove(message.path());
        if (m_visiblePanels.isEmpty())
            m_trimTimer.start(3000);
    }
}

bool Shell::hasGlenflyGpu()
{
    const QDir devices(QStringLiteral("/sys/bus/pci/devices"));
    const auto entries = devices.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Unsorted);
    for (const auto &entry : entries) {
        const QDir device(devices.filePath(entry));
        QFile vendor(device.filePath(QStringLiteral("vendor")));
        if (!vendor.open(QIODevice::ReadOnly) || vendor.readAll().trimmed() != "0x6766")
            continue;

        // Only match display controllers, excluding audio functions and PCI bridges.
        QFile deviceClass(device.filePath(QStringLiteral("class")));
        if (deviceClass.open(QIODevice::ReadOnly) && deviceClass.readAll().startsWith("0x03"))
            return true;
    }
    return false;
}

bool Shell::hasPhytiumD3000MGpu()
{
    if (!Dtk::Core::DSysInfo::cpuModelName().contains(QStringLiteral("D3000M"), Qt::CaseInsensitive))
        return false;

    const QDir devices(QStringLiteral("/sys/bus/pci/devices"));
    const auto entries = devices.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Unsorted);
    for (const auto &entry : entries) {
        const QDir device(devices.filePath(entry));
        QFile vendor(device.filePath(QStringLiteral("vendor")));
        QFile deviceId(device.filePath(QStringLiteral("device")));
        QFile deviceClass(device.filePath(QStringLiteral("class")));
        if (!vendor.open(QIODevice::ReadOnly) || vendor.readAll().trimmed() != "0x1db7")
            continue;
        if (!deviceId.open(QIODevice::ReadOnly) || deviceId.readAll().trimmed() != "0xdc01")
            continue;
        if (deviceClass.open(QIODevice::ReadOnly) && deviceClass.readAll().startsWith("0x03"))
            return true;
    }
    return false;
}

void Shell::installDtkInterceptor()
{
    auto engine = DQmlEngine().engine();
    engine->addUrlInterceptor(new DtkInterceptor(this));
}

void Shell::disableQmlCache()
{
    if (qEnvironmentVariableIsEmpty("QML_DISABLE_DISK_CACHE"))
        qputenv("QML_DISABLE_DISK_CACHE", "1");
}

void Shell::setFlickableWheelDeceleration(const int &value)
{
    if (qEnvironmentVariableIsEmpty("QT_QUICK_FLICKABLE_WHEEL_DECELERATION"))
        qputenv("QT_QUICK_FLICKABLE_WHEEL_DECELERATION", QString::number(value).toLocal8Bit());
}

void Shell::dconfigsMigrate()
{
    const QHash<QString, QString> dconfigMigrationLists;
    if (dconfigMigrationLists.isEmpty()) {
        return;
    }

    std::unique_ptr<Dtk::Core::DConfig> dconfig(Dtk::Core::DConfig::create("org.deepin.dde.shell", "org.deepin.dde.shell"));
    auto migratedDconfigs = dconfig->value(QStringLiteral("migratedDConfigs"), QVariantHash()).toHash();

    for (auto it = dconfigMigrationLists.constBegin(); it != dconfigMigrationLists.constEnd(); ++it) {
        auto newConf = it.key();
        auto oldConf = it.value();
        if (migratedDconfigs.contains(newConf) && (migratedDconfigs.value(newConf).toString() == oldConf)) {
            continue;
        }
        if (dconfigMigrate(newConf, oldConf)) {
            migratedDconfigs.insert(newConf, oldConf);
        }
    }

    dconfig->setValue(QStringLiteral("migratedDConfigs"), migratedDconfigs);
}

bool Shell::registerDBusService(const QString &serviceName)
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerService(serviceName)) {
        qCWarning(dsLoaderLog).noquote() << QStringLiteral("Failed to register the dbus service: \"%1\".").arg(serviceName) << bus.lastError().message();
        return false;
    }
    return true;
}

bool Shell::dconfigMigrate(const QString &newConf, const QString &oldConf)
{
    auto newLastIndex = newConf.lastIndexOf('/');
    auto newFirstIndex = newConf.indexOf('/');

    auto oldLastIndex = oldConf.lastIndexOf('/');
    auto oldFirstIndex = oldConf.indexOf('/');

    const QString newAppId = newConf.left(newFirstIndex);
    const QString newName = newConf.mid(newLastIndex + 1);
    const QString oldAppId = oldConf.left(oldFirstIndex);
    const QString oldName = oldConf.mid(oldLastIndex + 1);

    std::unique_ptr<Dtk::Core::DConfig> newDconfig(Dtk::Core::DConfig::create(newAppId, newName, newConf.mid(newFirstIndex + 1, newLastIndex - newFirstIndex - 1)));
    std::unique_ptr<Dtk::Core::DConfig> oldDconfig(Dtk::Core::DConfig::create(oldAppId, oldName, oldConf.mid(oldFirstIndex + 1, oldLastIndex - oldFirstIndex - 1)));

    if (!newDconfig->isValid() || !oldDconfig->isValid()) {
        return false;
    }

    auto keys = newDconfig->keyList();

    for (auto key : keys) {
         // 无效/空/新配置已发生修改 的 key 无需迁移
        if (oldDconfig->isDefaultValue(key) || !newDconfig->isDefaultValue(key)) {
            qCWarning(dsLoaderLog()) << QStringLiteral("Value is default on oldConf or not default for newConf. Do not migrate dconfig from %1 to %2 for key %3").arg(oldConf).arg(newConf).arg(key);
            continue;
        }

        auto value = oldDconfig->value(key);
        if (!value.isValid()) {
            qCWarning(dsLoaderLog()) << QStringLiteral("Value is invaild. Do not migrate dconfig from %1 to %2 for key %3").arg(oldConf).arg(newConf).arg(key);
            continue;
        }

        qCInfo(dsLoaderLog()) << QStringLiteral("migrate dconfig from %1 to %2 for key %3").arg(oldConf).arg(newConf).arg(key);
        newDconfig->setValue(key, value);
    }

    return true;
}

DS_END_NAMESPACE
