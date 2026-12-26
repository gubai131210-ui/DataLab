#pragma once

#include <QStringList>
#include <QVector>

#include <functional>
#include <utility>

// The snapshot outlives the originating page. An empty row means this index
// was never queried (for example a cross-station batch stopped mid-run).
struct MesResultRows {
    qsizetype count = 0;
    std::function<QStringList(qsizetype)> row_at;

    QVector<QStringList> operator()() const {
        QVector<QStringList> rows;
        rows.reserve(count);
        for (qsizetype index = 0; index < count; ++index) {
            auto row = row_at(index);
            if (!row.isEmpty())
                rows.append(std::move(row));
        }
        return rows;
    }
};
