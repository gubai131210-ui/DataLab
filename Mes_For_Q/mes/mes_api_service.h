#pragma once

#include "mes_types.h"

#include <QJsonArray>
#include <QObject>
#include <QStringList>
#include <QSet>
#include <QUrlQuery>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

using MesCallback = std::function<void(const ApiResult&)>;

// Network callbacks for a batch all execute on the owning Qt event loop.
// Workers share the allowance across SNs, even when a worker is reused.
struct MesReadBudget {
    explicit MesReadBudget(qint64 limit) : remaining(qMax<qint64>(1, limit)) {}
    qint64 remaining;
};

class MesApiService final : public QObject {
    Q_OBJECT
public:
    explicit MesApiService(const MesConfig& config, QObject* parent = nullptr);
    ~MesApiService() override;

    const MesConfig& config() const;
    void set_config(const MesConfig& config);
    // Used only by the read-only runners on their own network manager.
    void begin_batch_reads(std::shared_ptr<MesReadBudget> budget = {});
    qint64 remaining_batch_bytes() const;
    bool account_batch_bytes(qint64 amount);

    quint64 begin_request_generation();
    void abort_all();
    quint64 request_generation() const;

    void query_mo_list(const QueryLineBody& body, const QString& get_data_type,
                       const QString& mo_type, MesCallback callback);
    void query_line_info(const QueryLineBody& body, MesCallback callback);
    void jig_use_times(const QueryLineBody& body, const QString& cover_sn,
                       MesCallback callback);
    void get_sn_info(const QString& sn, MesCallback callback);
    void get_sn_route_info(const QString& sn, MesCallback callback);
    void panel_subsn_query(const QString& panel_or_subsn, MesCallback callback);
    void auto_generate_ssn(const QString& sn, const SnInfo& info, int encrypt_type,
                           MesCallback callback);
    void ssn_link(const SnInfo& info, const QString& ssn, MesCallback callback);
    void test_value_query(const SnInfo& info, const QString& test_item,
                          const QString& test_spec, MesCallback callback);
    void get_test_item_value(const QString& model, const QString& group,
                             MesCallback callback);
    void get_mo_sn(const SnInfo& info, int sn_type, int return_value,
                   MesCallback callback);
    void get_station_qty(const SnInfo& info, MesCallback callback);
    void get_mo_info(const QString& mo_type, const QString& mo, MesCallback callback);
    void get_mo_process_info(const SnInfo& info, int opcode_flag, MesCallback callback);
    void routing_check(const SnInfo& info, MesCallback callback);
    void automatic_check_list(const QJsonObject& check_value, const SnInfo& info,
                              int fix_info, MesCallback callback);
    void routing_update(const SnInfo& info, const SnTestResult& test_result,
                        MesCallback callback);
    void flexible_link(int link_type, const QStringList& sn_list, const SnInfo& info,
                       MesCallback callback);
    void query_flexible_link(const SnInfo& info, const QString& group,
                             MesCallback callback);
    void sn_link_cover(const QString& cover_sn, const QStringList& sn_list,
                       const SnInfo& info, MesCallback callback);
    void upload_test_item(const SnInfo& info, const QStringList& test_result,
                          MesCallback callback);
    void key_part_link(const SnInfo& info, int flag, MesCallback callback);
    void cover_sn_query(const QString& cover_sn, MesCallback callback);
    void query_sn_by_case(const QString& case_sn, MesCallback callback);

    static QVector<QString> test_result(const QString& item_name, const QString& start_time,
        bool is_import_data, const QString& data_name, const QString& unit,
        const QString& upper_limit, const QString& lower_limit, bool is_pass,
        const QString& test_value, const QString& end_time, bool final_result,
        const QString& remark = {});
    static QString test_results_json(const QString& item_name, const QString& start_time,
        bool is_import_data, const QString& data_name, const QString& unit,
        const QString& upper_limit, const QString& lower_limit, bool is_pass,
        const QString& test_value, const QString& end_time, bool final_result,
        const QString& remark = {});
    static QString test_value_routing(const SnInfo& info, const QString& test_item,
                                      const QString& test_spec);
    static QJsonObject post_body_with_defaults(const QJsonObject& body);

signals:
    void batchLimitReached(const QString& message);

private:
    void post(const QJsonObject& body, bool object_routing, MesCallback callback);
    void query_get(const QString& path, const QUrlQuery& query, MesCallback callback);
    ApiResult parse_post_response(const QByteArray& body, int status,
                                  bool object_routing) const;
    static QString join_routing(const QStringList& fields);
    static QJsonArray test_data_json(const QVector<QVector<QString>>& rows);
    static QJsonObject routing_data_json(const SnInfo& info);

    void track_reply(QNetworkReply* reply);
    void untrack_reply(QNetworkReply* reply);

    MesConfig config_;
    QNetworkAccessManager* manager_;
    QSet<QNetworkReply*> inflight_;
    quint64 request_generation_ = 0;
    bool batch_reads_ = false;
    std::shared_ptr<MesReadBudget> budget_;
};
