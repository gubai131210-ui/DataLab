#include "mes_batch_result_builder.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QtGlobal>
#include <cmath>

namespace {

QStringList status_suffix(const ApiResult& result) {
    const bool success = result.result;
    return {success ? QStringLiteral("成功") : QStringLiteral("失败"),
            success ? QString{} : result.fail_description};
}

bool exceeds_specification(QStringView measurement, QStringView upper_text, QStringView lower_text) {
    bool value_ok = false;
    bool upper_ok = false;
    bool lower_ok = false;
    const double value = measurement.trimmed().toDouble(&value_ok);
    const double upper = upper_text.trimmed().toDouble(&upper_ok);
    const double lower = lower_text.trimmed().toDouble(&lower_ok);
    if (!value_ok || !std::isfinite(value)) {
        return false;
    }
    // An omitted opposite limit is a one-sided specification.
    return (lower_ok && std::isfinite(lower) && value < lower)
        || (upper_ok && std::isfinite(upper) && value > upper);
}

}  // namespace

MesTestReading parse_test_reading(const ApiResult& result) {
    if (!result.result)
        return {};
    const QString source = result.raw_json.value(QStringLiteral("description")).toString();
    QStringView remaining(source);
    auto next = [&remaining]() {
        const auto end = remaining.indexOf(QLatin1Char('}'));
        const auto part = end < 0 ? remaining : remaining.left(end);
        remaining = end < 0 ? QStringView{} : remaining.sliced(end + 1);
        return part.toString();
    };
    // Only the first three fields are part of a measurement. Never split an
    // arbitrarily long diagnostic suffix into a list of temporary strings.
    MesTestReading reading{next(), next(), next()};
    reading.out_of_range = exceeds_specification(reading.value, reading.upper, reading.lower);
    return reading;
}

int test_value_value_column_for_api(const QString& api_name) {
    if (api_name == QLatin1String("TimeRangeTestValueQuery")
        || api_name == QLatin1String("TestValueQuery")) {
        return 3;
    }
    return 2;
}

BatchRow build_get_sn_info_row(const BatchTask& task, const ApiResult& result) {
    BatchRow batch_row;
    QStringList row{task.input_sn};
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (result.result && description.isObject()) {
        const SnInfo info = sn_info_from_json(description.toObject());
        row << info.sn << info.mo << info.model << info.wip_line
            << info.wip_section << info.wip_group << info.wip_station
            << info.emp_no << info.case_sn << info.ssn << info.mac_sn
            << info.customer_code << info.customer_name << info.mo_ver;
    } else {
        row.append(QStringList(14, QString{}));
    }
    row << status_suffix(result);
    batch_row.values = row;
    batch_row.filled = true;
    return batch_row;
}

BatchRow build_flexible_link_row(const BatchTask& task, const ApiResult& result) {
    BatchRow batch_row;
    QStringList row{task.input_sn};
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    const QJsonArray links = result.result && description.isObject()
        ? description.toObject().value(QStringLiteral("FlexSNinfo")).toArray()
        : QJsonArray{};
    row.reserve(3 + 4 * links.size());
    for (const QJsonValue& link_value : links) {
        const QJsonObject link = link_value.toObject();
        row << link.value(QStringLiteral("SN")).toString()
            << link.value(QStringLiteral("Model")).toString()
            << link.value(QStringLiteral("LinkGroup")).toString()
            << link.value(QStringLiteral("ShippingSN")).toString();
    }
    row << status_suffix(result);
    batch_row.values = row;
    batch_row.filled = true;
    return batch_row;
}

static QString item_label(const BatchTask& task) {
    return task.item_label.isNull() ? test_value_wide_item_prefix(task.test_item) : task.item_label;
}

BatchRow build_test_value_row(const BatchTask& task, const ApiResult& result) {
    const auto reading = parse_test_reading(result);
    return {{task.input_sn, task.route_pass_time, item_label(task),
             reading.value, reading.upper, reading.lower,
             result.result ? QStringLiteral("成功") : QStringLiteral("失败"),
             result.result ? QString{} : result.fail_description}, reading.out_of_range, true};
}

BatchRow build_time_range_test_value_row(const BatchTask& task, const ApiResult& result) {
    return build_test_value_row(task, result);
}

BatchRow build_test_value_failure_row(const BatchTask& task, const QString& error) {
    return {{task.input_sn, task.route_pass_time, item_label(task),
             QString{}, QString{}, QString{}, QStringLiteral("失败"), error}, false, true};
}

BatchRow build_time_range_test_value_failure_row(const BatchTask& task, const QString& error) {
    return build_test_value_failure_row(task, error);
}

BatchRow build_cancelled_row(const BatchTask& task, const QString& api_name) {
    if (api_name == QLatin1String("TimeRangeTestValueQuery") || api_name == QLatin1String("TestValueQuery")) {
        auto row = build_test_value_failure_row(task, QStringLiteral("已停止"));
        row.cancelled = true;
        return row;
    }
    BatchRow batch_row;
    QStringList row{task.input_sn};
    if (api_name == QLatin1String("GetSnInfo")) {
        row.append(QStringList(14, QString{}));
    }
    row << QStringLiteral("失败") << QStringLiteral("已停止");
    batch_row.values = row;
    batch_row.filled = true;
    batch_row.cancelled = true;
    return batch_row;
}

bool is_test_value_out_of_range(const QStringList& values, int value_column) {
    if (value_column < 0 || value_column > values.size() - 3) {
        return false;
    }
    bool value_ok = false;
    bool upper_ok = false;
    bool lower_ok = false;
    const double value = values.at(value_column).trimmed().toDouble(&value_ok);
    const double upper = values.at(value_column + 1).trimmed().toDouble(&upper_ok);
    const double lower = values.at(value_column + 2).trimmed().toDouble(&lower_ok);
    if (!value_ok || !std::isfinite(value)) {
        return false;
    }
    // An omitted opposite limit is a one-sided specification.
    return (lower_ok && std::isfinite(lower) && value < lower)
        || (upper_ok && std::isfinite(upper) && value > upper);
}

QStringList batch_headers_test_value_wide(const QVector<TestValueInput>& items,
                                          bool include_route_time) {
    QStringList headers{QStringLiteral("输入SN")};
    if (include_route_time) {
        headers << QStringLiteral("过站时间");
    }
    const auto prefixes = test_value_item_labels(items, true);
    for (const auto& prefix : prefixes) {
        headers << prefix
                << prefix + QStringLiteral("_上限")
                << prefix + QStringLiteral("_下限")
                << prefix + QStringLiteral("_状态");
    }
    return headers;
}

TestValueWideView pivot_test_value_wide(const QStringList& input_sns,
                                        const QVector<TestValueInput>& items,
                                        const QVector<BatchRow>& task_rows,
                                        bool include_route_time) {
    TestValueWideView view;
    view.headers = batch_headers_test_value_wide(items, include_route_time);
    if (items.isEmpty()) {
        return view;
    }

    const int value_column = include_route_time ? 3 : 2;
    const int status_column = value_column + 3;
    const int error_column = value_column + 4;

    view.rows.reserve(input_sns.size());
    view.cell_out_of_range.reserve(input_sns.size());
    BatchStatusText status;
    for (int sn_index = 0; sn_index < input_sns.size(); ++sn_index) {
        QStringList row{input_sns.at(sn_index)};
        if (include_route_time) {
            row << QString{};
        }
        QVector<bool> flags(row.size(), false);
        for (int item_index = 0; item_index < items.size(); ++item_index) {
            const int task_index = sn_index * items.size() + item_index;
            QString value_text;
            QString upper_text;
            QString lower_text;
            QString status_text;
            bool value_out_of_range = false;
            if (task_index >= 0 && task_index < task_rows.size()
                && task_rows.at(task_index).filled) {
                const QStringList& source = task_rows.at(task_index).values;
                if (include_route_time && row.size() > 1 && source.size() > 1) {
                    row[1] = source.at(1);
                }
                value_text = source.value(value_column);
                upper_text = source.value(value_column + 1);
                lower_text = source.value(value_column + 2);
                status_text = status.format(source.value(status_column), source.value(error_column));
                value_out_of_range = task_rows.at(task_index).out_of_range;
            }
            row << value_text << upper_text << lower_text << status_text;
            flags << value_out_of_range << false << false << false;
        }
        view.rows.append(row);
        view.cell_out_of_range.append(flags);
    }
    return view;
}

QStringList batch_headers_for_api(const QString& api_name, const QVector<BatchRow>& rows) {
    if (api_name == QLatin1String("GetSnInfo")) {
        return {QStringLiteral("输入内容"), QStringLiteral("SN"), QStringLiteral("MO"),
            QStringLiteral("Model"), QStringLiteral("WipLine"), QStringLiteral("WipSection"),
            QStringLiteral("WipGroup"), QStringLiteral("WipStation"), QStringLiteral("EmpNo"),
            QStringLiteral("CaseSN"), QStringLiteral("SSN"), QStringLiteral("MACSN"),
            QStringLiteral("CustomerCode"), QStringLiteral("CustomerName"),
            QStringLiteral("MOVer"), QStringLiteral("查询状态"), QStringLiteral("错误信息")};
    }
    if (api_name == QLatin1String("TestValueQuery")) {
        return {QStringLiteral("输入SN"), QStringLiteral("过站时间"),
            QStringLiteral("TestItem/TestSpec"), QStringLiteral("测试参数值"),
            QStringLiteral("上限"), QStringLiteral("下限"), QStringLiteral("查询状态"),
            QStringLiteral("错误信息")};
    }
    if (api_name == QLatin1String("TimeRangeTestValueQuery")) {
        return {QStringLiteral("输入SN"), QStringLiteral("过站时间"),
            QStringLiteral("TestItem/TestSpec"), QStringLiteral("测试参数值"),
            QStringLiteral("上限"), QStringLiteral("下限"), QStringLiteral("查询状态"),
            QStringLiteral("错误信息")};
    }
    int max_links = 0;
    for (const BatchRow& row : rows) {
        if (!row.filled) {
            continue;
        }
        max_links = qMax(max_links, (row.values.size() - 3) / 4);
    }
    return flexible_link_headers(max_links);
}

QStringList flexible_link_headers(int link_count) {
    QStringList headers{QStringLiteral("输入内容")};
    for (int link = 1; link <= link_count; ++link) {
        headers << QStringLiteral("Link%1_SN").arg(link)
                << QStringLiteral("Link%1_Model").arg(link)
                << QStringLiteral("Link%1_LinkGroup").arg(link)
                << QStringLiteral("Link%1_ShippingSN").arg(link);
    }
    headers << QStringLiteral("查询状态") << QStringLiteral("错误信息");
    return headers;
}

QStringList aligned_flexible_values(const QStringList& values, qsizetype width) {
    if (values.size() < 3 || width <= values.size())
        return values;
    QStringList aligned = values;
    aligned.insert(values.size() - 2, width - values.size(), QString{});
    return aligned;
}
