// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "qwayland-wlr-output-management-unstable-v1.h"

#include <QHash>
#include <QPoint>
#include <QSet>
#include <QSize>
#include <QVector>
#include <QWaylandClientExtension>

#include <memory>

class WlrOutputManagerPrivate;

class WlrOutputManager : public QWaylandClientExtensionTemplate<WlrOutputManager>, public QtWayland::zwlr_output_manager_v1
{
    Q_OBJECT
public:
    struct Mode {
        QSize size;
        int refresh = 0;
        bool preferred = false;
    };

    struct Head {
        struct ::zwlr_output_head_v1 *object = nullptr;
        QString name;
        QString description;
        bool enabled = false;
        QPoint position;
        int transform = 0;
        double scale = 1.0;
        QSize physicalSize;
        QVector<Mode> modes;
        int currentMode = -1;
    };

    explicit WlrOutputManager();
    ~WlrOutputManager() override;

    void instantiate();

    QVector<Head> heads() const;

    // Returns false while another configuration is in flight.
    bool applyLayout(const QSet<QString> &enabledNames, const QHash<QString, QPoint> &positions);

Q_SIGNALS:
    void headsChanged();
    void applyFinished(bool ok);

protected:
    void zwlr_output_manager_v1_head(struct ::zwlr_output_head_v1 *head) override;
    void zwlr_output_manager_v1_done(uint32_t serial) override;
    void zwlr_output_manager_v1_finished() override;

private:
    std::unique_ptr<WlrOutputManagerPrivate> d;
    bool m_configInFlight = false;
};
