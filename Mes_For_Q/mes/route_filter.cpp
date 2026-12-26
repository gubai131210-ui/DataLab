#include "route_filter.h"

namespace {

template <typename Visitor>
void visit_route_entries(const QString& text, Visitor visit) {
    for (const auto group : QStringView(text).tokenize(QLatin1Char('}'))) {
        const auto split = group.indexOf(QLatin1Char(';'));
        const auto station = (split < 0 ? group : group.left(split)).trimmed();
        if (station.isEmpty())
            continue;
        auto time = split < 0 ? QStringView{} : group.mid(split + 1);
        const auto end = time.indexOf(QLatin1Char(';'));
        if (end >= 0)
            time = time.left(end);
        visit(station, time.trimmed());
    }
}

QDateTime parse_stamp(QStringView text) {
    const bool seconds = text.size() == 19;
    const bool fixed = (seconds || text.size() == 16)
        && (text[4] == u'/' || (seconds && text[4] == u'-'))
        && text[7] == text[4] && text[10] == u' ' && text[13] == u':'
        && (!seconds || text[16] == u':');
    if (fixed) {
        const auto pair = [text](qsizetype pos) {
            const int a = text[pos].unicode() - '0';
            const int b = text[pos + 1].unicode() - '0';
            return a >= 0 && a < 10 && b >= 0 && b < 10 ? 10 * a + b : -1;
        };
        const int century = pair(0), year = pair(2);
        const QDate date(100 * century + year, pair(5), pair(8));
        const QTime time(pair(11), pair(14), seconds ? pair(17) : 0);
        // QDateTime silently replaces an invalid QTime with midnight.
        if (century >= 0 && year >= 0 && date.isValid() && time.isValid()) {
            const QDateTime local(date, time);
            if (local.date() == date && local.time() == time)
                return local;
        }
    }
    const auto stamp = text.toString();
    for (const auto& format : {QStringLiteral("yyyy/MM/dd HH:mm:ss"),
                               QStringLiteral("yyyy-MM-dd HH:mm:ss"),
                               QStringLiteral("yyyy/MM/dd HH:mm")}) {
        const auto parsed = QDateTime::fromString(stamp, format);
        if (parsed.isValid())
            return parsed;
    }
    return {};
}

RouteFilterResult latest_matching(const QString& description, QStringView target,
                                  const QDateTime* start, const QDateTime* end) {
    if (target.isEmpty())
        return {};
    QDateTime latest;
    QStringView best;
    bool found = false;
    bool valid = false;
    visit_route_entries(description, [&](QStringView group, QStringView time) {
        if (group != target)
            return;
        found = true;
        const auto pass = parse_stamp(time);
        valid |= pass.isValid();
        if (!pass.isValid() || (start && (pass < *start || pass > *end)))
            return;
        if (!latest.isValid() || pass > latest) {
            latest = pass;
            best = time;
        }
    });
    return {latest.isValid(), best.toString(), found && !valid};
}

}  // namespace

QVector<RoutePassEntry> parse_route_description(const QString& text) {
    QVector<RoutePassEntry> entries;
    visit_route_entries(text, [&](QStringView group, QStringView time) {
        entries.append(RoutePassEntry{group.toString(), time.toString()});
    });
    return entries;
}

QDateTime parse_route_pass_time(const QString& text) {
    return parse_stamp(QStringView(text).trimmed());
}

bool valid_route_description(const QString& text) {
    // An empty history is a legitimate no-match. A corrupt success must not
    // result in the timestamp of a different SN being used for this reading.
    if (QStringView(text).trimmed().isEmpty())
        return true;
    for (const auto entry : QStringView(text).tokenize(QLatin1Char('}'))) {
        const auto split = entry.indexOf(QLatin1Char(';'));
        if (split <= 0 || entry.left(split).trimmed().isEmpty())
            continue;
        const auto time = entry.mid(split + 1);
        const auto end = time.indexOf(QLatin1Char(';'));
        if (parse_stamp((end < 0 ? time : time.left(end)).trimmed()).isValid())
            return true;
    }
    return false;
}

RouteFilterResult filter_route_for_wip_group(const QString& description,
                                             const QString& wip_group,
                                             const QDateTime& start,
                                             const QDateTime& end) {
    if (!start.isValid() || !end.isValid() || start > end)
        return {};
    return latest_matching(description, QStringView(wip_group).trimmed(), &start, &end);
}

RouteFilterResult lookup_latest_pass_time_for_wip_group(const QString& description,
                                                        const QString& wip_group) {
    return latest_matching(description, QStringView(wip_group).trimmed(), nullptr, nullptr);
}

RouteIndexResult latest_route_pass_times(const QString& description,
                                         const QSet<QString>& requested_groups, qint64 allowance) {
    RouteIndexResult result;
    // Include a cache slot even for a station miss. Each indexed timestamp has at most 19 characters.
    result.estimated_bytes = 96;
    QHash<QString, QDateTime> latest;
    visit_route_entries(description, [&](QStringView group, QStringView time) {
        if (result.estimated_bytes > allowance)
            return;
        const auto station = group.toString();
        if (!requested_groups.contains(station))
            return;
        if (!result.routes.contains(station)) {
            // Charge the key, timestamp, hash buckets and object overhead before allocating.
            result.estimated_bytes += 320 + 2 * station.size();
            if (result.estimated_bytes > allowance)
                return;
        }
        const auto pass = parse_stamp(time);
        auto& item = result.routes[station];
        if (!pass.isValid()) {
            item.invalid_time = !item.matched;
            return;
        }
        const auto found = latest.constFind(station);
        if (found == latest.cend() || pass > found.value()) {
            latest.insert(station, pass);
            item = {true, time.toString(), false};
        }
    });
    return result;
}
