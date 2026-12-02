#pragma once

#include <QDateTime>
#include <QString>
#include <QVector>

struct RoutePassEntry {
    QString wip_group;
    QString pass_time_text;
};

struct RouteFilterResult {
    bool matched = false;
    QString pass_time_text;
};

QVector<RoutePassEntry> parse_route_description(const QString& text);
QDateTime parse_route_pass_time(const QString& text);
RouteFilterResult filter_route_for_wip_group(const QString& description,
                                             const QString& wip_group,
                                             const QDateTime& start,
                                             const QDateTime& end);
RouteFilterResult lookup_latest_pass_time_for_wip_group(const QString& description,
                                                          const QString& wip_group);
