// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsglobal.h"
#include "constants.h"
#include "docksettings.h"

#include <QTimer>
#include <QLoggingCategory>

#include <QJsonObject>
#ifdef HAVE_DDE_API_EVENTLOGGER
#include <dde-api/eventlogger.hpp>
#endif

// Event IDs for dock settings (10-digit numbers)
constexpr qint64 EVENT_LOGGER_DOCK_CONFIG = 1000610006;

Q_LOGGING_CATEGORY(dockSettingsLog, "org.deepin.dde.shell.dock.docksettings")

const static QString keyPosition                = "Position";
const static QString keyHideMode                = "Hide_Mode";
const static QString keyDockSize                = "Dock_Size";
const static QString keyItemAlignment           = "Item_Alignment";
const static QString keyIndicatorStyle          = "Indicator_Style";
const static QString keyPluginsVisible           = "Plugins_Visible";
const static QString keyCardCurrent              = "cardCurrent";
const static QString keyCardAreaVisible          = "cardAreaVisible";
const static QString keyHiddenCardIds            = "hiddenCardIds";
const static QString keyShowInPrimary           = "Show_In_Primary";
const static QString keyLocked                  = "Locked";
const static QString keyEnableContextMenu       = "enableContextMenu";
const static QString keyEnableFashionMode       = "enableFashionMode";

namespace dock {

// Visibility is a plugin preference. Older settings used pluginId::itemKey.
static QString cardPluginId(const QString &id)
{
    const auto pluginId = id.section(QStringLiteral("::"), 0, 0);
    return pluginId == QLatin1String("AiAssistant") ? QStringLiteral("uos-ai") : pluginId;
}

static QStringList hiddenCardPlugins(QStringList ids)
{
    for (auto &id : ids)
        id = cardPluginId(id);
    ids.removeAll(QString());
    ids.removeDuplicates();
    return ids;
}

static QString hideMode2String(HideMode mode)
{
    switch (mode) {
    case HideMode::KeepShowing:
        return "keep-showing";
    case HideMode::KeepHidden:
        return "keep-hidden";
    case HideMode::SmartHide:
        return "smart-hide";
    default:
        return "keep-showing";
    }
}

static HideMode string2HideMode(const QString& modeStr)
{
    if ("keep-hidden" == modeStr)
        return HideMode::KeepHidden;
    if ("smart-hide" == modeStr)
        return HideMode::SmartHide;
    return HideMode::KeepShowing;
}

static QString position2String(Position position)
{
    switch (position) {
        case Position::Top:
            return "top";
        case Position::Right:
            return "right";
        case Position::Left:
            return "left";
        case Position::Bottom:
            return "bottom";
        default:
            return "bottom";
    }
}

static Position string2Position(const QString& modeStr)
{
    if (modeStr == "left") return Position::Left;
    else if (modeStr == "right") return Position::Right;
    else if (modeStr == "top") return Position::Top;
    else if (modeStr == "bottom") return Position::Bottom;
    return Position::Bottom;
}

static QString itemAlignment2String(const ItemAlignment& alignment)
{
    switch (alignment) {
        case ItemAlignment::LeftAlignment:
            return "left";
        case ItemAlignment::CenterAlignment:
            return "center";
        case ItemAlignment::FashionAlignment:
            return "fashion";
    }

    return "center";
}

void DockSettings::logDockConfig(std::optional<Position> pos, std::optional<ItemAlignment> align, const QString &reason) const
{
    QJsonObject payload;
    if (pos)
        payload.insert(QStringLiteral("shell_pos"), position2String(*pos));
    if (align)
        payload.insert(QStringLiteral("shell_dock_mode"), itemAlignment2String(*align));

#ifdef HAVE_DDE_API_EVENTLOGGER
    DDE_EventLogger::EventLogger::instance().writeEventLog(
        DDE_EventLogger::EventLoggerData(EVENT_LOGGER_DOCK_CONFIG, QStringLiteral("dock_config"), payload));
#endif
    qCInfo(dockSettingsLog) << "EventLogger: dock config" << reason << payload;
}

static ItemAlignment string2ItenAlignment(const QString& alignmentStr)
{
    if (alignmentStr == "left")
        return ItemAlignment::LeftAlignment;
    else if (alignmentStr == "center")
        return ItemAlignment::CenterAlignment;
    else if (alignmentStr == "fashion")
        return ItemAlignment::FashionAlignment;

    return ItemAlignment::CenterAlignment;
}

static QString indicatorStyle2String(IndicatorStyle mode)
{
    switch (mode) {
    case IndicatorStyle::Fashion:
        return "fashion";
    case IndicatorStyle::Efficient:
        return "efficient";
    default:
        return "fashion";
    }
}

static IndicatorStyle string2IndicatorStyle(const QString& modeStr)
{
    if ("fashion" == modeStr)
        return IndicatorStyle::Fashion;
    else if ("efficient" == modeStr)
        return IndicatorStyle::Efficient;
    return IndicatorStyle::Fashion;
}

DockSettings* DockSettings::instance()
{
    static DockSettings* dockSettings = nullptr;
    if (!dockSettings) {
        dockSettings = new DockSettings();
    }

    return dockSettings;
}

DockSettings::DockSettings(QObject* parent)
    : QObject(parent)
    , m_dockConfig(DConfig::create("org.deepin.dde.shell", "org.deepin.ds.dock", QString(), this))
    , m_writeTimer(new QTimer(this))
    , m_cardCurrentWriteTimer(new QTimer(this))
    , m_dockSize(dock::DEFAULT_DOCK_SIZE)
    , m_hideMode(dock::KeepShowing)
    , m_dockPosition(dock::Bottom)
    , m_alignment(dock::CenterAlignment)
    , m_style(dock::Fashion)
    , m_locked(false)
    , m_contextMenuEnabled(true)
{
    m_writeTimer->setSingleShot(true);
    m_writeTimer->setInterval(1000);
    m_cardCurrentWriteTimer->setSingleShot(true);
    m_cardCurrentWriteTimer->setInterval(1000);
    connect(m_cardCurrentWriteTimer, &QTimer::timeout, this, [this](){
        if (m_dockConfig) {
            m_dockConfig->setValue(keyCardCurrent, m_cardCurrent);
        }
    });
    qCInfo(dockSettingsLog) << "EventLogger initialized";
    init();
}

void DockSettings::init()
{
    if (m_dockConfig && m_dockConfig->isValid()) {
        m_dockSize = m_dockConfig->value(keyDockSize).toUInt();
        m_hideMode = string2HideMode(m_dockConfig->value(keyHideMode).toString());
        m_dockPosition = string2Position(m_dockConfig->value(keyPosition).toString());
        m_alignment = string2ItenAlignment(m_dockConfig->value(keyItemAlignment).toString());
        m_style = string2IndicatorStyle(m_dockConfig->value(keyIndicatorStyle).toString());
        m_pluginsVisible = m_dockConfig->value(keyPluginsVisible).toMap();
        m_cardCurrent = m_dockConfig->value(keyCardCurrent).toString();
        // Older FileBackend versions cannot read keys missing from the installed metadata.
        const auto keys = m_dockConfig->keyList();
        if (keys.contains(keyCardAreaVisible))
            m_cardAreaVisible = m_dockConfig->value(keyCardAreaVisible, true).toBool();
        if (keys.contains(keyHiddenCardIds))
            m_hiddenCardIds = hiddenCardPlugins(m_dockConfig->value(keyHiddenCardIds).toStringList());
        m_showInPrimary = m_dockConfig->value(keyShowInPrimary).toBool();
        m_locked = m_dockConfig->value(keyLocked).toBool();
        m_contextMenuEnabled = m_dockConfig->value(keyEnableContextMenu, true).toBool();
        m_fashionModeEnabled = m_dockConfig->value(keyEnableFashionMode, true).toBool();

        // Log dock config on startup - merge shell_pos and shell_dock_mode into one log entry
        logDockConfig(m_dockPosition, m_alignment, QStringLiteral("on startup"));

        connect(m_dockConfig.data(), &DConfig::valueChanged, this, [this](const QString& key){
            if (keyDockSize == key) {
                auto size = m_dockConfig->value(keyDockSize).toUInt();
                if (size == m_dockSize || size > dock::MAX_DOCK_SIZE || size < dock::MIN_DOCK_SIZE) return;
                m_dockSize = size;
                Q_EMIT dockSizeChanged(m_dockSize);
            } else if (keyHideMode == key) {
                auto hidemode = string2HideMode(m_dockConfig->value(keyHideMode).toString());
                if (hidemode == m_hideMode) return;
                m_hideMode = hidemode;
                Q_EMIT hideModeChanged(m_hideMode);
            } else if (keyPosition == key) {
                auto position = string2Position(m_dockConfig->value(keyPosition).toString());
                if (position == m_dockPosition) return;
                m_dockPosition = position;
                Q_EMIT positionChanged(m_dockPosition);
            } else if (keyItemAlignment == key) {
                auto alignment = string2ItenAlignment(m_dockConfig->value(keyItemAlignment).toString());
                if (alignment == m_alignment) return;
                m_alignment = alignment;
                Q_EMIT itemAlignmentChanged(m_alignment);
            } else if (keyIndicatorStyle == key) {
                auto style = string2IndicatorStyle(m_dockConfig->value(keyIndicatorStyle).toString());
                if (style == m_style) return;
                m_style = style;
                Q_EMIT indicatorStyleChanged(m_style);
            } else if (keyPluginsVisible == key) {
                auto pluginsVisible = m_dockConfig->value(keyPluginsVisible).toMap();
                setPluginsVisible(pluginsVisible);
            } else if (keyCardAreaVisible == key) {
                const bool visible = m_dockConfig->value(keyCardAreaVisible, true).toBool();
                if (visible == m_cardAreaVisible) return;
                m_cardAreaVisible = visible;
                Q_EMIT cardAreaVisibleChanged(visible);
            } else if (keyHiddenCardIds == key) {
                const auto ids = hiddenCardPlugins(m_dockConfig->value(keyHiddenCardIds).toStringList());
                if (ids == m_hiddenCardIds) return;
                m_hiddenCardIds = ids;
                Q_EMIT hiddenCardIdsChanged(ids);
            } else if (keyCardCurrent == key) {
                auto cardCurrent = m_dockConfig->value(keyCardCurrent).toString();
                if (cardCurrent == m_cardCurrent) return;
                // Set the value directly, going through setCardCurrent() would
                // write the value we have just read back to the config.
                m_cardCurrent = cardCurrent;
                Q_EMIT cardCurrentChanged(m_cardCurrent);
            } else if (keyShowInPrimary == key) {
                auto showInPrimary = m_dockConfig->value(keyShowInPrimary).toBool();
                if (showInPrimary == m_showInPrimary) return;
                m_showInPrimary = showInPrimary;
                Q_EMIT showInPrimaryChanged(m_showInPrimary);
            } else if (keyLocked == key) {
                auto locked = m_dockConfig->value(keyLocked).toBool();
                if (locked == m_locked) return;
                m_locked = locked;
                Q_EMIT lockedChanged(m_locked);
            } else if (keyEnableContextMenu == key) {
                const auto enabled = m_dockConfig->value(keyEnableContextMenu, true).toBool();
                if (enabled == m_contextMenuEnabled) return;
                m_contextMenuEnabled = enabled;
                Q_EMIT contextMenuEnabledChanged(m_contextMenuEnabled);
            } else if (keyEnableFashionMode == key) {
                const auto enabled = m_dockConfig->value(keyEnableFashionMode, true).toBool();
                if (enabled == m_fashionModeEnabled) return;
                m_fashionModeEnabled = enabled;
                Q_EMIT fashionModeEnabledChanged(m_fashionModeEnabled);
            }
        });
    } else {
        qCCritical(dockSettingsLog()) << "unable to create config for org.deepin.dde.dock";
    }
}

uint DockSettings::dockSize()
{
    return m_dockSize;
}

void DockSettings::setDockSize(const uint& size)
{
    if (size == m_dockSize) return;

    m_dockSize = size;
    Q_EMIT dockSizeChanged(m_dockSize);
    addWriteJob(dockSizeJob);
}

HideMode DockSettings::hideMode()
{
    return m_hideMode;
}

void DockSettings::setHideMode(const HideMode& mode)
{
    if (mode == m_hideMode) return;

    m_hideMode = mode;
    Q_EMIT hideModeChanged(m_hideMode);
    addWriteJob(hideModeJob);
}

Position DockSettings::position()
{
    return m_dockPosition;
}

void DockSettings::setPosition(const Position& position)
{
    if (position == m_dockPosition) return;

    m_dockPosition = position;
    Q_EMIT positionChanged(m_dockPosition);
    addWriteJob(positionJob);
    logDockConfig(position, std::nullopt, QStringLiteral("position changed"));
}

ItemAlignment DockSettings::itemAlignment()
{
    return m_alignment;
}

void DockSettings::setItemAlignment(const ItemAlignment& alignment)
{
    if (alignment == m_alignment) return;

    m_alignment = alignment;
    Q_EMIT itemAlignmentChanged(m_alignment);
    addWriteJob(itemAlignmentJob);
    logDockConfig(std::nullopt, alignment, QStringLiteral("itemAlignment changed"));
}

IndicatorStyle DockSettings::indicatorStyle()
{
    return m_style;
}

void DockSettings::setIndicatorStyle(const IndicatorStyle& style)
{
    if (style == m_style) return;

    m_style = style;
    Q_EMIT indicatorStyleChanged(style);
    addWriteJob(indicatorStyleJob);
}

QVariantMap DockSettings::pluginsVisible()
{
    return m_pluginsVisible;
}

void DockSettings::setPluginsVisible(const QVariantMap & pluginsVisible)
{
    if (m_pluginsVisible == pluginsVisible) {
        return;
    }
    m_pluginsVisible = pluginsVisible;
    m_dockConfig->setValue(keyPluginsVisible, QVariant::fromValue(m_pluginsVisible));
    Q_EMIT pluginsVisibleChanged(m_pluginsVisible);
}

bool DockSettings::cardAreaVisible() const
{
    return m_cardAreaVisible;
}

void DockSettings::setCardAreaVisible(bool visible)
{
    if (visible == m_cardAreaVisible)
        return;

    m_cardAreaVisible = visible;
    if (m_dockConfig && m_dockConfig->isValid())
        m_dockConfig->setValue(keyCardAreaVisible, visible);
    Q_EMIT cardAreaVisibleChanged(visible);
}

QStringList DockSettings::hiddenCardIds() const
{
    return m_hiddenCardIds;
}

void DockSettings::setCardVisible(const QString &pluginId, bool visible)
{
    const auto id = cardPluginId(pluginId);
    const bool wasVisible = !m_hiddenCardIds.contains(id);
    if (id.isEmpty() || wasVisible == visible)
        return;

    if (visible)
        m_hiddenCardIds.removeAll(id);
    else
        m_hiddenCardIds.append(id);
    if (m_dockConfig && m_dockConfig->isValid())
        m_dockConfig->setValue(keyHiddenCardIds, m_hiddenCardIds);
    Q_EMIT hiddenCardIdsChanged(m_hiddenCardIds);
}

QString DockSettings::cardCurrent() const
{
    return m_cardCurrent;
}

void DockSettings::setCardCurrent(const QString &cardCurrent)
{
    if (m_cardCurrent == cardCurrent) {
        return;
    }

    m_cardCurrent = cardCurrent;
    Q_EMIT cardCurrentChanged(m_cardCurrent);
    // The value changes on every card switch (wheel/swipe), write it lazily.
    m_cardCurrentWriteTimer->start();
}

void DockSettings::setShowInPrimary(bool newShowInPrimary)
{
    if (m_showInPrimary == newShowInPrimary) {
        return;
    }
    m_showInPrimary = newShowInPrimary;
    m_dockConfig->setValue(keyShowInPrimary, m_showInPrimary);
    Q_EMIT showInPrimaryChanged(m_showInPrimary);
}

bool DockSettings::showInPrimary() const
{
    return m_showInPrimary;
}

bool DockSettings::locked() const
{
    return m_locked;
}

bool DockSettings::contextMenuEnabled() const
{
    return m_contextMenuEnabled;
}

bool DockSettings::fashionModeEnabled() const
{
    return m_fashionModeEnabled;
}

void DockSettings::setLocked(bool newLocked)
{
    if (m_locked == newLocked) {
        return;
    }
    m_locked = newLocked;
    m_dockConfig->setValue(keyLocked, m_locked);
    Q_EMIT lockedChanged(m_locked);
}

void DockSettings::addWriteJob(WriteJob job)
{
    if (m_writeJob.contains(job)) return;

    m_writeJob.push_back(job);
    checkWriteJob();
}

void DockSettings::checkWriteJob()
{
    m_writeTimer->disconnect(this);
    if (m_writeJob.isEmpty()) return;

    auto job = m_writeJob.front();
    m_writeJob.pop_front();

    switch (job) {
    case dockSizeJob: {
        connect(m_writeTimer, &QTimer::timeout, this, [this](){
            m_dockConfig->setValue(keyDockSize, m_dockSize);
            checkWriteJob();
        });
        break;
    }
    case hideModeJob: {
        connect(m_writeTimer, &QTimer::timeout, this, [this](){
            m_dockConfig->setValue(keyHideMode, hideMode2String(m_hideMode));
            checkWriteJob();
        });
        break;
    }
    case positionJob: {
        connect(m_writeTimer, &QTimer::timeout, this, [this](){
            m_dockConfig->setValue(keyPosition, position2String(m_dockPosition));
            checkWriteJob();
        });
        break;
    }
    case itemAlignmentJob: {
        connect(m_writeTimer, &QTimer::timeout, this, [this](){
            m_dockConfig->setValue(keyItemAlignment, itemAlignment2String(m_alignment));
            checkWriteJob();
        });
        break;
    }
    case indicatorStyleJob: {
        connect(m_writeTimer, &QTimer::timeout, this, [this](){
            m_dockConfig->setValue(keyIndicatorStyle, indicatorStyle2String(m_style));
            checkWriteJob();
        });
        break;
    }
    }

    m_writeTimer->start();
}

}
