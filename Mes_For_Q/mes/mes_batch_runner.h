#pragma once

#include "mes_api_service.h"
#include "mes_batch_types.h"

#include <QHash>
#include <QObject>
#include <QQueue>
#include <QStringList>

class MesBatchRunner final : public QObject {
    Q_OBJECT

public:
    explicit MesBatchRunner(MesApiService* service, QObject* parent = nullptr);

    bool is_running() const;
    void start(const BatchJobConfig& config);
    void request_stop();

signals:
    void taskCompleted(int index, const BatchRow& row);
    void progressChanged(int completed, int total, const QString& status);
    void phaseChanged(const QString& phase_name);
    void routeFilterCompleted(int total_input, int passed_count, const QStringList& passed_sns);
    void finished(const BatchJobStats& stats);

private:
    enum class Phase { None, RouteFilter, RouteLookup, ResolveSn, Query };

    bool needs_resolve_phase() const;
    bool needs_route_lookup_phase() const;
    bool is_test_value_api() const;
    QStringList unique_input_sns() const;
    void prefill_direct_sn_cache();
    void begin_route_filter_phase();
    void begin_route_lookup_phase();
    void dispatch_route_filter();
    void finalize_route_lookup_and_continue();
    void on_route_filter_finished(const QString& sn, const ApiResult& result);
    void finalize_route_filter_and_build_tasks();
    void begin_query_phase();
    void dispatch_resolve();
    void dispatch_query();
    void on_resolve_finished(const QString& sn, const ApiResult& result);
    void on_query_finished(int task_index, const ApiResult& result);
    void run_query_task(int task_index);
    void run_query_with_retry(int task_index, int attempt);
    void fail_tasks_for_sn(const QString& sn, const QString& error);
    void complete_task(int index, BatchRow row);
    void cancel_unfilled_tasks();
    void maybe_finish();
    void finish_job();
    void update_progress(const QString& status = {});
    static bool is_retriable_failure(const ApiResult& result);
    const BatchTask& task_at(int index) const;

    MesApiService* service_ = nullptr;
    BatchJobConfig config_;
    Phase phase_ = Phase::None;
    bool running_ = false;
    bool stop_requested_ = false;
    int active_count_ = 0;
    int completed_count_ = 0;
    QVector<BatchRow> results_;
    QHash<QString, SnInfo> sn_cache_;
    QHash<QString, QString> sn_failed_;
    QHash<QString, QString> route_pass_times_;
    QQueue<QString> pending_resolve_sns_;
    QQueue<QString> pending_route_sns_;
    QQueue<int> pending_query_indices_;
    int route_filter_total_ = 0;
    int route_filter_completed_ = 0;
};
