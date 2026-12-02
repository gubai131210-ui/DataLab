#include "cross_station_result_builder.h"

#include "mes_batch_result_builder.h"
#include "xlsx_exporter.h"

#include <QJsonValue>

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
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    const QStringList parts = result.result && description.isString()
        ? description.toString().split(QLatin1Char('}'), Qt::KeepEmptyParts)
        : QStringList{};
    row->test_value = parts.value(0);
    row->upper_limit = parts.value(1);
    row->lower_limit = parts.value(2);
    const QStringList probe_row{
        row->input_sn,
        row->task.test_item,
        row->task.test_spec,
        row->test_value,
        row->upper_limit,
        row->lower_limit,
        QStringLiteral("成功"),
        QString{}};
    // value/upper/lower live at columns 3/4/5 (not the batch default of 2).
    row->out_of_range = is_test_value_out_of_range(probe_row, 3);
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
        row.error_message,
    };
}

QVector<XlsxRow> cross_station_export_rows(const QVector<CrossStationResultRow>& rows) {
    QVector<XlsxRow> export_rows;
    export_rows.reserve(rows.size());
    for (const CrossStationResultRow& row : rows) {
        if (!row.filled && row.status != CrossStationRowStatus::Querying) {
            continue;
        }
        XlsxRow export_row;
        export_row.values = cross_station_row_values(row);
        export_row.out_of_range = row.out_of_range;
        export_row.cell_out_of_range = QVector<bool>(export_row.values.size(), false);
        if (row.out_of_range && export_row.values.size() > 6) {
            export_row.cell_out_of_range[6] = true;
        }
        export_rows.append(export_row);
    }
    return export_rows;
}

QStringList extract_flex_sn_list(const QVariantList& flex_links) {
    QStringList sns;
    for (const QVariant& value : flex_links) {
        const QVariantMap link = value.toMap();
        const QString sn = link.value(QStringLiteral("SN")).toString().trimmed();
        if (sn.isEmpty()) {
            continue;
        }
        bool exists = false;
        for (const QString& existing : sns) {
            if (existing.compare(sn, Qt::CaseInsensitive) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            sns.append(sn);
        }
    }
    return sns;
}

QString normalized_test_spec(const QString& test_item, const QString& test_spec) {
    Q_UNUSED(test_item);
    return test_spec.trimmed();
}

bool cross_station_task_key_equal(const CrossStationTask& left, const CrossStationTask& right) {
    return left == right;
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
    for (const CrossStationTask& task : tasks) {
        const QString prefix = cross_station_task_column_prefix(task);
        headers << prefix + QStringLiteral("_过站时间")
                << prefix
                << prefix + QStringLiteral("_上限")
                << prefix + QStringLiteral("_下限")
                << prefix + QStringLiteral("_状态");
    }
    return headers;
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
        QString route_pass_text;
        QString value_text;
        QString upper_text;
        QString lower_text;
        QString status_cell;
        bool value_out_of_range = false;
        if (flat_index >= 0 && flat_index < rows.size()) {
            const CrossStationResultRow& source = rows.at(flat_index);
            if (source.filled || source.status == CrossStationRowStatus::Querying) {
                route_pass_text = source.route_pass_time;
                value_text = source.test_value;
                upper_text = source.upper_limit;
                lower_text = source.lower_limit;
                status_cell = status_text(source.status);
                if (source.status == CrossStationRowStatus::Failed
                    && !source.error_message.isEmpty()) {
                    status_cell = QStringLiteral("失败: %1").arg(source.error_message);
                }
                value_out_of_range = source.out_of_range;
            }
        }
        row << route_pass_text << value_text << upper_text << lower_text << status_cell;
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
