// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "displaymodecontroller.h"

#include "outputgroup.h"
#include "outputgroupmanager.h"
#include "wlroutputmanager.h"

#include <QDebug>
#include <QGuiApplication>
#include <QScreen>
#include <QtMath>

#include <algorithm>

namespace osd
{

DisplayModeController::DisplayModeController(QObject *parent)
    : QObject(parent)
    , m_wlr(std::make_unique<WlrOutputManager>())
    , m_groupManager(std::make_unique<OutputGroupManager>())
    , m_uuidHeadManager(std::make_unique<OutputUuidHeadManagerV1>())
{
    m_wlr->setParent(this);
    m_groupManager->setParent(this);
    m_uuidHeadManager->setParent(this);

    connect(m_wlr.get(), &WlrOutputManager::headsChanged, this, &DisplayModeController::onHeadsChanged);
    connect(m_wlr.get(), &WlrOutputManager::applyFinished, this, &DisplayModeController::onApplyFinished);
    connect(m_groupManager.get(), &OutputGroupManager::groupAdded, this, &DisplayModeController::onGroupAdded);
    connect(m_groupManager.get(), &OutputGroupManager::groupRemoved, this, &DisplayModeController::onGroupRemoved);

    m_wlr->instantiate();
    m_groupManager->instantiate();
    m_uuidHeadManager->instantiate();
}

DisplayModeController::~DisplayModeController() = default;

uchar DisplayModeController::displayMode() const
{
    for (const auto &state : m_groupStates) {
        if (!state.source.isEmpty() && !state.mirrors.isEmpty())
            return Merge;
    }

    return enabledHeadNames().size() > 1 ? Extend : Single;
}

QString DisplayModeController::primary() const
{
    return primaryName();
}

QStringList DisplayModeController::outputNames() const
{
    return headNames();
}

void DisplayModeController::switchMode(uchar mode, const QString &name)
{
    if (mode != Merge && mode != Extend && mode != Single)
        return;

    if (m_applying) {
        m_pendingSwitch = {true, mode, name};
        return;
    }

    const QStringList names = headNames();
    qInfo() << "display mode: switch requested, mode" << mode << "output" << name << "heads" << names;
    if (names.isEmpty())
        return;

    if (mode == Merge) {
        if (names.size() < 2)
            return;

        QString source = primaryName();
        if (!names.contains(source))
            source = names.constFirst();

        QStringList mirrors;
        for (const auto &headName : names) {
            if (headName == source)
                continue;
            OutputUuidV1 *uuid = m_uuidByHead.value(headName);
            if (!uuid || uuid->uuid().isEmpty()) {
                // Retry when the UUID event arrives.
                m_pendingSwitch = {true, mode, name};
                return;
            }
            mirrors.append(uuid->uuid());
        }

        OutputUuidV1 *sourceUuid = m_uuidByHead.value(source);
        if (!sourceUuid || sourceUuid->uuid().isEmpty()) {
            m_pendingSwitch = {true, mode, name};
            return;
        }

        // Copy mode mirrors enabled outputs only. Enable every output first and
        // resume this request once the compositor confirms the layout.
        if (enabledHeadNames().size() != names.size()) {
            m_pendingSwitch = {true, Merge, name};
            if (!applyLayoutForSwitch(Extend, {}))
                m_pendingSwitch = {};
            return;
        }

        createOrUpdateMirrorGroup(sourceUuid->uuid(), mirrors);
        return;
    }

    // Leaving copy mode: dissolve the mirror group first. The compositor
    // processes the dissolve request before the configuration that follows.
    if (!m_groupStates.isEmpty())
        dissolveGroups();

    if (!applyLayoutForSwitch(mode, name)) {
        // A configuration is already in flight; retry after it finishes.
        m_pendingSwitch = {true, mode, name};
    }
}

void DisplayModeController::onApplyFinished(bool ok)
{
    m_applying = false;

    if (!ok) {
        qWarning() << "display mode: applying the output configuration failed";
        // Do not retry a rejected layout automatically.
        m_pendingSwitch = {};
        refresh();
        Q_EMIT outputsChanged();
    }

    applyPendingSwitch();
}

void DisplayModeController::applyPendingSwitch()
{
    if (!m_pendingSwitch.valid)
        return;

    const PendingSwitch pending = m_pendingSwitch;
    m_pendingSwitch = {};
    switchMode(pending.mode, pending.name);
}

bool DisplayModeController::applyLayoutForSwitch(uchar mode, const QString &name)
{
    const QStringList names = headNames();
    if (names.isEmpty())
        return false;

    if (mode == Extend) {
        const QSet<QString> enabled(names.cbegin(), names.cend());
        m_applying = m_wlr->applyLayout(enabled, sideBySidePositions());
        return m_applying;
    }

    if (mode == Single) {
        if (!names.contains(name))
            return false;
        m_applying = m_wlr->applyLayout({name}, {{name, QPoint(0, 0)}});
        return m_applying;
    }

    return false;
}

void DisplayModeController::onHeadsChanged()
{
    const QVector<WlrOutputManager::Head> heads = m_wlr->heads();
    QSet<QString> currentNames;
    currentNames.reserve(heads.size());
    for (const auto &head : heads)
        currentNames.insert(head.name);

    const auto stale = m_uuidByHead.keys();
    for (const auto &headName : stale) {
        if (currentNames.contains(headName))
            continue;
        OutputUuidV1 *uuid = m_uuidByHead.take(headName);
        if (uuid)
            uuid->deleteLater();
        m_headObjectByHead.remove(headName);
    }

    for (const auto &head : heads) {
        if (!head.object)
            continue;
        const auto knownObject = m_headObjectByHead.value(head.name);
        if (m_uuidByHead.contains(head.name) && knownObject == head.object)
            continue;

        if (OutputUuidV1 *old = m_uuidByHead.take(head.name))
            old->deleteLater();

        auto *object = m_uuidHeadManager->getUuid(head.object);
        if (!object)
            continue;
        auto *uuid = new OutputUuidV1(object, head.name, this);
        connect(uuid, &OutputUuidV1::uuidReceived, this, &DisplayModeController::onUuidReceived);
        m_uuidByHead.insert(head.name, uuid);
        m_headObjectByHead.insert(head.name, head.object);
    }

    Q_EMIT outputsChanged();
    refresh();
    applyPendingSwitch();
}

void DisplayModeController::onGroupAdded(const QString &name)
{
    if (m_groupsByName.contains(name))
        return;

    auto *object = m_groupManager->getGroup(name);
    if (!object)
        return;

    auto *group = new OutputGroup(object);
    group->setParent(this);
    connectGroup(group);
    m_groupsByName.insert(name, group);
}

void DisplayModeController::onGroupRemoved(const QString &name)
{
    OutputGroup *group = m_groupsByName.take(name);
    if (!group)
        return;
    m_groupStates.remove(group);
    if (group == m_mirrorGroup)
        m_mirrorGroup = nullptr;
    group->deleteLater();
    refresh();
    Q_EMIT outputsChanged();
    applyPendingSwitch();
}

void DisplayModeController::onUuidReceived(const QString &headName, const QString &uuid)
{
    Q_UNUSED(headName);
    Q_UNUSED(uuid);
    Q_EMIT outputsChanged();
    refresh();
    applyPendingSwitch();
}

void DisplayModeController::refresh()
{
    const uchar mode = displayMode();
    if (mode != m_lastDisplayMode) {
        m_lastDisplayMode = mode;
        Q_EMIT displayModeChanged(mode);
    }
}

QString DisplayModeController::primaryName() const
{
    const QStringList names = headNames();
    if (names.isEmpty())
        return {};

    if (auto *screen = QGuiApplication::primaryScreen()) {
        if (names.contains(screen->name()))
            return screen->name();
    }

    const QStringList enabled = enabledHeadNames();
    if (!enabled.isEmpty())
        return enabled.constFirst();
    return names.constFirst();
}

QStringList DisplayModeController::headNames() const
{
    const QVector<WlrOutputManager::Head> heads = m_wlr->heads();
    QStringList names;
    names.reserve(heads.size());
    for (const auto &head : heads) {
        if (!head.name.isEmpty())
            names.append(head.name);
    }
    return names;
}

QStringList DisplayModeController::enabledHeadNames() const
{
    const QVector<WlrOutputManager::Head> heads = m_wlr->heads();
    QStringList names;
    names.reserve(heads.size());
    for (const auto &head : heads) {
        if (head.enabled && !head.name.isEmpty())
            names.append(head.name);
    }
    return names;
}

QHash<QString, QPoint> DisplayModeController::sideBySidePositions() const
{
    QVector<WlrOutputManager::Head> heads = m_wlr->heads();
    std::sort(heads.begin(), heads.end(), [](const auto &a, const auto &b) {
        return a.name < b.name;
    });

    QHash<QString, QPoint> positions;
    int x = 0;
    for (const auto &head : heads) {
        if (head.name.isEmpty())
            continue;
        positions.insert(head.name, QPoint(x, 0));

        QSize size(1920, 1080);
        if (head.currentMode >= 0 && head.currentMode < head.modes.size()) {
            size = head.modes.at(head.currentMode).size;
        } else {
            for (const auto &mode : head.modes) {
                if (mode.preferred) {
                    size = mode.size;
                    break;
                }
            }
        }

        if (head.transform == 90 || head.transform == 270)
            size.transpose();

        const double scale = head.scale > 0.0 ? head.scale : 1.0;
        x += qMax(1, qRound(size.width() / scale));
    }
    return positions;
}

void DisplayModeController::connectGroup(OutputGroup *group)
{
    Q_ASSERT(group);

    connect(group, &OutputGroup::nameAssigned, this, [this, group](const QString &name) {
        m_groupsByName.insert(name, group);
    });
    connect(group, &OutputGroup::stateChanged, this, [this, group](const QString &source, const QStringList &mirrors) {
        m_groupStates.insert(group, {source, mirrors});
        if (group == m_mirrorGroup && !source.isEmpty() && !mirrors.isEmpty())
            group->setPending(false);
        refresh();
    });
    connect(group, &OutputGroup::removed, this, [this, group]() {
        m_groupStates.remove(group);
        m_groupsByName.remove(group->name());
        if (group == m_mirrorGroup)
            m_mirrorGroup = nullptr;
        group->deleteLater();
        refresh();
        Q_EMIT outputsChanged();
        applyPendingSwitch();
    });
    connect(group, &OutputGroup::operationFailed, this, [this, group](uint32_t code, const QString &uuid) {
        qWarning() << "display mode: output group operation failed" << code << uuid;
        if (group != m_mirrorGroup)
            return;

        // Report the extended layout and drop the rejected group.
        dropMirrorGroup();
    });
}

void DisplayModeController::createOrUpdateMirrorGroup(const QString &source, const QStringList &mirrors)
{
    if (!m_mirrorGroup && m_groupsByName.size() == 1)
        m_mirrorGroup = m_groupsByName.constBegin().value();

    if (!m_mirrorGroup) {
        auto *object = m_groupManager->createGroup(source);
        if (!object) {
            qWarning() << "display mode: failed to create the output group";
            refresh();
            Q_EMIT outputsChanged();
            return;
        }
        auto *group = new OutputGroup(object);
        group->setParent(this);
        group->setPending(true);
        connectGroup(group);
        m_mirrorGroup = group;
    } else {
        m_mirrorGroup->requestSource(source);
    }

    const GroupState state = m_groupStates.value(m_mirrorGroup);
    for (const auto &mirror : state.mirrors) {
        if (!mirrors.contains(mirror))
            m_mirrorGroup->requestRemoveOutput(mirror);
    }
    for (const auto &mirror : mirrors) {
        if (!state.mirrors.contains(mirror))
            m_mirrorGroup->requestAddMirror(mirror);
    }
    m_mirrorGroup->commit();
}

void DisplayModeController::dissolveGroups()
{
    QSet<OutputGroup *> groups;
    for (auto *group : m_groupStates.keys())
        groups.insert(group);
    for (auto *group : m_groupsByName)
        groups.insert(group);

    for (auto *group : groups) {
        if (!group)
            continue;
        group->dissolve();
        group->deleteLater();
    }

    // Never let a later Merge request adopt a group that is being dissolved.
    m_groupStates.clear();
    m_groupsByName.clear();
    m_mirrorGroup = nullptr;
    refresh();
}

void DisplayModeController::dropMirrorGroup()
{
    if (!m_mirrorGroup)
        return;
    OutputGroup *group = m_mirrorGroup;
    m_mirrorGroup = nullptr;
    m_groupStates.remove(group);
    m_groupsByName.remove(group->name());
    group->dissolve();
    group->deleteLater();
    refresh();
    Q_EMIT outputsChanged();
}

} // namespace osd
