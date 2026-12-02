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

private slots:
    void on_inner_row_updated(int task_index, const CrossStationResultRow& row);
    void on_inner_progress_changed(int completed, int total, const QString& status);
    void on_inner_finished(const CrossStationJobStats& stats);

private:
    void start_next_sn();
    void finish_batch();
    int flat_index(int sn_index, int task_index) const;

    MesApiService* service_ = nullptr;
    CrossStationRunner runner_;
    BatchCrossStationJobConfig config_;
    QStringList sns_;
    bool running_ = false;
    bool stop_requested_ = false;
    int current_sn_index_ = 0;
    int task_count_ = 0;
    int total_tasks_ = 0;
    CrossStationJobStats stats_;
};
