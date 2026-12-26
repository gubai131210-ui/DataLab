#pragma once

#include "cross_station_types.h"
#include "mes_api_service.h"
#include "route_filter.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QVariantList>
#include <QVector>
#include <functional>

class CrossStationRunner final : public QObject {
    Q_OBJECT

public:
    explicit CrossStationRunner(MesApiService* service, QObject* parent = nullptr);

    bool is_running() const;
    void start(const CrossStationJobConfig& config, std::shared_ptr<MesReadBudget> budget = {});
    void request_stop();

signals:
    void rowUpdated(int index, const CrossStationResultRow& row);
    void progressChanged(int completed, int total, const QString& status);
    void phaseChanged(const QString& phase_name);
    void finished(const CrossStationJobStats& stats);

private:
    enum class Phase { None, Direct, LoadFlex, Fallback, Done };

    struct TaskRuntime {
        CrossStationResultRow result;
        QString direct_error;
        int flex_sn_index = 0;
        int flex_sn_attempts = 0;
        bool route_lookup_active = false;
    };

    bool current(quint64 generation) const;
    void begin_direct_phase();
    void dispatch_direct();
    void on_direct_finished(int task_index, const ApiResult& result, int attempt);
    void run_direct_with_retry(int task_index, int attempt);
    void begin_load_flex_phase();
    void request_flex(bool for_routes, int attempt);
    void on_flex_loaded(const ApiResult& result);
    void begin_fallback_phase();
    void dispatch_fallback();
    void start_fallback_task(int task_index);
    void on_fallback_resolved(int task_index, bool ok, const SnInfo& info);
    void request_fallback_value(int task_index, const SnInfo& info, int attempt);
    void lookup_used_sn(int task_index, const QString& sn);
    void on_fallback_test_finished(int task_index, const ApiResult& result, const QString& used_sn);
    void start_route_lookup(int task_index, CrossStationResultRow row);
    void finish_route_lookup(int task_index, const QString& pass_time, const QString& error = {});
    void try_route_for_sn(int task_index, const QString& sn, bool allow_flex_fallback);
    void begin_route_flex_tier1(int task_index);
    void continue_route_flex_tier1(int task_index, int flex_index);
    void continue_route_flex_tier2(int task_index, int flex_index);
    void ensure_flex_loaded_for_route(const std::function<void()>& continuation);
    void on_route_flex_loaded(const ApiResult& result);
    // One GET_SN_ROUTE_INFO / GET_SN_INFO per SN and job: the answer does not depend on
    // the task, so concurrent askers wait for the same request and later ones hit the cache.
    using RouteCallback = std::function<void(const RoutePassIndex& routes)>;
    using SnInfoCallback = std::function<void(bool ok, const SnInfo& info)>;

    void request_route_text(const QString& sn, int attempt);
    void lookup_route_pass_time(int task_index, const QString& sn, const QString& wip_group,
                                std::function<void(const QString& pass_time)> done);
    void fetch_sn_info(const QString& flex_sn, SnInfoCallback callback);
    void request_sn_info(const QString& flex_sn, int attempt);
    void complete_task(int task_index, CrossStationResultRow row);
    void fail_all_pending_with_flex_error(const QString& error);
    CrossStationResultRow link_failure(int index, const QString& shared_error);
    void maybe_finish();
    void finish_cancelled_rows(int first);
    void finish_job();
    void update_progress(const QString& status = {});
    static bool is_retriable_failure(const ApiResult& result);
    TaskRuntime& runtime_at(int index);

    // start()/request_stop() abort every request of the service they use, so the runner
    // works on a private service; sharing one would cancel other pages' requests.
    QPointer<MesApiService> config_source_;
    MesApiService* service_ = nullptr;
    CrossStationJobConfig config_;
    Phase phase_ = Phase::None;
    bool running_ = false;
    bool stop_requested_ = false;
    QString batch_error_;
    bool flex_loaded_ = false;
    bool flex_load_started_ = false;
    quint64 job_generation_ = 0;
    QElapsedTimer progress_clock_;
    bool dispatching_fallback_ = false;
    int active_count_ = 0;
    int completed_count_ = 0;
    QVector<TaskRuntime> runtimes_;
    QQueue<int> pending_direct_;
    QQueue<int> pending_fallback_;
    QStringList flex_sns_;
    QString flex_lookup_error_;
    QSet<QString> requested_groups_;
    QHash<QString, SnInfo> get_sn_cache_;
    QHash<QString, QString> get_sn_failed_;
    QSet<QString> resolution_errors_;
    QHash<QString, QVector<SnInfoCallback>> sn_info_waiters_;
    QHash<QString, RoutePassIndex> route_cache_;
    QHash<QString, QString> route_errors_;
    QHash<QString, QVector<RouteCallback>> route_waiters_;
    QVector<std::function<void()>> route_flex_waiters_;
};
