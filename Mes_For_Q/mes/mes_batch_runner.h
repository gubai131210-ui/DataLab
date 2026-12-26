#pragma once

#include "mes_api_service.h"
#include "mes_batch_plan.h"
#include <QBitArray>
#include <QElapsedTimer>
#include <QTimer>

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QStringList>

class MesBatchRunner final : public QObject {
    Q_OBJECT

public:
    explicit MesBatchRunner(MesApiService* service, QObject* parent = nullptr);

    bool is_running() const;
    // Tasks of the current or last job. For a time-range job these are the tasks built
    // after the route filter, including each SN's pass time.
    const QVector<BatchTask>& tasks() const;
    void release_finished_tasks();
    void start(const BatchJobConfig& config);
    void request_stop();

signals:
    void taskCompleted(int index, const BatchRow& row);
    void progressChanged(int completed, int total, const QString& status);
    void phaseChanged(const QString& phase_name);
    void routeFilterCompleted(int total_input, int passed_count, const QStringList& passed_sns);
    void finished(const BatchJobStats& stats);

private:
    enum class Kind { Filter, Route, Resolve, Query };
    struct Work {
        Kind kind;
        int index; // filter input for Filter, task index otherwise
        int attempt = 0;
    };
    struct Retry {
        Work work;
        qint64 due;
    };
    struct ResolvedSn {
        SnInfo info;
        int remaining = 0;
    };

    bool is_test_value_api() const;
    bool needs_resolve() const;
    bool current(quint64 generation) const;
    void finish_cancelled_rows(int first);
    void start_filter();
    void finish_filter();
    void start_tasks();
    void pump();
    bool take_work(Work& work);
    void submit(Work work);
    void received(Work work, const ApiResult& result);
    void finish_read(quint64 generation);
    void received_route(Work work, const ApiResult& result);
    void received_sn(int first, const ApiResult& result);
    void deliver_query(int leader, const ApiResult& result);
    BatchRow result_row(int index, const ApiResult& result) const;
    void deliver_rows(int index, int next_test, const ApiResult& result, BatchRow row = {});
    void complete_task(int index, const BatchRow& row);
    void finish_job();
    void update_progress(const QString& status = {});
    const BatchTask& task_at(int index) const { return config_.tasks.at(index); }

    QPointer<MesApiService> config_source_;
    MesApiService* service_;
    QTimer* retry_timer_;
    BatchJobConfig config_;
    MesBatchPlan plan_;
    BatchJobStats stats_;
    QBitArray filled_;
    bool running_ = false;
    bool stopping_ = false;
    int task_signal_depth_ = 0;
    bool stop_after_delivery_ = false;
    bool filtering_ = false;
    bool query_announced_ = false;
    Kind first_kind_ = Kind::Query;
    quint64 generation_ = 0;
    int next_input_ = 0;
    int active_ = 0;
    int route_count_ = 0;
    QElapsedTimer clock_;
    qint64 last_progress_ms_ = 0;
    QQueue<Work> ready_;
    QQueue<Retry> waiting_;
    QStringList filter_inputs_;
    QHash<QString, QString> pass_times_;
    QHash<QString, ResolvedSn> resolved_;
};
