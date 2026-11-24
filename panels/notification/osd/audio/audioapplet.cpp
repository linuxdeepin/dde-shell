// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audioapplet.h"

#include "pluginfactory.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusReply>

#include <DDBusSender>

namespace osd {

const QString audioService = QStringLiteral("org.deepin.dde.Audio1");
const QString audioPath = QStringLiteral("/org/deepin/dde/Audio1");
const QString audioSinkInterface = QStringLiteral("org.deepin.dde.Audio1.Sink");

static DDBusSender audioInter()
{
    return DDBusSender().service(audioService)
        .path(audioPath)
        .interface(audioService);
}

static DDBusSender audioSinkInter(const QString &sinkPath)
{
    return DDBusSender().service(audioService)
        .path(sinkPath)
        .interface(audioSinkInterface);
}

static std::optional<QString> fetchDefaultSinkPath()
{
    QDBusReply<QVariant> defaultSink = audioInter().property("DefaultSink").get();
    if (!defaultSink.isValid()) {
        qWarning() << "Failed to fetch DefaultSink" << defaultSink.error();
        return std::nullopt;
    }
    return qdbus_cast<QDBusObjectPath>(defaultSink).path();
}

AudioApplet::AudioApplet(QObject *parent)
    : DApplet(parent)
{
}

bool AudioApplet::load()
{
    if (!DApplet::load())
        return false;

    // Subscribe before reading the initial state so changes during sync are delivered as well.
    QDBusConnection::sessionBus().connect(
        audioService, QString(),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
        this, SLOT(onAudioPropertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));

    return true;
}

bool AudioApplet::increaseVolume() const
{
    return m_increaseVolume;
}

void AudioApplet::setIncreaseVolume(bool newIncreaseVolume)
{
    if (m_increaseVolume == newIncreaseVolume)
        return;
    m_increaseVolume = newIncreaseVolume;
    emit increaseVolumeChanged();
}

void AudioApplet::sync()
{
    if (const auto sinkPath = fetchDefaultSinkPath())
        updateDefaultSink(*sinkPath);
}

void AudioApplet::updateDefaultSink(const QString &sinkPath)
{
    m_sinkPath = sinkPath;
    readSinkState(true, true);
    setIncreaseVolume(fetchIncreaseVolume());
    setIconName(fetchIconName());
}

void AudioApplet::readSinkState(bool readVolume, bool readMute)
{
    if (!readVolume && !readMute)
        return;

    if (m_sinkPath.isEmpty() || m_sinkPath == QStringLiteral("/")) {
        m_muted.reset();
        setVolumeValue(0.0);
        return;
    }

    auto sink = audioSinkInter(m_sinkPath);
    if (readMute) {
        const QDBusReply<QVariant> reply = sink.property("Mute").get();
        if (reply.isValid()) {
            m_muted = qdbus_cast<bool>(reply);
        } else {
            qWarning() << "Failed to fetch Mute" << reply.error();
            m_muted.reset();
        }
    }
    if (readVolume)
        setVolumeValue(fetchVolume(sink));
}

void AudioApplet::onAudioPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                          const QStringList &invalidated, const QDBusMessage &message)
{
    if (interface == audioService && message.path() == audioPath) {
        const auto defaultSink = changed.constFind(QStringLiteral("DefaultSink"));
        if (defaultSink != changed.cend()) {
            updateDefaultSink(qdbus_cast<QDBusObjectPath>(*defaultSink).path());
        } else if (invalidated.contains(QStringLiteral("DefaultSink"))) {
            sync();
        }
        return;
    }

    if (interface != audioSinkInterface || message.path() != m_sinkPath)
        return;

    const auto volume = changed.constFind(QStringLiteral("Volume"));
    const auto mute = changed.constFind(QStringLiteral("Mute"));
    const bool hasVolume = volume != changed.cend();
    const bool hasMute = mute != changed.cend();
    const bool readVolume = !hasVolume && invalidated.contains(QStringLiteral("Volume"));
    const bool readMute = !hasMute && invalidated.contains(QStringLiteral("Mute"));
    if (!hasVolume && !hasMute && !readVolume && !readMute)
        return;

    if (hasMute)
        m_muted = mute->toBool();

    if (hasVolume)
        setVolumeValue(volume->toDouble());

    readSinkState(readVolume, readMute);
    setIconName(fetchIconName());
}

QString AudioApplet::fetchIconName() const
{
    if (!m_muted.has_value()) {
        return {};
    }

    if (*m_muted) {
        return "osd_volume_mute";
    }

    const double volume = m_volumeValue;

    QString level = "mute";
    if (volume > 0 && volume <= 0.33)
        level = "33";
    else if (volume > 0.33 && volume <= 0.66)
        level = "66";
    else if (volume > 0.66 && volume <= 1)
        level = "100";
    else if (volume > 1)
        level = "more";

    return QString("osd_volume_%1").arg(level);
}

double AudioApplet::fetchVolume(DDBusSender &sink) const
{
    QDBusReply<QVariant> volumeReply = sink.property("Volume").get();
    if (!volumeReply.isValid()) {
        qWarning() << "Failed to fetch Volume" << volumeReply.error();
        return 0.0;
    }

    return qdbus_cast<double>(volumeReply);
}

bool AudioApplet::fetchIncreaseVolume() const
{
    QDBusReply<QVariant> volumeReply = audioInter().property("IncreaseVolume").get();
    if (!volumeReply.isValid()) {
        qWarning() << "Failed to Volume IncreaseVolume" << volumeReply.error();
        return false;
    }

    return qdbus_cast<bool>(volumeReply);
}

QString AudioApplet::iconName() const
{
    return m_iconName;
}

void AudioApplet::setIconName(const QString &newIconName)
{
    if (m_iconName == newIconName)
        return;
    m_iconName = newIconName;
    emit iconNameChanged();
}

double AudioApplet::volumeValue() const
{
    return m_volumeValue;
}

void AudioApplet::setVolumeValue(double newVolumeValue)
{
    if (qFuzzyCompare(m_volumeValue, newVolumeValue))
        return;
    m_volumeValue = newVolumeValue;
    emit volumeValueChanged();
}

D_APPLET_CLASS(AudioApplet)

}

#include "audioapplet.moc"
