#include "batch_cross_station_runner.h"

#include <QMetaType>
#include <QRegularExpression>

QStringList parse_batch_sn_lines(const QString& text) {
    QStringList inputs;
    const QStringList lines =
        text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const QString value = line.split(QLatin1Char('\t')).value(0).trimmed();
        if (!value.isEmpty()) {
            inputs.append(value);
        }
    }
    return inputs;
}

BatchCrossStationRunner::BatchCrossStationRunner(MesApiService* service, QObject* parent)
    : QObject(parent), service_(service), runner_(service, this) {
    qRegisterMetaType<CrossStationResultRow>("CrossStationResultRow");
    qRegisterMetaType<CrossStationJobStats>("CrossStationJobStats");

    connect(&runner_, &CrossStationRunner::rowUpdated, this,
            &BatchCrossStationRunner::on_inner_row_updated);
    connect(&runner_, &CrossStationRunner::progressChanged, this,
            &BatchCrossStationRunner::on_inner_progress_changed);
    connect(&runner_, &CrossStationRunner::finished, this,
            &BatchCrossStationRunner::on_inner_finished);
}

bool BatchCrossStationRunner::is_running() const {
    return running_;
}

bool BatchCrossStationRunner::was_stopped() const {
    return stop_requested_;
}

void BatchCrossStationRunner::start(const BatchCrossStationJobConfig& config) {
    if (running_ || config.tasks.isEmpty()) {
        return;
    }

    sns_.clear();
    for (const QString& sn : config.input_sns) {
        const QString trimmed = sn.trimmed();
        if (!trimmed.isEmpty()) {
            sns_.append(trimmed);
        }
    }
    if (sns_.isEmpty()) {
        return;
    }

    service_->begin_request_generation();
    config_ = config;
    running_ = true;
    stop_requested_ = false;
    current_sn_index_ = 0;
    task_count_ = config_.tasks.size();
    total_tasks_ = sns_.size() * task_count_;
    stats_ = {};
    stats_.total = total_tasks_;

    start_next_sn();
}

void BatchCrossStationRunner::request_stop() {
    if (!running_ || stop_requested_) {
        return;
    }
    stop_requested_ = true;
    runner_.request_stop();
}

void BatchCrossStationRunner::start_next_sn() {
    if (stop_requested_) {
        finish_batch();
        return;
    }
    while (current_sn_index_ < sns_.size()) {
        CrossStationJobConfig inner;
        inner.input_sn = sns_.at(current_sn_index_);
        inner.tasks = config_.tasks;
        inner.max_concurrency = config_.max_concurrency;
        inner.max_retries = config_.max_retries;
        runner_.start(inner);
        if (runner_.is_running()) {
            return;
        }
        ++current_sn_index_;
    }
    finish_batch();
}

void BatchCrossStationRunner::finish_batch() {
    if (!running_) {
        return;
    }
    running_ = false;
    emit finished(stats_);
}

int BatchCrossStationRunner::flat_index(int sn_index, int task_index) const {
    return batch_cross_station_flat_index(sn_index, task_count_, task_index);
}

void BatchCrossStationRunner::on_inner_row_updated(int task_index,
                                                  const CrossStationResultRow& row) {
    const int index = flat_index(current_sn_index_, task_index);
    emit rowUpdated(index, row);
}

void BatchCrossStationRunner::on_inner_progress_changed(int completed, int total,
                                                        const QString& status) {
    Q_UNUSED(total);
    const int global_completed =
        current_sn_index_ * task_count_ + completed;
    emit progressChanged(global_completed, total_tasks_, status);
}

void BatchCrossStationRunner::on_inner_finished(const CrossStationJobStats& inner_stats) {
    stats_.succeeded += inner_stats.succeeded;
    stats_.failed += inner_stats.failed;

    ++current_sn_index_;
    if (stop_requested_ || current_sn_index_ >= sns_.size()) {
        finish_batch();
        return;
    }
    start_next_sn();
}
