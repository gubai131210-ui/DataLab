#pragma once

#include "test_value_input.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

// The desktop views retain materialized results for retry, export and import.
// Check dimensions before allocating, including jobs started without a page.
inline constexpr int kMesMaxBatchRows = 1000000;
inline constexpr int kMesMaxConcurrency = 10;
inline constexpr int kMesMaxWideColumns = 16384;

// Wide views and their XLSX exports share the same column layout.
inline bool mes_wide_fits(qsizetype items, bool cross_station) {
    const int fixed = cross_station ? 1 : 2;
    const int stride = cross_station ? 5 : 4;
    return items >= 0 && items <= (kMesMaxWideColumns - fixed) / stride;
}

inline bool mes_batch_fits(qsizetype sn_count, qsizetype item_count) {
    return sn_count > 0 && item_count > 0 && sn_count <= kMesMaxBatchRows / item_count;
}

struct BatchRow {
    QStringList values;
    bool out_of_range = false;
    bool filled = false;
    bool cancelled = false;
};

// A failed SN lookup completes all its test items together. Keep just the
// previous formatted diagnostic so those cells share the same QString data.
class BatchStatusText {
public:
    QString format(const QString& status, const QString& error) {
        if (status != QStringLiteral("失败") || error.isEmpty())
            return status;
        if (error != error_) {
            error_ = error;
            display_ = QStringLiteral("失败: %1").arg(error);
        }
        return display_;
    }
private:
    QString error_;
    QString display_;
};

struct BatchTask {
    int index = 0;
    QString input_sn;
    TestValueInput test_item;
    QString route_pass_time;
    // Expanded tasks keep item/spec immutable. All SNs share one formatted label per item.
    QString item_label;
    // A confirmed no-match is distinct from a route request interrupted by Stop.
    bool route_checked = false;
};

struct BatchJobConfig {
    QString api_name;
    QVector<BatchTask> tasks;
    QStringList route_filter_input_sns;
    QVector<TestValueInput> test_items;
    QDateTime route_start_time;
    QDateTime route_end_time;
    QString wip_group;
    QString flexible_link_group;
    bool use_internal_sn_direct = true;
    int max_concurrency = 3;
    int max_retries = 2;
    bool reuse_route_times = false;
};

struct BatchJobStats {
    int total = 0;
    int succeeded = 0;
    int failed = 0;
    int route_failures = 0;
    QString error;
    bool stopped = false;
};

// Keeps the first occurrence of every SN, in input order. `removed` receives how many
// repeats were dropped. Comparison is exact: MES treats SNs as case-sensitive text.
QStringList dedupe_sn_list(const QStringList& sns, int* removed = nullptr);

// True for a finished row whose query did not succeed, including rows cancelled by "停止".
bool is_failed_batch_row(const BatchRow& row);
QString test_value_wide_item_prefix(const TestValueInput& item);
QStringList test_value_item_labels(const QVector<TestValueInput>& items, bool unique_columns = false);

QVector<BatchTask> expand_sn_batch_tasks(const QStringList& inputs);
QVector<BatchTask> expand_test_value_batch_tasks(const QStringList& inputs,
                                                 const QVector<TestValueInput>& items);
