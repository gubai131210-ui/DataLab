#pragma once

#include <QHash>
#include <QSet>
#include <QStringList>

namespace mes_detail {

inline const QStringList& derived_column_suffixes() {
    static const QStringList values{QStringLiteral("_上限"), QStringLiteral("_下限"),
                                    QStringLiteral("_状态"), QStringLiteral("_过站时间")};
    return values;
}

inline bool reserved_column(const QString& name, const QHash<QString, int>& names) {
    if (name == QStringLiteral("输入SN") || name == QStringLiteral("过站时间")
        || name == QStringLiteral("序号"))
        return true;
    for (const auto& suffix : derived_column_suffixes()) {
        if (name.endsWith(suffix) && names.contains(name.chopped(suffix.size())))
            return true;
    }
    return false;
}

inline bool collides(const QString& name, const QHash<QString, int>& names) {
    if (names.contains(name))
        return true;
    for (const auto& suffix : derived_column_suffixes()) {
        if (names.contains(name + suffix))
            return true;
    }
    return false;
}

// Work only on item definitions. A long table can contain a million rows
// repeating the same labels, so never allocate or compare them per SN.
template <typename Items, typename ShortName, typename Identity, typename DetailedName>
QStringList measurement_labels(const Items& items, bool unique_columns, ShortName compact,
                               Identity identity, DetailedName detail) {
    QStringList labels;
    labels.reserve(items.size());
    QHash<QString, int> first;
    first.reserve(items.size());
    QSet<QString> ambiguous;
    for (int i = 0; i < items.size(); ++i) {
        const auto name = compact(items.at(i));
        labels.append(name);
        const int previous = first.value(name, -1);
        if (previous < 0)
            first.insert(name, i);
        else if (!(identity(items.at(previous)) == identity(items.at(i))))
            ambiguous.insert(name);
    }
    // Keep original names reserved so an expanded label cannot hide a later item.
    QHash<QString, int> suffixes;
    QHash<decltype(identity(items.at(0))), int> expanded_rows;
    for (int i = 0; i < labels.size(); ++i) {
        const auto& name = labels.at(i);
        const auto previous = first.value(name);
        const bool expand = ambiguous.contains(name) || reserved_column(name, first);
        // Repeated profile entries keep separate columns, but a long table
        // must still group observations under the same measurement name.
        if (!expand && (previous == i || !unique_columns))
            continue;
        if (!unique_columns) {
            const auto key = identity(items.at(i));
            const auto row = expanded_rows.value(key, -1);
            if (row >= 0) {
                labels[i] = labels.at(row);
                continue;
            }
            expanded_rows.insert(key, i);
        }
        const auto base = expand ? detail(items.at(i)) : name;
        auto candidate = base;
        while (collides(candidate, first))
            candidate = base + QLatin1Char('_') + QString::number(++suffixes[base] + 1);
        first.insert(candidate, i);
        labels[i] = candidate;
    }
    return labels;
}

}  // namespace mes_detail
