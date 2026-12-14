// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "outputgroupmanager.h"
#include "outputuuid.h"
#include "wlroutputmanager.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>

#include <memory>

class OutputGroup;

namespace osd
{

// Drives display modes over the compositor protocols; Treeland provides no
// D-Bus display service.
class DisplayModeController : public QObject
{
    Q_OBJECT
public:
    enum Mode : uchar {
        Merge = 1,
        Extend = 2,
        Single = 3,
    };

    explicit DisplayModeController(QObject *parent = nullptr);
    ~DisplayModeController() override;

    uchar displayMode() const;
    QString primary() const;
    QStringList outputNames() const;
    void switchMode(uchar mode, const QString &name);

Q_SIGNALS:
    void outputsChanged();
    void displayModeChanged(uchar mode);

private:
    struct GroupState {
        QString source;
        QStringList mirrors;
    };

    struct PendingSwitch {
        bool valid = false;
        uchar mode = 0;
        QString name;
    };

    void onHeadsChanged();
    void onGroupAdded(const QString &name);
    void onGroupRemoved(const QString &name);
    void onUuidReceived(const QString &headName, const QString &uuid);
    void onApplyFinished(bool ok);

    void applyPendingSwitch();
    bool applyLayoutForSwitch(uchar mode, const QString &name);
    void refresh();
    QString primaryName() const;
    QStringList headNames() const;
    QStringList enabledHeadNames() const;
    QHash<QString, QPoint> sideBySidePositions() const;

    void connectGroup(OutputGroup *group);
    void createOrUpdateMirrorGroup(const QString &source, const QStringList &mirrors);
    void dissolveGroups();
    void dropMirrorGroup();

    std::unique_ptr<WlrOutputManager> m_wlr;
    std::unique_ptr<OutputGroupManager> m_groupManager;
    std::unique_ptr<OutputUuidHeadManagerV1> m_uuidHeadManager;

    QHash<QString, OutputUuidV1 *> m_uuidByHead;
    QHash<QString, struct ::zwlr_output_head_v1 *> m_headObjectByHead;
    QHash<QString, OutputGroup *> m_groupsByName;
    QHash<OutputGroup *, GroupState> m_groupStates;

    OutputGroup *m_mirrorGroup = nullptr;
    bool m_applying = false;
    PendingSwitch m_pendingSwitch;

    uchar m_lastDisplayMode = Extend;
};

} // namespace osd
