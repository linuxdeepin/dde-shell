// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "applet.h"

#include <QVariantMap>
#include <optional>

class QDBusMessage;
class DDBusSender;

namespace osd {

class AudioApplet : public DS_NAMESPACE::DApplet
{
    Q_OBJECT
    Q_PROPERTY(QString iconName READ iconName WRITE setIconName NOTIFY iconNameChanged FINAL)
    Q_PROPERTY(double volumeValue READ volumeValue NOTIFY volumeValueChanged FINAL)
    Q_PROPERTY(bool increaseVolume READ increaseVolume WRITE setIncreaseVolume NOTIFY increaseVolumeChanged FINAL)
public:
    explicit AudioApplet(QObject *parent = nullptr);
    bool load() override;

    double volumeValue() const;
    void setVolumeValue(double newVolumeValue);

    QString iconName() const;
    void setIconName(const QString &newIconName);

    double volumeRatio() const;
    void setVolumeRatio(double newVolumeRatio);

    bool increaseVolume() const;
    void setIncreaseVolume(bool newIncreaseVolume);

    Q_INVOKABLE void sync();

Q_SIGNALS:
    void volumeValueChanged();
    void iconNameChanged();
    void volumeRatioChanged();
    void increaseVolumeChanged();

private Q_SLOTS:
    void onAudioPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                  const QStringList &invalidated, const QDBusMessage &message);

private:
    void updateDefaultSink(const QString &sinkPath);
    void readSinkState(bool readVolume, bool readMute);
    QString fetchIconName() const;
    double fetchVolume(DDBusSender &sink) const;
    bool fetchIncreaseVolume() const;
private:
    double m_increaseVolume = 1.0;
    double m_volumeValue = 1.0;
    QString m_sinkPath;
    std::optional<bool> m_muted;
    QString m_iconName;
    double m_volumeRatio;
};

}
