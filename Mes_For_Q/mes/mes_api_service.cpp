#include "mes_api_service.h"

#include "md5_signer.h"
#include "mes_batch_types.h"
#include "route_filter.h"

#include <QHttp1Configuration>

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

void guard_batch_response(QNetworkReply* reply, qint64 limit) {
    // Inspect the actual buffered size too: a chunked response has no Content-Length.
    reply->setReadBufferSize(limit + 1);
    const auto check = [reply, limit] {
        if (!reply->isRunning())
            return;
        if (reply->bytesAvailable() <= limit
            && reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() <= limit)
            return;
        reply->setProperty("mesTooLarge", true);
        reply->abort();
    };
    QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, check);
    QObject::connect(reply, &QIODevice::readyRead, reply, check);
}

void validate_batch_response(const QString& type, ApiResult& result) {
    if (!result.result)
        return;
    const auto description = result.raw_json.value(QStringLiteral("description"));
    bool valid = true;
    if (type == QLatin1String("GET_SN_INFO"))
        valid = !description.toObject().value(QStringLiteral("SN")).toString().trimmed().isEmpty();
    else if (type == QLatin1String("TEST_VALUE_QUERY")) {
        const auto text = description.toString();
        const auto end = text.indexOf(QLatin1Char('}'));
        valid = !(end < 0 ? QStringView(text) : QStringView(text).left(end)).trimmed().isEmpty();
    } else if (type == QLatin1String("QUERY_FLEXIBLE_LINK")) {
        const auto links = description.toObject().value(QStringLiteral("FlexSNinfo"));
        if (links.toArray().size() > 4095) {
            result.result = false;
            result.raw_json = {};
            result.fail_description = QStringLiteral("单条关联超过 4095 项，请缩小关联组范围。");
            return;
        }
        valid = links.isArray();
        const auto entries = links.toArray();
        for (const auto& entry : entries) {
            if (entry.toObject().value(QStringLiteral("SN")).toString().trimmed().isEmpty()) {
                valid = false;
                break;
            }
        }
    } else if (type == QLatin1String("GET_SN_ROUTE_INFO"))
        valid = description.isString() && valid_route_description(description.toString());
    if (!valid) {
        result.result = false;
        // An incomplete success must not trigger a business fallback to a different SN.
        result.raw_json = {};
        result.fail_description = QStringLiteral("%1 响应缺少有效数据。").arg(type);
    }
}

// The request timer aborts the reply, which Qt reports as OperationCanceledError.
// User-initiated aborts never reach here because abort_all() disconnects first.
bool apply_transport_failure(const QNetworkReply* reply, int http_status, int timeout_ms,
                             ApiResult* result) {
    const auto error = reply->error();
    if (error == QNetworkReply::NoError
        || (http_status >= 400 && error != QNetworkReply::OperationCanceledError)) {
        return false;
    }
    result->result = false;
    result->network_error = true;
    result->http_status = http_status;
    result->fail_description = error == QNetworkReply::OperationCanceledError
        ? QStringLiteral("请求超时：%1 秒内 MES 没有响应。").arg(timeout_ms / 1000.0, 0, 'g', 3)
        : QStringLiteral("网络错误：%1").arg(reply->errorString());
    return true;
}
}

MesApiService::MesApiService(const MesConfig& config, QObject* parent)
    : QObject(parent), config_(config), manager_(new QNetworkAccessManager(this)) {}

MesApiService::~MesApiService() {
    abort_all();
}

void MesApiService::begin_batch_reads(std::shared_ptr<MesReadBudget> budget) {
    begin_request_generation();
    batch_reads_ = true;
    budget_ = budget ? std::move(budget) : std::make_shared<MesReadBudget>(config_.batch_payload_limit);
}

qint64 MesApiService::remaining_batch_bytes() const {
    return budget_ ? budget_->remaining : 0;
}

bool MesApiService::account_batch_bytes(qint64 amount) {
    if (!budget_)
        return true;
    if (amount < 0 || amount > budget_->remaining) {
        emit batchLimitReached(QStringLiteral("本批返回数据量过大，已保留完成项，请分批查询。"));
        return false;
    }
    budget_->remaining -= amount;
    return true;
}

quint64 MesApiService::begin_request_generation() {
    abort_all();
    return request_generation_;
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
    if (batch_reads_) {
        // Qt fixes the per-host pool on first use. The runner still controls admissions.
        QHttp1Configuration http;
        http.setNumberOfConnectionsPerHost(kMesMaxConcurrency);
        request.setHttp1Configuration(http);
    }
    QNetworkReply* reply = manager_->post(request, json);
    track_reply(reply);
    QTimer* timer = new QTimer(reply);
    timer->setSingleShot(true);
    timer->start(config_.timeout_ms);
    connect(timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    const int timeout_ms = config_.timeout_ms;
    const auto type = batch_reads_ ? body.value(QStringLiteral("testType")).toString() : QString{};
    const auto limit = qBound(qint64{1}, config_.batch_response_limit, qint64{256} * 1024 * 1024);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, timer, callback = std::move(callback), object_routing,
             generation, timeout_ms, type, limit]() {
        timer->stop();
        untrack_reply(reply);
        reply->deleteLater();
        if (generation != request_generation_)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        ApiResult result;
        if (!type.isEmpty()
            && (reply->property("mesTooLarge").toBool() || reply->bytesAvailable() > limit)) {
            result.fail_description = QStringLiteral("单次 MES 响应超过 %1 字节，请缩小查询范围。").arg(limit);
        } else if (!apply_transport_failure(reply, status, timeout_ms, &result)) {
            const QByteArray bytes = reply->isOpen() ? reply->readAll() : QByteArray{};
            // Raw route history is transient. The cross-station runner bills its retained index.
            if (type != QLatin1String("GET_SN_ROUTE_INFO") && !account_batch_bytes(bytes.size()))
                return;
            result = parse_post_response(bytes, status, object_routing);
            if (!type.isEmpty())
                validate_batch_response(type, result);
            if (reply->error() != QNetworkReply::NoError && result.fail_description.isEmpty())
                result.fail_description = reply->errorString();
        }
        if (generation == request_generation_ && callback)
            callback(result);
    });
    if (batch_reads_)
        guard_batch_response(reply, limit);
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
    const int timeout_ms = config_.timeout_ms;
    connect(reply, &QNetworkReply::finished, this,
            [reply, callback, generation, timeout_ms, this]() {
        untrack_reply(reply);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // A reply aborted by the timeout timer is already closed.
        const QByteArray body_bytes = reply->isOpen() ? reply->readAll() : QByteArray{};
        ApiResult result;
        result.http_status = status;
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(body_bytes, &error);
        if (apply_transport_failure(reply, status, timeout_ms, &result)) {
            // Nothing to parse: the request never produced an HTTP response.
        } else if (document.isObject()) {
            result.raw_json = document.object();
            const QString state = result.raw_json.value(QStringLiteral("Result")).toString(
                result.raw_json.value(QStringLiteral("result")).toString());
            result.result = status >= 200 && status < 300
                && state.compare(QStringLiteral("OK"), Qt::CaseInsensitive) == 0;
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
        reply->deleteLater();
        if (generation == request_generation_ && callback) {
            callback(result);
        }
    });
}

ApiResult MesApiService::parse_post_response(const QByteArray& body, int status,
                                             bool object_routing) const {
    ApiResult result;
    result.http_status = status;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(body, &error);
    if (!document.isObject()) {
        const QString detail = body.isEmpty()
            ? QStringLiteral("MES 返回了空响应。")
            : QString::fromUtf8(body.left(500));
        result.fail_description = status >= 400
            ? QStringLiteral("HTTP %1：%2").arg(status).arg(detail)
            : detail;
        return result;
    }
    result.raw_json = document.object();
    const QString state = result.raw_json.value(QStringLiteral("result")).toString();
    result.result = state.compare(QStringLiteral("OK"), Qt::CaseInsensitive) == 0;
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (batch_reads_) {
        const QString text = description.toString();
        if (result.result && status >= 200 && status < 300
            && !text.startsWith(QLatin1String("FAIL:"), Qt::CaseInsensitive)
            && text.compare(QLatin1String("FAIL"), Qt::CaseInsensitive) != 0)
            return result;
        result.result = false;
        const auto message = description.isObject()
            ? description.toObject().value(QStringLiteral("checkRes")).toString() : text;
        result.fail_description = message.isEmpty()
            ? QStringLiteral("MES 查询失败（HTTP %1）。").arg(status) : message.left(2048);
        return result;
    }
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
    if (batch_reads_) {
        post(body, false, std::move(callback));
        return;
    }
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
    if (batch_reads_) {
        post(body, false, std::move(callback));
        return;
    }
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
