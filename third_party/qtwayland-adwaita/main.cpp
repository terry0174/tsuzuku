// Copyright (C) 2023 Jan Grulich <jgrulich@redhat.com>
// Copyright (C) 2023 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only
// Qt-Security score:significant reason:default

#include <QtWaylandClient/private/qwaylanddecorationplugin_p.h>

#include "qwaylandadwaitadecoration_p.h"

QT_BEGIN_NAMESPACE

using namespace Qt::StringLiterals;

namespace QtWaylandClient {

class QWaylandTsuzukuDecorationPlugin : public QWaylandDecorationPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QWaylandDecorationFactoryInterface_iid FILE "tsuzuku.json")
public:
    QWaylandAbstractDecoration *create(const QString &key, const QStringList &params) override;
};

QWaylandAbstractDecoration *QWaylandTsuzukuDecorationPlugin::create(const QString &key, const QStringList &params)
{
    Q_UNUSED(params);
    // Tsuzuku: its own key (Qt's plugin keeps "adwaita" and "gnome").
    if (!key.compare("tsuzuku"_L1, Qt::CaseInsensitive))
        return new QWaylandTsuzukuDecoration();
    return nullptr;
}

}

QT_END_NAMESPACE

#include "main.moc"
