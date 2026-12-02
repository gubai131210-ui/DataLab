#include "route_filter.h"

namespace {

bool is_within_range(const QDateTime& value, const QDateTime& start, const QDateTime& end) {
    return value.isValid() && value >= start && value <= end;
}

}  // namespace

QVector<RoutePassEntry> parse_route_description(const QString& text) {
    QVector<RoutePassEntry> entries;
    const QStringList groups = text.split(QLatin1Char('}'), Qt::SkipEmptyParts);
    for (const QString& group : groups) {
        const QStringList parts = group.split(QLatin1Char(';'));
        RoutePassEntry entry;
        entry.wip_group = parts.value(0).trimmed();
        entry.pass_time_text = parts.value(1).trimmed();
        if (!entry.wip_group.isEmpty()) {
            entries.append(entry);
        }
    }
    return entries;
}

QDateTime parse_route_pass_time(const QString& text) {
    const QString trimmed = text.trimmed();
    QDateTime parsed = QDateTime::fromString(trimmed, QStringLiteral("yyyy/MM/dd HH:mm:ss"));
    if (!parsed.isValid()) {
        parsed = QDateTime::fromString(trimmed, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    }
    if (!parsed.isValid()) {
        parsed = QDateTime::fromString(trimmed, QStringLiteral("yyyy/MM/dd HH:mm"));
    }
    return parsed;
}

RouteFilterResult filter_route_for_wip_group(const QString& description,
                                             const QString& wip_group,
                                             const QDateTime& start,
                                             const QDateTime& end) {
    RouteFilterResult result;
    const QString target_group = wip_group.trimmed();
    if (target_group.isEmpty() || !start.isValid() || !end.isValid()) {
        return result;
    }

    QDateTime latest_time;
    QString latest_text;
    for (const RoutePassEntry& entry : parse_route_description(description)) {
        if (entry.wip_group != target_group) {
            continue;
        }
        const QDateTime pass_time = parse_route_pass_time(entry.pass_time_text);
        if (!is_within_range(pass_time, start, end)) {
            continue;
        }
        if (!result.matched || pass_time > latest_time) {
            latest_time = pass_time;
            latest_text = entry.pass_time_text;
            result.matched = true;
        }
    }
    if (result.matched) {
        result.pass_time_text = latest_text;
    }
    return result;
}

RouteFilterResult lookup_latest_pass_time_for_wip_group(const QString& description,
                                                        const QString& wip_group) {
    RouteFilterResult result;
    const QString target_group = wip_group.trimmed();
    if (target_group.isEmpty()) {
        return result;
    }

    QDateTime latest_time;
    QString latest_text;
    for (const RoutePassEntry& entry : parse_route_description(description)) {
        if (entry.wip_group != target_group) {
            continue;
        }
        const QDateTime pass_time = parse_route_pass_time(entry.pass_time_text);
        if (!pass_time.isValid()) {
            continue;
        }
        if (!result.matched || pass_time > latest_time) {
            latest_time = pass_time;
            latest_text = entry.pass_time_text;
            result.matched = true;
        }
    }
    if (result.matched) {
        result.pass_time_text = latest_text;
    }
    return result;
}
