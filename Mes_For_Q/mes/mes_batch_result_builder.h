#pragma once

#include "mes_batch_types.h"
#include "mes_types.h"

#include <QStringList>

struct MesTestReading {
    QString value;
    QString upper;
    QString lower;
    bool out_of_range = false;
};

MesTestReading parse_test_reading(const ApiResult& result);
BatchRow build_get_sn_info_row(const BatchTask& task, const ApiResult& result);
QStringList flexible_link_headers(int link_count);
QStringList aligned_flexible_values(const QStringList& values, qsizetype width);
BatchRow build_flexible_link_row(const BatchTask& task, const ApiResult& result);
BatchRow build_test_value_row(const BatchTask& task, const ApiResult& result);
BatchRow build_time_range_test_value_row(const BatchTask& task, const ApiResult& result);
BatchRow build_test_value_failure_row(const BatchTask& task, const QString& error);
BatchRow build_time_range_test_value_failure_row(const BatchTask& task, const QString& error);
BatchRow build_cancelled_row(const BatchTask& task, const QString& api_name);
bool is_test_value_out_of_range(const QStringList& values, int value_column = 2);
int test_value_value_column_for_api(const QString& api_name);
QStringList batch_headers_for_api(const QString& api_name, const QVector<BatchRow>& rows);

struct TestValueWideView {
    QStringList headers;
    QVector<QStringList> rows;
    QVector<QVector<bool>> cell_out_of_range;
};

QStringList batch_headers_test_value_wide(const QVector<TestValueInput>& items,
                                          bool include_route_time = false);
TestValueWideView pivot_test_value_wide(const QStringList& input_sns,
                                        const QVector<TestValueInput>& items,
                                        const QVector<BatchRow>& task_rows,
                                        bool include_route_time = false);
