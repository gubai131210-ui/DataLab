#pragma once

#include "cross_station_types.h"
#include "mes_api_service.h"

#include <QHash>
#include <QObject>
#include <QQueue>
#include <QVariantList>
#include <QVector>
#include <functional>

class CrossStationRunner final : public QObject {
    Q_OBJECT

public:
    explicit CrossStationRunner(MesApiService* service, QObject* parent = nullptr);

    bool is_running() const;
    void start(const CrossStationJobConfig& config);
    void request_stop();

signals:
    void rowUpdated(int index, const CrossStationResultRow& row);
    void progressChanged(int completed, int total, const QString& status);
    void phaseChanged(const QString& phase_name);
    void finished(const CrossStationJobStats& stats);

private:
    enum class Phase { None, Direct, LoadFlex, Fallback, Done };

    struct TaskRuntime {
        CrossStationTask task;
        CrossStationResultRow result;
        CrossStationResultRow pending_success_row;
        bool direct_failed = false;
        QString direct_error;
        int flex_sn_index = 0;
        int flex_sn_attempts = 0;
        bool active = false;
        bool route_lookup_active = false;
    };

    void begin_direct_phase();
    void dispatch_direct();
    void on_direct_finished(int task_index, const ApiResult& result, int attempt);
    void run_direct_with_retry(int task_index, int attempt);
    void begin_load_flex_phase();
    void on_flex_loaded(const ApiResult& result);
    void begin_fallback_phase();
    void dispatch_fallback();
    void start_fallback_task(int task_index);
    void on_get_sn_finished(int task_index, const QString& flex_sn, const ApiResult& result);
    void on_fallback_test_finished(int task_index, const ApiResult& result, const QString& used_sn);
    void start_route_lookup(int task_index, CrossStationResultRow row);
    void finish_route_lookup(int task_index, const QString& pass_time);
    void try_route_for_sn(int task_index, const QString& sn, bool allow_flex_fallback);
    void begin_route_flex_tier1(int task_index);
    void continue_route_flex_tier1(int task_index, int flex_index);
    void begin_route_flex_tier2(int task_index);
    void continue_route_flex_tier2(int task_index, int flex_index);
    void ensure_flex_loaded_for_route(const std::function<void()>& continuation);
    void on_route_flex_loaded(const ApiResult& result);
    QString cached_route_pass_time(const QString& sn, const QString& wip_group, bool* cached) const;
    void store_route_pass_cache(const QString& sn, const QString& wip_group,
                                const QString& pass_time);
    QString parse_route_pass_from_result(const ApiResult& result, const QString& wip_group) const;
    void complete_task(int task_index, CrossStationResultRow row);
    void fail_all_pending_with_flex_error(const QString& error);
    void maybe_finish();
    void finish_job();
    void update_progress(const QString& status = {});
    static bool is_retriable_failure(const ApiResult& result);
    TaskRuntime& runtime_at(int index);

    MesApiService* service_ = nullptr;
    CrossStationJobConfig config_;
    Phase phase_ = Phase::None;
    bool running_ = false;
    bool stop_requested_ = false;
    bool flex_loaded_ = false;
    bool flex_load_started_ = false;
    int job_generation_ = 0;
    int active_count_ = 0;
    int completed_count_ = 0;
    QVector<TaskRuntime> runtimes_;
    QQueue<int> pending_direct_;
    QQueue<int> pending_fallback_;
    QStringList flex_sns_;
    QVariantList flex_links_raw_;
    QHash<QString, SnInfo> get_sn_cache_;
    QHash<QString, QString> get_sn_failed_;
    QHash<QString, QHash<QString, QString>> route_pass_cache_;
    QVector<std::function<void()>> route_flex_waiters_;
};
