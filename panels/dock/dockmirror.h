// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "appletdata.h"

namespace dock {

// The primary dock owns the legacy paths. Hex keeps connector names (including
// punctuation) distinct and valid as D-Bus object path components.
inline QString dockPathSuffix(const DS_NAMESPACE::DAppletData &data)
{
    if (!data.value(QStringLiteral("DockMirror")).toBool())
        return {};
    const auto name = data.value(QStringLiteral("DockScreen")).toString();
    return QStringLiteral("/screens/") + QString::fromLatin1(name.toUtf8().toHex());
}

} // namespace dock
