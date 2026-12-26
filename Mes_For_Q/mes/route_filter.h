#pragma once

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QVector>

struct RoutePassEntry {
    QString wip_group;
    QString pass_time_text;
};

struct RouteFilterResult {
    bool matched = false;
    QString pass_time_text;
    // Only true when this station appears but has no parseable timestamp.
    bool invalid_time = false;
};

QVector<RoutePassEntry> parse_route_description(const QString& text);
QDateTime parse_route_pass_time(const QString& text);
bool valid_route_description(const QString& text);
using RoutePassIndex = QHash<QString, RouteFilterResult>;
struct RouteIndexResult {
    RoutePassIndex routes;
    qint64 estimated_bytes = 0;
};
RouteIndexResult latest_route_pass_times(const QString& description,
                                         const QSet<QString>& requested_groups, qint64 allowance);
RouteFilterResult filter_route_for_wip_group(const QString& description,
                                             const QString& wip_group,
                                             const QDateTime& start,
                                             const QDateTime& end);
RouteFilterResult lookup_latest_pass_time_for_wip_group(const QString& description,
                                                          const QString& wip_group);
