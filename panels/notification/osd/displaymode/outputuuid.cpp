// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "outputuuid.h"

OutputUuidV1::OutputUuidV1(struct ::treeland_output_uuid_v1 *object, const QString &headName, QObject *parent)
    : QObject(parent)
    , QtWayland::treeland_output_uuid_v1(object)
    , m_headName(headName)
{
}

OutputUuidV1::~OutputUuidV1()
{
    if (isInitialized())
        destroy();
}

void OutputUuidV1::treeland_output_uuid_v1_uuid(const QString &uuid)
{
    m_uuid = uuid;
    Q_EMIT uuidReceived(m_headName, uuid);
}

OutputUuidHeadManagerV1::OutputUuidHeadManagerV1()
    : QWaylandClientExtensionTemplate<OutputUuidHeadManagerV1>(1)
{
}

OutputUuidHeadManagerV1::~OutputUuidHeadManagerV1()
{
    if (isInitialized())
        destroy();
}

void OutputUuidHeadManagerV1::instantiate()
{
    initialize();
}

struct ::treeland_output_uuid_v1 *OutputUuidHeadManagerV1::getUuid(struct ::zwlr_output_head_v1 *head)
{
    if (!isInitialized() || !head)
        return nullptr;
    return get_uuid(head);
}
