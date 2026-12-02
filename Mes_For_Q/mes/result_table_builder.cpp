#include "result_table_builder.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QPair>
#include <QSet>

namespace {

QString value_text(const QJsonValue& value) {
    if (value.isString()) {
        return value.toString();
    }
    if (value.isBool()) {
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    }
    if (value.isDouble()) {
        return QString::number(value.toDouble());
    }
    if (value.isNull() || value.isUndefined()) {
        return {};
    }
    if (value.isObject()) {
        return QString::fromUtf8(
            QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    }
    return QString::fromUtf8(
        QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
}

ResultTableModel key_value_table(const QVector<QPair<QString, QString>>& pairs) {
    ResultTableModel model;
    model.columns = {QStringLiteral("字段"), QStringLiteral("值")};
    for (const auto& pair : pairs) {
        model.rows.append({pair.first, pair.second});
    }
    return model;
}

ResultTableModel object_as_key_value(const QJsonObject& object) {
    QVector<QPair<QString, QString>> pairs;
    for (auto it = object.begin(); it != object.end(); ++it) {
        pairs.append({it.key(), value_text(it.value())});
    }
    return key_value_table(pairs);
}

ResultTableModel array_of_objects(const QJsonArray& array) {
    ResultTableModel model;
    QSet<QString> seen;
    for (const QJsonValue& item : array) {
        if (!item.isObject()) {
            continue;
        }
        const QJsonObject object = item.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (!seen.contains(it.key())) {
                seen.insert(it.key());
                model.columns.append(it.key());
            }
        }
    }
    if (model.columns.isEmpty()) {
        model.columns = {QStringLiteral("值")};
        for (const QJsonValue& item : array) {
            model.rows.append({value_text(item)});
        }
        return model;
    }
    for (const QJsonValue& item : array) {
        QStringList row;
        const QJsonObject object = item.toObject();
        for (const QString& column : model.columns) {
            row.append(value_text(object.value(column)));
        }
        model.rows.append(row);
    }
    return model;
}

QJsonArray find_named_array(const QJsonObject& object, const QStringList& keys) {
    for (const QString& key : keys) {
        const QJsonValue value = object.value(key);
        if (value.isArray()) {
            return value.toArray();
        }
        if (value.isObject()) {
            const QJsonArray nested = find_named_array(value.toObject(), keys);
            if (!nested.isEmpty()) {
                return nested;
            }
        }
    }
    return {};
}

ResultTableModel status_table(const ApiResult& result) {
    QVector<QPair<QString, QString>> pairs = {
        {QStringLiteral("结果"), result.result ? QStringLiteral("OK") : QStringLiteral("FAIL")},
        {QStringLiteral("HTTP状态"), QString::number(result.http_status)}
    };
    if (!result.fail_description.isEmpty()) {
        pairs.append({QStringLiteral("失败说明"), result.fail_description});
    }
    if (!result.hint.isEmpty()) {
        pairs.append({QStringLiteral("提示"), result.hint});
    }
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (description.isString() && !description.toString().isEmpty()) {
        pairs.append({QStringLiteral("description"), description.toString()});
    }
    return key_value_table(pairs);
}

ResultTableModel split_route_info(const QString& text) {
    ResultTableModel model;
    model.columns = {QStringLiteral("组别"), QStringLiteral("过站时间")};
    const QStringList groups = text.split(QLatin1Char('}'), Qt::SkipEmptyParts);
    for (const QString& group : groups) {
        const QStringList parts = group.split(QLatin1Char(';'));
        model.rows.append({
            parts.value(0),
            parts.value(1)
        });
    }
    return model;
}

ResultTableModel split_panel_subsn(const QString& text) {
    ResultTableModel model;
    model.columns = {QStringLiteral("PANEL"), QStringLiteral("连片序号")};
    const QStringList parts = text.split(QLatin1Char('}'));
    const QString panel = parts.value(0);
    const QStringList children = parts.value(1).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    if (children.isEmpty()) {
        model.rows.append({panel, {}});
    } else {
        for (const QString& child : children) {
            model.rows.append({panel, child});
        }
    }
    return model;
}

ResultTableModel split_semicolon_list(const QString& text, const QString& column) {
    ResultTableModel model;
    model.columns = {column};
    const QStringList items = text.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (QString item : items) {
        item = item.trimmed();
        if (item.endsWith(QLatin1Char('}'))) {
            item.chop(1);
        }
        if (!item.isEmpty()) {
            model.rows.append({item});
        }
    }
    return model;
}

ResultTableModel split_test_value(const QString& text) {
    ResultTableModel model;
    model.columns = {
        QStringLiteral("测试参数值"),
        QStringLiteral("上限"),
        QStringLiteral("下限")
    };
    const QStringList parts = text.split(QLatin1Char('}'), Qt::SkipEmptyParts);
    model.rows.append({
        parts.value(0),
        parts.value(1),
        parts.value(2)
    });
    return model;
}

ResultTableModel split_station_qty(const QString& text) {
    ResultTableModel model;
    model.columns = {
        QStringLiteral("工单"), QStringLiteral("机种"), QStringLiteral("线"),
        QStringLiteral("段"), QStringLiteral("组"), QStringLiteral("站"),
        QStringLiteral("工单数量"), QStringLiteral("PASS数量"), QStringLiteral("FAIL数量")
    };
    const QStringList parts = text.split(QLatin1Char('}'), Qt::SkipEmptyParts);
    QStringList row;
    for (int index = 0; index < model.columns.size(); ++index) {
        row.append(parts.value(index));
    }
    model.rows.append(row);
    return model;
}

ResultTableModel description_string_table(const QString& api_name, const QString& text) {
    if (api_name == QLatin1String("GetSnRouteInfo")) {
        return split_route_info(text);
    }
    if (api_name == QLatin1String("PanelSubsnQuery")) {
        return split_panel_subsn(text);
    }
    if (api_name == QLatin1String("GetMoSn")) {
        return split_semicolon_list(text, QStringLiteral("序号"));
    }
    if (api_name == QLatin1String("TestValueQuery")) {
        return split_test_value(text);
    }
    if (api_name == QLatin1String("GetStationQty")) {
        return split_station_qty(text);
    }
    return key_value_table({{QStringLiteral("description"), text}});
}

ResultTableModel get_sn_info_table(const ApiResult& result) {
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (description.isObject()) {
        const QJsonObject object = description.toObject();
        const QStringList preferred = {
            QStringLiteral("SN"), QStringLiteral("MO"), QStringLiteral("Model"),
            QStringLiteral("Wip Line"), QStringLiteral("WipLine"),
            QStringLiteral("Wip Section"), QStringLiteral("WipSection"),
            QStringLiteral("Wip Group"), QStringLiteral("WipGroup"),
            QStringLiteral("Wip Station"), QStringLiteral("WipStation"),
            QStringLiteral("EmpNo"), QStringLiteral("CaseSN"), QStringLiteral("SSN"),
            QStringLiteral("MACSN"), QStringLiteral("CustomerCode"),
            QStringLiteral("CustomerName"), QStringLiteral("MOVer"),
            QStringLiteral("Next Group")
        };
        QVector<QPair<QString, QString>> pairs;
        QSet<QString> used;
        for (const QString& key : preferred) {
            if (!object.contains(key) || used.contains(key)) {
                continue;
            }
            used.insert(key);
            pairs.append({key, value_text(object.value(key))});
        }
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (!used.contains(it.key())) {
                pairs.append({it.key(), value_text(it.value())});
            }
        }
        return key_value_table(pairs);
    }
    return status_table(result);
}

ResultTableModel get_mo_process_table(const ApiResult& result) {
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (!description.isObject()) {
        return status_table(result);
    }
    const QJsonObject object = description.toObject();
    ResultTableModel model;
    model.columns = {
        QStringLiteral("类别"), QStringLiteral("字段"), QStringLiteral("值")
    };
    const auto append_object = [&](const QString& category, const QJsonObject& source) {
        for (auto it = source.begin(); it != source.end(); ++it) {
            if (it.value().isArray() || it.value().isObject()) {
                continue;
            }
            model.rows.append({category, it.key(), value_text(it.value())});
        }
    };
    append_object(QStringLiteral("基础信息"), object);
    const QJsonArray processes = object.value(QStringLiteral("process_info")).toArray();
    for (int index = 0; index < processes.size(); ++index) {
        const QJsonObject process = processes.at(index).toObject();
        append_object(QStringLiteral("制程%1").arg(index + 1), process);
        const QJsonArray stations = process.value(QStringLiteral("station_info")).toArray();
        for (int station_index = 0; station_index < stations.size(); ++station_index) {
            append_object(QStringLiteral("站别%1-%2").arg(index + 1).arg(station_index + 1),
                          stations.at(station_index).toObject());
        }
    }
    if (model.rows.isEmpty()) {
        return status_table(result);
    }
    return model;
}

}  // namespace

ResultTableModel build_result_table(const QString& api_name, const ApiResult& result) {
    if (api_name == QLatin1String("GetSnInfo") || api_name == QLatin1String("SSN_LINK")) {
        return get_sn_info_table(result);
    }
    if (api_name == QLatin1String("GetMoProcessInfo")) {
        return get_mo_process_table(result);
    }
    if (api_name == QLatin1String("QueryMOList")
        || api_name == QLatin1String("QueryLineInfo")
        || api_name == QLatin1String("JigUseTimes")) {
        const QJsonArray message = find_named_array(
            result.raw_json, {QStringLiteral("Message"), QStringLiteral("message")});
        if (!message.isEmpty()) {
            return array_of_objects(message);
        }
        return status_table(result);
    }
    if (api_name == QLatin1String("QueryFlexibleLink")) {
        const QJsonArray flex = find_named_array(
            result.raw_json, {QStringLiteral("FlexSNinfo")});
        if (!flex.isEmpty()) {
            return array_of_objects(flex);
        }
    }
    if (api_name == QLatin1String("AutomaticCheckList")) {
        const QJsonArray fixtures = find_named_array(
            result.raw_json, {QStringLiteral("FixtureList")});
        if (!fixtures.isEmpty()) {
            return array_of_objects(fixtures);
        }
    }
    if (api_name == QLatin1String("GetTestItemValue")) {
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        if (description.isArray()) {
            return array_of_objects(description.toArray());
        }
        const QJsonArray message = find_named_array(
            result.raw_json, {QStringLiteral("Message"), QStringLiteral("description")});
        if (!message.isEmpty()) {
            return array_of_objects(message);
        }
    }
    if (api_name == QLatin1String("GetMoInfo")) {
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        if (description.isObject()) {
            return object_as_key_value(description.toObject());
        }
    }

    if (api_name == QLatin1String("RoutingUpdate")
        || api_name == QLatin1String("RoutingCheck")
        || api_name == QLatin1String("FlexibleLink")
        || api_name == QLatin1String("SnLinkCover")
        || api_name == QLatin1String("KeyPartLink")
        || api_name == QLatin1String("UpLoadTestItem")
        || api_name == QLatin1String("AutoGenerateSsn")
        || api_name == QLatin1String("CoverSnQuery")
        || api_name == QLatin1String("QuerrySnByCase")) {
        return status_table(result);
    }

    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (description.isString() && !description.toString().trimmed().isEmpty()) {
        return description_string_table(api_name, description.toString());
    }
    if (description.isObject() && !description.toObject().isEmpty()) {
        const QJsonObject object = description.toObject();
        const QJsonArray nested = find_named_array(
            object, {QStringLiteral("FlexSNinfo"), QStringLiteral("FixtureList"),
                     QStringLiteral("process_info"), QStringLiteral("Message")});
        if (!nested.isEmpty()) {
            return array_of_objects(nested);
        }
        return object_as_key_value(object);
    }

    if (!result.raw_json.isEmpty()) {
        return object_as_key_value(result.raw_json);
    }
    return status_table(result);
}
