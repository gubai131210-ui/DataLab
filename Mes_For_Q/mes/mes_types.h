#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariant>
#include <QVector>

// Connection credentials live in mes_local_config.h, which is not tracked by git.
// Copy mes_local_config.example.h to mes_local_config.h and fill in the real values.
#if __has_include("mes_local_config.h")
#include "mes_local_config.h"
#endif
#ifndef MES_LOCAL_EMPLOYEE_NO
#define MES_LOCAL_EMPLOYEE_NO ""
#endif
#ifndef MES_LOCAL_SERVER_IP
#define MES_LOCAL_SERVER_IP ""
#endif
#ifndef MES_LOCAL_VIRTUAL_IP
#define MES_LOCAL_VIRTUAL_IP ""
#endif
#ifndef MES_LOCAL_SECRET_KEY
#define MES_LOCAL_SECRET_KEY ""
#endif
#ifndef MES_LOCAL_TOKEN_ID
#define MES_LOCAL_TOKEN_ID ""
#endif

struct ApiResult {
    bool result = false;
    QString fail_description;
    QJsonObject raw_json;
    QVariant object;
    QString hint;
    int http_status = 0;
    // True when no HTTP response arrived at all (timeout, refused, dropped connection).
    // Such failures say nothing about the data and are safe to retry.
    bool network_error = false;
};

struct QueryLineBody {
    QString emp_no;
    QString line_name;
    QString factory = QStringLiteral("WJ7");
};

struct SnInfo {
    QString sn;
    QString mo;
    QString model;
    QString wip_line;
    QString wip_section;
    QString wip_group;
    QString wip_station;
    QString emp_no;
    QString case_sn;
    QString ssn;
    QString mac_sn;
    QString customer_code;
    QString customer_name;
    QString mo_ver;
};

struct SnTestResult {
    QString error_code;
    QString result;
    QString employee;
    QString machine_no;
    QString test_program;
    QString test_desc;
    QString sub_test_program;
    QString sub_test_program_version;
    QString jig1;
    QString jig2;
    QString jig3;
    QString error_mark;
    QVector<QVector<QString>> test_data;
};

struct BaseInfo {
    QString mo;
    QString model;
    int mo_qty = 0;
};

struct ProcessInfo {
    int seq = 0;
    QString group;
    QString first_time;
    QString last_time;
    int pass_qty = 0;
    int fail_qty = 0;
    int total_pass = 0;
    int not_repaired = 0;
};

struct StationInfo {
    QString station;
    QString emp_no;
    int pass_qty = 0;
    int fail_qty = 0;
};

struct MoInfo {
    BaseInfo base_info;
    ProcessInfo process_info;
    StationInfo station_info;
};

struct MesConfig {
    QString factory = QStringLiteral("WJ7");
    QString employee_no = QStringLiteral(MES_LOCAL_EMPLOYEE_NO);
    QString server_ip = QStringLiteral(MES_LOCAL_SERVER_IP);
    QString virtual_ip = QStringLiteral(MES_LOCAL_VIRTUAL_IP);
    QString secret_key = QStringLiteral(MES_LOCAL_SECRET_KEY);
    QString token_id = QStringLiteral(MES_LOCAL_TOKEN_ID);
    int port = 10101;
    bool use_virtual_ip = false;
    int timeout_ms = 30000;
    qint64 batch_response_limit = 16 * 1024 * 1024;
    // Cumulative non-route bytes and estimated route index cost, across all workers.
    qint64 batch_payload_limit = 512LL * 1024 * 1024;

    QString base_url() const {
        const QString host = use_virtual_ip ? virtual_ip : server_ip;
        return QStringLiteral("http://%1:%2").arg(host).arg(port);
    }
};

QJsonObject sn_info_to_json(const SnInfo& info);
SnInfo sn_info_from_json(const QJsonObject& json);
SnInfo make_direct_test_value_info(const QString& sn, const QString& wip_group);
QJsonObject api_result_to_json(const ApiResult& result);
