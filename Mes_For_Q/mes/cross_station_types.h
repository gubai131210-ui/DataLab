#pragma once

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
};

struct BatchCrossStationJobConfig {
    QStringList input_sns;
    QVector<CrossStationTask> tasks;
    int max_concurrency = 4;
    int max_retries = 2;
};

inline int batch_cross_station_flat_index(int sn_index, int task_count, int task_index) {
    return sn_index * task_count + task_index;
}

QStringList parse_batch_sn_lines(const QString& text);
