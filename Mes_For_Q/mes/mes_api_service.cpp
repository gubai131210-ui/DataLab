#include "mes_api_service.h"

#include "md5_signer.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace {
ApiResult failure(const QString& message) {
    ApiResult result;
    result.fail_description = message;
    return result;
}
}

MesApiService::MesApiService(const MesConfig& config, QObject* parent)
    : QObject(parent), config_(config), manager_(new QNetworkAccessManager(this)) {}

MesApiService::~MesApiService() {
    abort_all();
}

quint64 MesApiService::begin_request_generation() {
    const QList<QNetworkReply*> replies = inflight_.values();
    for (QNetworkReply* reply : replies) {
        if (reply == nullptr) {
            continue;
        }
        reply->disconnect(this);
        if (reply->isRunning()) {
            reply->abort();
        }
        reply->deleteLater();
    }
    inflight_.clear();
    return ++request_generation_;
}

void MesApiService::abort_all() {
    const QList<QNetworkReply*> replies = inflight_.values();
    for (QNetworkReply* reply : replies) {
        if (reply == nullptr) {
            continue;
        }
        reply->disconnect(this);
        if (reply->isRunning()) {
            reply->abort();
        }
        reply->deleteLater();
    }
    inflight_.clear();
    ++request_generation_;
}

quint64 MesApiService::request_generation() const {
    return request_generation_;
}

void MesApiService::track_reply(QNetworkReply* reply) {
    if (reply == nullptr) {
        return;
    }
    inflight_.insert(reply);
    connect(reply, &QObject::destroyed, this, [this, reply]() { untrack_reply(reply); });
}

void MesApiService::untrack_reply(QNetworkReply* reply) {
    inflight_.remove(reply);
}

const MesConfig& MesApiService::config() const {
    return config_;
}

void MesApiService::set_config(const MesConfig& config) {
    config_ = config;
}

QString MesApiService::join_routing(const QStringList& fields) {
    return fields.join(QLatin1Char('}')) + QLatin1Char('}');
}

QJsonArray MesApiService::test_data_json(const QVector<QVector<QString>>& rows) {
    QJsonArray data;
    for (const QVector<QString>& row : rows) {
        QJsonArray item;
        for (const QString& value : row) {
            item.append(value);
        }
        data.append(item);
    }
    return data;
}

QJsonObject MesApiService::routing_data_json(const SnInfo& info) {
    return {
        {QStringLiteral("SN"), info.sn},
        {QStringLiteral("MO"), info.mo},
        {QStringLiteral("Model"), info.model},
        {QStringLiteral("Line"), info.wip_line},
        {QStringLiteral("Section"), info.wip_section},
        {QStringLiteral("Group"), info.wip_group},
        {QStringLiteral("Station"), info.wip_station}
    };
}

void MesApiService::post(const QJsonObject& body, bool object_routing,
                         MesCallback callback) {
    const QJsonObject request_body = post_body_with_defaults(body);
    const QByteArray json = QJsonDocument(request_body).toJson(QJsonDocument::Compact);
    const QString sign = Md5Signer::sign(config_.secret_key + QString::fromUtf8(json));
    const quint64 generation = request_generation_;
    QUrl url(config_.base_url() + QStringLiteral("/TDC/DELTA_DEAL_TEST_DATA_I"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("sign"), sign);
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("TokenID", config_.token_id.toUtf8());
    request.setRawHeader("Cookie", "req_time=" + QDateTime::currentDateTime()
        .toString(QStringLiteral("yyyy-MM-dd")) .toUtf8() + "+09%3A25%3A24");
    QNetworkReply* reply = manager_->post(request, json);
    track_reply(reply);
    QTimer* timer = new QTimer(reply);
    timer->setSingleShot(true);
    timer->start(config_.timeout_ms);
    connect(timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this,
            [reply, callback, object_routing, generation, this]() {
        untrack_reply(reply);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body_bytes = reply->readAll();
        ApiResult result = parse_post_response(body_bytes, status, object_routing);
        if (reply->error() != QNetworkReply::NoError && result.fail_description.isEmpty()) {
            result.fail_description = reply->errorString();
        }
        if (generation == request_generation_ && callback) {
            callback(result);
        }
        reply->deleteLater();
    });
}

QJsonObject MesApiService::post_body_with_defaults(const QJsonObject& body) {
    // ApiBody in the reference C# client serializes this field between routingData
    // and testData. ApiBody1 uses an object routingData and keeps ReturnFixInfo nested.
    if (!body.value(QStringLiteral("routingData")).isString()
        || body.contains(QStringLiteral("ReturnFixInfo"))) {
        return body;
    }
    QJsonObject normalized{
        {QStringLiteral("factory"), body.value(QStringLiteral("factory"))},
        {QStringLiteral("testType"), body.value(QStringLiteral("testType"))},
        {QStringLiteral("routingData"), body.value(QStringLiteral("routingData"))},
        {QStringLiteral("ReturnFixInfo"), QStringLiteral("1")},
        {QStringLiteral("testData"), body.value(QStringLiteral("testData"))}
    };
    for (auto it = body.begin(); it != body.end(); ++it) {
        if (!normalized.contains(it.key())) {
            normalized.insert(it.key(), it.value());
        }
    }
    return normalized;
}

void MesApiService::query_get(const QString& path, const QUrlQuery& query,
                              MesCallback callback) {
    QUrl url(config_.base_url() + path);
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setRawHeader("TokenID", config_.token_id.toUtf8());
    const quint64 generation = request_generation_;
    QNetworkReply* reply = manager_->get(request);
    track_reply(reply);
    QTimer* timer = new QTimer(reply);
    timer->setSingleShot(true);
    timer->start(config_.timeout_ms);
    connect(timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [reply, callback, generation, this]() {
        untrack_reply(reply);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body_bytes = reply->readAll();
        ApiResult result;
        result.http_status = status;
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(body_bytes, &error);
        if (document.isObject()) {
            result.raw_json = document.object();
            const QString state = result.raw_json.value(QStringLiteral("Result")).toString(
                result.raw_json.value(QStringLiteral("result")).toString());
            result.result = state.compare(QStringLiteral("OK"), Qt::CaseInsensitive) == 0;
            if (!result.result) {
                result.fail_description = result.raw_json.value(QStringLiteral("Message"))
                    .toString(result.raw_json.value(QStringLiteral("description")).toString());
            }
        } else {
            result.fail_description = error.errorString();
        }
        if (reply->error() != QNetworkReply::NoError && result.fail_description.isEmpty()) {
            result.fail_description = reply->errorString();
        }
        if (generation == request_generation_ && callback) {
            callback(result);
        }
        reply->deleteLater();
    });
}

ApiResult MesApiService::parse_post_response(const QByteArray& body, int status,
                                             bool object_routing) const {
    ApiResult result;
    result.http_status = status;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(body, &error);
    if (!document.isObject()) {
        result.fail_description = body.isEmpty() ? error.errorString()
                                                 : QString::fromUtf8(body);
        return result;
    }
    result.raw_json = document.object();
    const QString state = result.raw_json.value(QStringLiteral("result")).toString();
    result.result = state.compare(QStringLiteral("OK"), Qt::CaseInsensitive) == 0;
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    const QString description_text = description.isString()
        ? description.toString() : QString::fromUtf8(
            QJsonDocument(description.toObject()).toJson(QJsonDocument::Compact));
    const QStringList description_parts = description_text.split(QLatin1Char(':'));
    const QString first_part = description_parts.value(0);
    const bool object_check_failed = object_routing && description_parts.size() > 1
        && description_parts.value(1).contains(QStringLiteral("FAIL"), Qt::CaseInsensitive);
    if (status >= 400 || !result.result
        || first_part.compare(QStringLiteral("FAIL"), Qt::CaseInsensitive) == 0
        || object_check_failed) {
        result.result = false;
        if (object_routing && description.isObject()) {
            result.fail_description = description.toObject().value(QStringLiteral("checkRes"))
                .toString(description_text);
        } else {
            result.fail_description = description_text;
        }
    }
    return result;
}

void MesApiService::query_mo_list(const QueryLineBody& body, const QString& get_data_type,
                                  const QString& mo_type, MesCallback callback) {
    const QString source = config_.secret_key + QStringLiteral("EMP_NO") + body.emp_no
        + QStringLiteral("FACTORY") + body.factory + QStringLiteral("GETDATA_TYPE")
        + get_data_type + QStringLiteral("LINE_NAME") + body.line_name
        + QStringLiteral("MO_TYPE") + mo_type;
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("EMP_NO"), body.emp_no);
    query.addQueryItem(QStringLiteral("LINE_NAME"), body.line_name);
    query.addQueryItem(QStringLiteral("FACTORY"), body.factory);
    query.addQueryItem(QStringLiteral("GETDATA_TYPE"), get_data_type);
    query.addQueryItem(QStringLiteral("MO_TYPE"), mo_type);
    query.addQueryItem(QStringLiteral("sign"), Md5Signer::sign(source));
    query_get(QStringLiteral("/QueryData/MOList"), query, std::move(callback));
}

void MesApiService::query_line_info(const QueryLineBody& body, MesCallback callback) {
    const QString source = config_.secret_key + QStringLiteral("EMP_NO") + body.emp_no
        + QStringLiteral("LINE_NAME") + body.line_name + QStringLiteral("factory") + body.factory;
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("EMP_NO"), body.emp_no);
    query.addQueryItem(QStringLiteral("LINE_NAME"), body.line_name);
    query.addQueryItem(QStringLiteral("factory"), body.factory);
    query.addQueryItem(QStringLiteral("sign"), Md5Signer::sign(source));
    query_get(QStringLiteral("/QueryData/LineInfo"), query, std::move(callback));
}

void MesApiService::jig_use_times(const QueryLineBody& body, const QString& cover_sn,
                                  MesCallback callback) {
    const QString source = config_.secret_key + QStringLiteral("factory") + body.factory
        + QStringLiteral("FIXTURE_ID") + cover_sn;
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("factory"), body.factory);
    query.addQueryItem(QStringLiteral("FIXTURE_ID"), cover_sn);
    query.addQueryItem(QStringLiteral("sign"), Md5Signer::sign(source));
    query_get(QStringLiteral("/QueryData/JigUseTimes"), query, std::move(callback));
}

void MesApiService::get_sn_info(const QString& sn, MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("GET_SN_INFO")},
                     {QStringLiteral("routingData"), sn + QLatin1Char('}')},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, [callback](const ApiResult& source) {
        ApiResult result = source;
        if (result.result && result.raw_json.value(QStringLiteral("description")).isObject()) {
            result.object = result.raw_json.value(QStringLiteral("description"))
                .toObject().toVariantMap();
        }
        if (callback) {
            callback(result);
        }
    });
}

void MesApiService::get_sn_route_info(const QString& sn, MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("GET_SN_ROUTE_INFO")},
                     {QStringLiteral("routingData"), sn + QLatin1Char('}')},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::panel_subsn_query(const QString& panel_or_subsn, MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("PANEL_SUBSN_QUERY")},
                     {QStringLiteral("routingData"), panel_or_subsn + QLatin1Char('}')},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::auto_generate_ssn(const QString& sn, const SnInfo& info, int encrypt_type,
                                      MesCallback callback) {
    const QString routing = sn + QLatin1Char('}') + QString::number(encrypt_type)
        + QLatin1Char('}') + info.mo + QLatin1Char('}') + info.model + QLatin1Char('}')
        + info.wip_line + QLatin1Char('}') + info.wip_section + QLatin1Char('}')
        + info.wip_group + QLatin1Char('}') + info.wip_station + QLatin1Char('}');
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("AUTO_GENERATE_SSN")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::ssn_link(const SnInfo& info, const QString& ssn, MesCallback callback) {
    const QString routing = join_routing({info.sn, info.wip_line, info.wip_section,
        info.wip_group, info.wip_station, config_.employee_no, ssn});
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("SSN_LINK")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, [callback](const ApiResult& source) {
        ApiResult result = source;
        if (result.result && result.raw_json.value(QStringLiteral("description")).isObject()) {
            result.object = result.raw_json.value(QStringLiteral("description")).toObject()
                .toVariantMap();
        }
        if (callback) {
            callback(result);
        }
    });
}

void MesApiService::test_value_query(const SnInfo& info, const QString& test_item,
                                     const QString& test_spec, MesCallback callback) {
    const QString routing = test_value_routing(info, test_item, test_spec);
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("TEST_VALUE_QUERY")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

QString MesApiService::test_value_routing(const SnInfo& info, const QString& test_item,
                                          const QString& test_spec) {
    return join_routing({info.sn, info.wip_group, test_item, test_spec});
}

void MesApiService::get_test_item_value(const QString& model, const QString& group,
                                        MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("GET_PRINT_TEST_ITEM")},
                     {QStringLiteral("routingData"), join_routing({model, group})},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::get_mo_sn(const SnInfo& info, int sn_type, int return_value,
                              MesCallback callback) {
    if (return_value <= 0) {
        if (callback) {
            callback(failure(QStringLiteral("返回序号个数(ReturnValue)需大于0。")));
        }
        return;
    }
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("GET_MO_SN")},
                     {QStringLiteral("routingData"), join_routing({info.mo, info.model,
                         QString::number(sn_type), QString::number(return_value)})},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::get_station_qty(const SnInfo& info, MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("GET_STATION_QTY")},
                     {QStringLiteral("routingData"), join_routing({info.mo, info.model,
                         info.wip_line, info.wip_section, info.wip_group, info.wip_station})},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::get_mo_info(const QString& mo_type, const QString& mo,
                                MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("GET_MO_INFO")},
                     {QStringLiteral("routingData"), join_routing({mo_type, mo})},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::get_mo_process_info(const SnInfo& info, int opcode_flag,
                                        MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("GET_MO_PROCESS_INFO")},
                     {QStringLiteral("routingData"), join_routing({info.mo, info.model,
                         QString::number(opcode_flag), info.wip_group})},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, [callback, opcode_flag](const ApiResult& source) {
        ApiResult result = source;
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        if (description.isObject()) {
            const QJsonObject object = description.toObject();
            if (object.isEmpty()) {
                result.hint = QStringLiteral("服务器返回的 description 为空对象。");
            } else {
                QVariantMap map = object.toVariantMap();
                result.object = map;
                if (opcode_flag == 0 && object.value(QStringLiteral("process_info")).isArray()) {
                    const QJsonArray processes = object.value(QStringLiteral("process_info")).toArray();
                    if (!processes.isEmpty() && processes.first().isObject()) {
                        result.object = processes.first().toObject().toVariantMap();
                    }
                }
            }
        } else if (result.result) {
            result.hint = QStringLiteral("服务器未返回 description 字段。");
        }
        if (callback) {
            callback(result);
        }
    });
}

void MesApiService::routing_check(const SnInfo& info, MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("ROUTING_CHECK")},
                     {QStringLiteral("routingData"), join_routing({info.sn, info.mo, info.model,
                         info.wip_line, info.wip_section, info.wip_group, info.wip_station})},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::automatic_check_list(const QJsonObject& check_value, const SnInfo& info,
                                         int fix_info, MesCallback callback) {
    QJsonObject routing = routing_data_json(info);
    routing.insert(QStringLiteral("CheckType"), QStringLiteral("6"));
    routing.insert(QStringLiteral("CHECKVALUE"), check_value);
    routing.insert(QStringLiteral("ReturnFixInfo"), QString::number(fix_info));
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("AUTOMATIC_CHECK_LIST")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, true, [callback](const ApiResult& source) {
        ApiResult result = source;
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        if (result.result && description.isObject()) {
            result.object = description.toObject().value(QStringLiteral("FixtureList"))
                .toArray().toVariantList();
        }
        if (callback) {
            callback(result);
        }
    });
}

void MesApiService::routing_update(const SnInfo& info, const SnTestResult& test_result,
                                   MesCallback callback) {
    const QStringList routing = {
        info.sn, info.mo, info.model, info.wip_line, info.wip_section, info.wip_group,
        info.wip_station, test_result.error_code, test_result.result, test_result.employee,
        test_result.machine_no, test_result.test_program, test_result.test_desc,
        test_result.sub_test_program, test_result.sub_test_program_version, test_result.jig1,
        test_result.jig2, test_result.jig3, test_result.error_mark
    };
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("ROUTING_UPDATE")},
                     {QStringLiteral("routingData"), join_routing(routing)},
                     {QStringLiteral("testData"), test_data_json(test_result.test_data)}};
    post(body, false, std::move(callback));
}

void MesApiService::flexible_link(int link_type, const QStringList& sn_list,
                                  const SnInfo& info, MesCallback callback) {
    const QString routing = join_routing({QString::number(link_type), sn_list.join(QLatin1Char(';')),
        info.mo, info.model, info.wip_line, info.wip_section, info.wip_group, info.wip_station,
        info.emp_no, QStringLiteral("1")});
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("FLEXIBLE_LINK")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::query_flexible_link(const SnInfo& info, const QString& group,
                                        MesCallback callback) {
    QStringList fields{info.sn};
    if (!group.isEmpty()) {
        fields.append(group);
    }
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("QUERY_FLEXIBLE_LINK")},
                     {QStringLiteral("routingData"), join_routing(fields)},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, [callback](const ApiResult& source) {
        ApiResult result = source;
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        if (result.result && description.isObject()) {
            result.object = description.toObject().value(QStringLiteral("FlexSNinfo"))
                .toArray().toVariantList();
        }
        if (callback) {
            callback(result);
        }
    });
}

void MesApiService::sn_link_cover(const QString& cover_sn, const QStringList& sn_list,
                                  const SnInfo& info, MesCallback callback) {
    const QString products = sn_list.isEmpty() ? QString{} : sn_list.join(QLatin1Char(']'))
        + QLatin1Char(']');
    const QString routing = join_routing({cover_sn, products, info.wip_line, info.wip_section,
        info.wip_group, info.wip_station});
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("SN_LINK_COVER")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::upload_test_item(const SnInfo& info, const QStringList& test_result,
                                     MesCallback callback) {
    QJsonObject routing{{QStringLiteral("SN"), info.sn},
                        {QStringLiteral("MO"), info.mo},
                        {QStringLiteral("Model"), info.model},
                        {QStringLiteral("Line"), info.wip_line},
                        {QStringLiteral("Section"), info.wip_section},
                        {QStringLiteral("Group"), info.wip_group},
                        {QStringLiteral("Station"), info.wip_station}};
    QJsonArray items;
    for (const QString& value : test_result) {
        items.append(value);
    }
    routing.insert(QStringLiteral("TESTITEM"), items);
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("UPLOAD_TEST_ITEM")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, true, std::move(callback));
}

void MesApiService::key_part_link(const SnInfo& info, int flag, MesCallback callback) {
    QJsonObject routing{
        {QStringLiteral("SN"), info.sn},
        {QStringLiteral("moNumber"), info.mo},
        {QStringLiteral("modelName"), info.model},
        {QStringLiteral("lineName"), info.wip_line},
        {QStringLiteral("sectionName"), info.wip_section},
        {QStringLiteral("groupName"), info.wip_group},
        {QStringLiteral("stationName"), info.wip_station},
        {QStringLiteral("routingFlag"), QString::number(flag)},
        {QStringLiteral("empNo"), info.emp_no}
    };
    const QString routing_string = QString::fromUtf8(
        QJsonDocument(routing).toJson(QJsonDocument::Compact)) + QStringLiteral("}");
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("KEYPART_LINK")},
                     {QStringLiteral("routingData"), routing_string},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::cover_sn_query(const QString& cover_sn, MesCallback callback) {
    const QString routing = QStringLiteral("\"\\\"") + cover_sn + QStringLiteral("\\\"}\"");
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("COVER_SN_QUERY")},
                     {QStringLiteral("routingData"), routing},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

void MesApiService::query_sn_by_case(const QString& case_sn, MesCallback callback) {
    QJsonObject body{{QStringLiteral("factory"), config_.factory},
                     {QStringLiteral("testType"), QStringLiteral("QUERY_SN_BY_CASE")},
                     {QStringLiteral("routingData"), QStringLiteral("\"") + case_sn
                         + QStringLiteral("\"}")},
                     {QStringLiteral("testData"), QJsonArray{}}};
    post(body, false, std::move(callback));
}

QVector<QString> MesApiService::test_result(const QString& item_name, const QString& start_time,
    bool is_import_data, const QString& data_name, const QString& unit,
    const QString& upper_limit, const QString& lower_limit, bool is_pass,
    const QString& test_value, const QString& end_time, bool final_result,
    const QString& remark) {
    return {item_name, start_time, is_import_data ? QStringLiteral("I") : QStringLiteral("O"),
        data_name, unit, upper_limit, lower_limit, is_pass ? QStringLiteral("0")
        : QStringLiteral("1"), test_value, remark, end_time,
        final_result ? QStringLiteral("0") : QStringLiteral("1")};
}

QString MesApiService::test_results_json(const QString& item_name, const QString& start_time,
    bool is_import_data, const QString& data_name, const QString& unit,
    const QString& upper_limit, const QString& lower_limit, bool is_pass,
    const QString& test_value, const QString& end_time, bool final_result,
    const QString& remark) {
    QJsonArray row;
    for (const QString& value : test_result(item_name, start_time, is_import_data, data_name,
                                             unit, upper_limit, lower_limit, is_pass, test_value,
                                             end_time, final_result, remark)) {
        row.append(value);
    }
    return QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact));
}
