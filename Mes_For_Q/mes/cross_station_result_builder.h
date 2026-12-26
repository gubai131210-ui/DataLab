#pragma once

#include "cross_station_types.h"
#include "mes_types.h"
#include "xlsx_exporter.h"

#include <QStringList>
#include <QVariantList>
#include <QVector>

QStringList cross_station_result_headers();
CrossStationResultRow make_cross_station_pending_row(const CrossStationTask& task,
                                                     const QString& input_sn, int task_index);
CrossStationResultRow make_cross_station_direct_success(const CrossStationTask& task,
                                                        const QString& input_sn, int task_index,
                                                        const ApiResult& result);
CrossStationResultRow make_cross_station_flex_success(const CrossStationTask& task,
                                                      const QString& input_sn, int task_index,
                                                      const ApiResult& result,
                                                      const QString& used_sn);
CrossStationResultRow make_cross_station_final_failure(const CrossStationTask& task,
                                                       const QString& input_sn, int task_index,
                                                       const QString& direct_error,
                                                       int flex_sn_attempts);
QStringList cross_station_row_values(const CrossStationResultRow& row);
XlsxRow cross_station_export_row(const CrossStationResultRow& row);
QVector<XlsxRow> cross_station_export_rows(const QVector<CrossStationResultRow>& rows);
QString cross_station_task_column_prefix(const CrossStationTask& task);
QStringList cross_station_headers_wide(const QVector<CrossStationTask>& tasks);
QStringList cross_station_wide_task_values(const CrossStationResultRow* result);
struct CrossStationWideView {
    QStringList headers;
    QVector<QStringList> rows;
    QVector<QVector<bool>> cell_out_of_range;
};
QStringList pivot_cross_station_wide_row(const QString& sn, int sn_index,
                                         const QVector<CrossStationTask>& tasks,
                                         const QVector<CrossStationResultRow>& rows,
                                         QVector<bool>* out_flags);
CrossStationWideView pivot_cross_station_wide(const QStringList& input_sns,
                                              const QVector<CrossStationTask>& tasks,
                                              const QVector<CrossStationResultRow>& rows);
QVector<XlsxRow> cross_station_export_rows_wide(const CrossStationWideView& view);
QStringList extract_flex_sn_list(const QVariantList& flex_links);
QStringList flex_sns_from_response(const ApiResult& result);
QString normalized_test_spec(const QString& test_item, const QString& test_spec);
bool cross_station_task_key_equal(const CrossStationTask& left, const CrossStationTask& right);
// Return the number added or -1 when the merged profile would exceed the batch limit.
int append_unique_cross_station_tasks(QVector<CrossStationTask>& tasks,
                                      const QVector<CrossStationTask>& incoming);
