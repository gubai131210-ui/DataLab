#include "cross_station_result_builder.h"
#include "measurement_labels.h"
#include "mes_batch_types.h"

#include "mes_batch_result_builder.h"
#include "xlsx_exporter.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QSet>

namespace {

QString status_text(CrossStationRowStatus status) {
    switch (status) {
    case CrossStationRowStatus::Pending:
        return QStringLiteral("待查询");
    case CrossStationRowStatus::Querying:
        return QStringLiteral("查询中…");
    case CrossStationRowStatus::Succeeded:
        return QStringLiteral("成功");
    case CrossStationRowStatus::Failed:
        return QStringLiteral("失败");
    }
    return {};
}

QString path_text(CrossStationQueryPath path) {
    switch (path) {
    case CrossStationQueryPath::Direct:
        return QStringLiteral("直接查询");
    case CrossStationQueryPath::FlexibleLink:
        return QStringLiteral("灵活关联");
    case CrossStationQueryPath::None:
    default:
        return {};
    }
}

void apply_test_value_parts(CrossStationResultRow* row, const ApiResult& result) {
    const auto reading = parse_test_reading(result);
    row->test_value = reading.value;
    row->upper_limit = reading.upper;
    row->lower_limit = reading.lower;
    row->out_of_range = reading.out_of_range;
}

}  // namespace

QStringList cross_station_result_headers() {
    return {
        QStringLiteral("输入SN"),
        QStringLiteral("过站时间"),
        QStringLiteral("LineName"),
        QStringLiteral("WipGroup"),
        QStringLiteral("TestItem"),
        QStringLiteral("TestSpec"),
        QStringLiteral("测试参数值"),
        QStringLiteral("上限"),
        QStringLiteral("下限"),
        QStringLiteral("查询状态"),
        QStringLiteral("实际使用SN"),
        QStringLiteral("查询路径"),
        QStringLiteral("错误信息"),
    };
}

CrossStationResultRow make_cross_station_pending_row(const CrossStationTask& task,
                                                     const QString& input_sn, int task_index) {
    CrossStationResultRow row;
    row.task_index = task_index;
    row.task = task;
    row.input_sn = input_sn;
    row.status = CrossStationRowStatus::Pending;
    return row;
}

CrossStationResultRow make_cross_station_direct_success(const CrossStationTask& task,
                                                        const QString& input_sn, int task_index,
                                                        const ApiResult& result) {
    CrossStationResultRow row;
    row.task_index = task_index;
    row.task = task;
    row.input_sn = input_sn;
    row.used_sn = input_sn;
    row.status = CrossStationRowStatus::Succeeded;
    row.query_path = CrossStationQueryPath::Direct;
    apply_test_value_parts(&row, result);
    row.filled = true;
    return row;
}

CrossStationResultRow make_cross_station_flex_success(const CrossStationTask& task,
                                                      const QString& input_sn, int task_index,
                                                      const ApiResult& result,
                                                      const QString& used_sn) {
    CrossStationResultRow row;
    row.task_index = task_index;
    row.task = task;
    row.input_sn = input_sn;
    row.used_sn = used_sn;
    row.status = CrossStationRowStatus::Succeeded;
    row.query_path = CrossStationQueryPath::FlexibleLink;
    apply_test_value_parts(&row, result);
    row.filled = true;
    return row;
}

CrossStationResultRow make_cross_station_final_failure(const CrossStationTask& task,
                                                       const QString& input_sn, int task_index,
                                                       const QString& direct_error,
                                                       int flex_sn_attempts) {
    CrossStationResultRow row;
    row.task_index = task_index;
    row.task = task;
    row.input_sn = input_sn;
    row.status = CrossStationRowStatus::Failed;
    row.filled = true;
    if (flex_sn_attempts > 0) {
        row.error_message = QStringLiteral("直连失败：%1；已尝试 %2 个关联 SN。")
                                .arg(direct_error)
                                .arg(flex_sn_attempts);
    } else {
        row.error_message = QStringLiteral("直连失败：%1。").arg(direct_error);
    }
    return row;
}

static QString diagnostic_text(const CrossStationResultRow& row) {
    QString text = row.error_message;
    if (!row.link_error.isEmpty())
        text += QLatin1Char(' ') + row.link_error;
    if (row.previous_measurement)
        text.prepend(QStringLiteral("本次未取得测量值，保留上次读数。"));
    return text;
}

QStringList cross_station_row_values(const CrossStationResultRow& row) {
    return {
        row.input_sn,
        row.route_pass_time,
        row.task.line_name,
        row.task.wip_group,
        row.task.test_item,
        row.task.test_spec,
        row.test_value,
        row.upper_limit,
        row.lower_limit,
        status_text(row.status),
        row.used_sn,
        path_text(row.query_path),
        diagnostic_text(row),
    };
}

XlsxRow cross_station_export_row(const CrossStationResultRow& row) {
    XlsxRow output;
    output.values = cross_station_row_values(row);
    output.out_of_range = row.out_of_range;
    output.cell_out_of_range = QVector<bool>(output.values.size(), false);
    if (row.out_of_range && output.values.size() > 6)
        output.cell_out_of_range[6] = true;
    return output;
}

QVector<XlsxRow> cross_station_export_rows(const QVector<CrossStationResultRow>& rows) {
    QVector<XlsxRow> export_rows;
    export_rows.reserve(rows.size());
    for (const CrossStationResultRow& row : rows) {
        if (!row.filled && row.status != CrossStationRowStatus::Querying) {
            continue;
        }
        export_rows.append(cross_station_export_row(row));
    }
    return export_rows;
}

namespace {
template <class Links, class ReadSn>
QStringList distinct_flex_sns(const Links& flex_links, ReadSn read_sn) {
    QStringList sns;
    QSet<QString> seen;
    seen.reserve(flex_links.size());
    for (const auto& value : flex_links) {
        const QString sn = read_sn(value).trimmed();
        if (sn.isEmpty()) {
            continue;
        }
        const auto key = sn.toCaseFolded();
        if (!seen.contains(key)) {
            seen.insert(key);
            sns.append(sn);
        }
    }
    return sns;
}
}  // namespace

QStringList extract_flex_sn_list(const QVariantList& flex_links) {
    return distinct_flex_sns(flex_links, [](const QVariant& value) {
        return value.toMap().value(QStringLiteral("SN")).toString();
    });
}

QStringList flex_sns_from_response(const ApiResult& result) {
    const auto links = result.raw_json.value(QStringLiteral("description")).toObject()
                           .value(QStringLiteral("FlexSNinfo")).toArray();
    return distinct_flex_sns(links, [](const QJsonValue& value) {
        return value.toObject().value(QStringLiteral("SN")).toString();
    });
}

QString normalized_test_spec(const QString& test_item, const QString& test_spec) {
    Q_UNUSED(test_item);
    return test_spec.trimmed();
}

bool cross_station_task_key_equal(const CrossStationTask& left, const CrossStationTask& right) {
    return left == right;
}

int append_unique_cross_station_tasks(QVector<CrossStationTask>& tasks,
                                      const QVector<CrossStationTask>& incoming) {
    QSet<CrossStationTask> seen(tasks.cbegin(), tasks.cend());
    QVector<CrossStationTask> added;
    for (const auto& task : incoming) {
        const auto previous = seen.size();
        seen.insert(task);
        if (seen.size() == previous)
            continue;
        if (tasks.size() + added.size() >= kMesMaxBatchRows)
            return -1;
        added.append(task);
    }
    tasks += added;
    return static_cast<int>(added.size());
}

QString cross_station_task_column_prefix(const CrossStationTask& task) {
    QString prefix = task.line_name.trimmed() + QLatin1Char('/') + task.wip_group.trimmed()
        + QLatin1Char('/') + task.test_item.trimmed();
    if (task.test_spec.trimmed() != task.test_item.trimmed()) {
        prefix += QLatin1Char('/') + task.test_spec.trimmed();
    }
    return prefix;
}

QStringList cross_station_headers_wide(const QVector<CrossStationTask>& tasks) {
    QStringList headers{QStringLiteral("输入SN")};
    const auto prefixes = mes_detail::measurement_labels(tasks, true, cross_station_task_column_prefix,
        [](const CrossStationTask& task) { return task; },
        [](const CrossStationTask& task) {
            return QStringLiteral("线别「%1」 工站「%2」 TestItem「%3」 TestSpec「%4」")
                .arg(task.line_name, task.wip_group, task.test_item, task.test_spec);
        });
    for (const auto& prefix : prefixes) {
        headers << prefix + QStringLiteral("_过站时间")
                << prefix
                << prefix + QStringLiteral("_上限")
                << prefix + QStringLiteral("_下限")
                << prefix + QStringLiteral("_状态");
    }
    return headers;
}

QStringList cross_station_wide_task_values(const CrossStationResultRow* result) {
    if (result == nullptr || (!result->filled && result->status != CrossStationRowStatus::Querying)) {
        return {QString{}, QString{}, QString{}, QString{}, QString{}};
    }
    const QString status = result->status == CrossStationRowStatus::Failed
            && !result->error_message.isEmpty()
        ? QStringLiteral("失败: %1").arg(diagnostic_text(*result))
        : status_text(result->status);
    return {result->route_pass_time, result->test_value, result->upper_limit, result->lower_limit,
            status};
}

QStringList pivot_cross_station_wide_row(const QString& sn, int sn_index,
                                         const QVector<CrossStationTask>& tasks,
                                         const QVector<CrossStationResultRow>& rows,
                                         QVector<bool>* out_flags) {
    QStringList row{sn};
    QVector<bool> flags(row.size(), false);
    if (tasks.isEmpty()) {
        if (out_flags != nullptr) {
            *out_flags = flags;
        }
        return row;
    }

    const int task_count = tasks.size();
    for (int task_index = 0; task_index < task_count; ++task_index) {
        const int flat_index = sn_index * task_count + task_index;
        const CrossStationResultRow* source = flat_index >= 0 && flat_index < rows.size()
            ? &rows.at(flat_index) : nullptr;
        const bool value_out_of_range = source != nullptr && source->out_of_range
            && (source->filled || source->status == CrossStationRowStatus::Querying);
        row.append(cross_station_wide_task_values(source));
        flags << false << value_out_of_range << false << false << false;
    }
    if (out_flags != nullptr) {
        *out_flags = flags;
    }
    return row;
}

CrossStationWideView pivot_cross_station_wide(const QStringList& input_sns,
                                              const QVector<CrossStationTask>& tasks,
                                              const QVector<CrossStationResultRow>& rows) {
    CrossStationWideView view;
    view.headers = cross_station_headers_wide(tasks);
    if (tasks.isEmpty()) {
        return view;
    }

    view.rows.reserve(input_sns.size());
    view.cell_out_of_range.reserve(input_sns.size());
    for (int sn_index = 0; sn_index < input_sns.size(); ++sn_index) {
        QVector<bool> flags;
        const QStringList row = pivot_cross_station_wide_row(
            input_sns.at(sn_index), sn_index, tasks, rows, &flags);
        view.rows.append(row);
        view.cell_out_of_range.append(flags);
    }
    return view;
}

QVector<XlsxRow> cross_station_export_rows_wide(const CrossStationWideView& view) {
    QVector<XlsxRow> export_rows;
    export_rows.reserve(view.rows.size());
    for (int row_index = 0; row_index < view.rows.size(); ++row_index) {
        XlsxRow export_row;
        export_row.values = view.rows.at(row_index);
        export_row.cell_out_of_range = view.cell_out_of_range.value(row_index);
        export_row.out_of_range = false;
        for (bool flagged : export_row.cell_out_of_range) {
            if (flagged) {
                export_row.out_of_range = true;
                break;
            }
        }
        export_rows.append(export_row);
    }
    return export_rows;
}
