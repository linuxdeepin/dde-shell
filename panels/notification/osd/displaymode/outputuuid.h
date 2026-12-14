// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// treeland_output_uuid_v1 is defined by treeland-output-uuid-unstable-v1 and
// only referenced by the head protocol, so the uuid header must come first.
// Keep the order: clang-format would sort the head header before it.
// clang-format off
#include "qwayland-treeland-output-uuid-unstable-v1.h"
#include "qwayland-treeland-output-uuid-head-unstable-v1.h"
// clang-format on

#include <QObject>
#include <QWaylandClientExtension>

// Wraps one treeland_output_uuid_v1 object. The compositor emits the uuid event
// once right after the object is created.
class OutputUuidV1 : public QObject, public QtWayland::treeland_output_uuid_v1
{
    Q_OBJECT
public:
    OutputUuidV1(struct ::treeland_output_uuid_v1 *object, const QString &headName, QObject *parent = nullptr);
    ~OutputUuidV1() override;

    QString uuid() const
    {
        return m_uuid;
    }

Q_SIGNALS:
    void uuidReceived(const QString &headName, const QString &uuid);

protected:
    void treeland_output_uuid_v1_uuid(const QString &uuid) override;

private:
    QString m_headName;
    QString m_uuid;
};

class OutputUuidHeadManagerV1 : public QWaylandClientExtensionTemplate<OutputUuidHeadManagerV1>, public QtWayland::treeland_output_uuid_head_manager_v1
{
    Q_OBJECT
public:
    OutputUuidHeadManagerV1();
    ~OutputUuidHeadManagerV1() override;

    void instantiate();
    struct ::treeland_output_uuid_v1 *getUuid(struct ::zwlr_output_head_v1 *head);
};
