#include "mes_types.h"

namespace {
QString value(const QJsonObject& json, const QString& key) {
    return json.value(key).toString();
}
}

QJsonObject sn_info_to_json(const SnInfo& info) {
    return {
        {QStringLiteral("SN"), info.sn},
        {QStringLiteral("MO"), info.mo},
        {QStringLiteral("Model"), info.model},
        {QStringLiteral("WipLine"), info.wip_line},
        {QStringLiteral("WipSection"), info.wip_section},
        {QStringLiteral("WipGroup"), info.wip_group},
        {QStringLiteral("WipStation"), info.wip_station},
        {QStringLiteral("EmpNo"), info.emp_no},
        {QStringLiteral("CaseSN"), info.case_sn},
        {QStringLiteral("SSN"), info.ssn},
        {QStringLiteral("MACSN"), info.mac_sn},
        {QStringLiteral("CustomerCode"), info.customer_code},
        {QStringLiteral("CustomerName"), info.customer_name},
        {QStringLiteral("MOVer"), info.mo_ver}
    };
}

SnInfo sn_info_from_json(const QJsonObject& json) {
    SnInfo info;
    info.sn = value(json, QStringLiteral("SN"));
    info.mo = value(json, QStringLiteral("MO"));
    info.model = value(json, QStringLiteral("Model"));
    info.wip_line = value(json, QStringLiteral("Wip Line"));
    if (info.wip_line.isEmpty()) {
        info.wip_line = value(json, QStringLiteral("WipLine"));
    }
    info.wip_section = value(json, QStringLiteral("Wip Section"));
    if (info.wip_section.isEmpty()) {
        info.wip_section = value(json, QStringLiteral("WipSection"));
    }
    info.wip_group = value(json, QStringLiteral("Wip Group"));
    if (info.wip_group.isEmpty()) {
        info.wip_group = value(json, QStringLiteral("WipGroup"));
    }
    info.wip_station = value(json, QStringLiteral("Wip Station"));
    if (info.wip_station.isEmpty()) {
        info.wip_station = value(json, QStringLiteral("WipStation"));
    }
    info.emp_no = value(json, QStringLiteral("EmpNo"));
    info.case_sn = value(json, QStringLiteral("CaseSN"));
    info.ssn = value(json, QStringLiteral("SSN"));
    info.mac_sn = value(json, QStringLiteral("MACSN"));
    info.customer_code = value(json, QStringLiteral("CustomerCode"));
    info.customer_name = value(json, QStringLiteral("CustomerName"));
    info.mo_ver = value(json, QStringLiteral("MOVer"));
    return info;
}

SnInfo make_direct_test_value_info(const QString& sn, const QString& wip_group) {
    SnInfo info;
    info.sn = sn;
    info.wip_group = wip_group;
    return info;
}

QJsonObject api_result_to_json(const ApiResult& result) {
    QJsonObject json = result.raw_json;
    json.insert(QStringLiteral("_clientResult"), result.result);
    if (!result.fail_description.isEmpty()) {
        json.insert(QStringLiteral("_failDescription"), result.fail_description);
    }
    if (!result.hint.isEmpty()) {
        json.insert(QStringLiteral("_hint"), result.hint);
    }
    if (result.http_status > 0) {
        json.insert(QStringLiteral("_httpStatus"), result.http_status);
    }
    return json;
}
