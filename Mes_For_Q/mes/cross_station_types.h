#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <QVector>

struct CrossStationTask {
    QString line_name;
    QString wip_group;
    QString test_item;
    QString test_spec;

    bool operator==(const CrossStationTask& other) const {
        return line_name.compare(other.line_name, Qt::CaseInsensitive) == 0
            && wip_group.compare(other.wip_group, Qt::CaseInsensitive) == 0
            && test_item.compare(other.test_item, Qt::CaseInsensitive) == 0
            && test_spec.compare(other.test_spec, Qt::CaseInsensitive) == 0;
    }
};

inline size_t qHash(const CrossStationTask& task, size_t seed = 0) {
    // Match operator== even when a profile uses a different capitalization.
    return qHashMulti(seed, task.line_name.toCaseFolded(), task.wip_group.toCaseFolded(),
                      task.test_item.toCaseFolded(), task.test_spec.toCaseFolded());
}

enum class CrossStationQueryPath {
    None,
    Direct,
    FlexibleLink,
};

enum class CrossStationRowStatus {
    Pending,
    Querying,
    Succeeded,
    Failed,
};

struct CrossStationResultRow {
    int task_index = -1;
    CrossStationTask task;
    CrossStationRowStatus status = CrossStationRowStatus::Pending;
    CrossStationQueryPath query_path = CrossStationQueryPath::None;
    QString input_sn;
    QString used_sn;
    QString route_pass_time;
    QString test_value;
    QString upper_limit;
    QString lower_limit;
    QString error_message;
    bool out_of_range = false;
    bool filled = false;
    bool cancelled = false;
    bool previous_measurement = false;
    // A failed association lookup can apply to thousands of distinct direct
    // failures. Keep the shared diagnostic separate until rendering a cell.
    QString link_error;
};

struct CrossStationJobConfig {
    QString input_sn;
    QVector<CrossStationTask> tasks;
    int max_concurrency = 4;
    int max_retries = 2;
};

struct CrossStationJobStats {
    int total = 0;
    int succeeded = 0;
    int failed = 0;
    QString error;
    bool stopped = false;
};

struct BatchCrossStationJobConfig {
    QStringList input_sns;
    QVector<CrossStationTask> tasks;
    int max_concurrency = 4;
    int max_retries = 2;
    // Flat row indices (see batch_cross_station_flat_index) to query. Empty means every
    // row; a non-empty set re-runs only those rows and leaves the others untouched.
    QSet<int> only_flat_indices;
};

// A row is worth querying again when it failed or was never finished (e.g. after "停止").
inline bool cross_station_row_needs_retry(const CrossStationResultRow& row) {
    return row.status != CrossStationRowStatus::Succeeded;
}

inline int batch_cross_station_flat_index(int sn_index, int task_count, int task_index) {
    return sn_index * task_count + task_index;
}

QStringList parse_batch_sn_lines(const QString& text);
