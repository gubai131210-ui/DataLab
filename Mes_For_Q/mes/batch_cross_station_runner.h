#pragma once

#include "cross_station_runner.h"
#include "cross_station_types.h"

#include <QObject>

class BatchCrossStationRunner final : public QObject {
    Q_OBJECT

public:
    explicit BatchCrossStationRunner(MesApiService* service, QObject* parent = nullptr);

    bool is_running() const;
    bool was_stopped() const;
    void start(const BatchCrossStationJobConfig& config);
    void request_stop();

signals:
    void rowUpdated(int index, const CrossStationResultRow& row);
    void progressChanged(int completed, int total, const QString& status);
    void finished(const CrossStationJobStats& stats);

private:
    struct Worker {
        CrossStationRunner* runner = nullptr;
        int sn_index = -1;
        int completed = 0;
    };

    bool prepare_jobs(const BatchCrossStationJobConfig& config);
    void ensure_workers();
    void dispatch_available();
    void on_inner_row_updated(int worker, int task_index, const CrossStationResultRow& row);
    void on_inner_progress_changed(int worker, int completed, const QString& status);
    void on_inner_finished(int worker, const CrossStationJobStats& stats);
    void finish_batch();
    int flat_index(int sn_index, int task_index) const;

    QPointer<MesApiService> service_;
    QVector<Worker> workers_;
    BatchCrossStationJobConfig config_;
    QStringList sns_;
    // Full jobs share config_.tasks. Only a sparse retry needs a row mapping.
    QHash<int, QVector<int>> selected_tasks_;
    QElapsedTimer progress_clock_;
    bool running_ = false;
    bool stop_requested_ = false;
    bool stopping_workers_ = false;
    int next_sn_index_ = 0;
    int active_workers_ = 0;
    int worker_count_ = 0;
    quint64 generation_ = 0;
    int task_count_ = 0;
    int total_tasks_ = 0;
    int completed_tasks_ = 0;
    CrossStationJobStats stats_;
    std::shared_ptr<MesReadBudget> budget_;
};
