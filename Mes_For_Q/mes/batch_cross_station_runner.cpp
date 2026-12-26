#include "batch_cross_station_runner.h"
#include "mes_batch_types.h"

#include <QTimer>

#include <algorithm>
#include <limits>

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
    : QObject(parent), service_(service) {
    qRegisterMetaType<CrossStationResultRow>("CrossStationResultRow");
    qRegisterMetaType<CrossStationJobStats>("CrossStationJobStats");
}

bool BatchCrossStationRunner::is_running() const {
    return running_;
}

bool BatchCrossStationRunner::was_stopped() const {
    return stop_requested_;
}

void BatchCrossStationRunner::start(const BatchCrossStationJobConfig& config) {
    if (running_ || config.tasks.isEmpty() || !prepare_jobs(config))
        return;
    ensure_workers();
    ++generation_;
    running_ = true;
    stop_requested_ = false;
    next_sn_index_ = 0;
    active_workers_ = 0;
    completed_tasks_ = 0;
    stats_ = {};
    stats_.total = total_tasks_;
    budget_ = std::make_shared<MesReadBudget>(
        service_ ? service_->config().batch_payload_limit : MesConfig{}.batch_payload_limit);
    progress_clock_.start();
    dispatch_available();
}

bool BatchCrossStationRunner::prepare_jobs(const BatchCrossStationJobConfig& config) {
    sns_.clear();
    for (const auto& input : config.input_sns) {
        const auto sn = input.trimmed();
        if (!sn.isEmpty())
            sns_.append(sn);
    }
    if (sns_.isEmpty() || sns_.size() > std::numeric_limits<int>::max() / config.tasks.size())
        return false;
    config_ = config;
    config_.max_concurrency = qBound(1, config.max_concurrency, kMesMaxConcurrency);
    task_count_ = static_cast<int>(config.tasks.size());
    const auto full_count = static_cast<int>(sns_.size() * task_count_);
    total_tasks_ = full_count;
    int selected_sns = static_cast<int>(sns_.size());
    selected_tasks_.clear();
    if (!config.only_flat_indices.isEmpty()) {
        total_tasks_ = 0;
        for (int flat : config.only_flat_indices) {
            if (flat < 0 || flat >= full_count)
                continue;
            selected_tasks_[flat / task_count_].append(flat % task_count_);
            ++total_tasks_;
        }
        for (auto& selected : selected_tasks_)
            std::sort(selected.begin(), selected.end());
        selected_sns = static_cast<int>(selected_tasks_.size());
    }
    worker_count_ = qMin(config_.max_concurrency, selected_sns);
    return total_tasks_ > 0 && total_tasks_ <= kMesMaxBatchRows;
}

void BatchCrossStationRunner::ensure_workers() {
    while (workers_.size() < worker_count_) {
        const int index = static_cast<int>(workers_.size());
        auto* runner = new CrossStationRunner(service_.data(), this);
        workers_.append(Worker{runner});
        connect(runner, &CrossStationRunner::rowUpdated, this,
                [this, index](int task, const CrossStationResultRow& row) {
                    on_inner_row_updated(index, task, row);
                });
        connect(runner, &CrossStationRunner::progressChanged, this,
                [this, index](int completed, int, const QString& status) {
                    on_inner_progress_changed(index, completed, status);
                });
        connect(runner, &CrossStationRunner::finished, this,
                [this, index](const CrossStationJobStats& stats) {
                    on_inner_finished(index, stats);
                });
    }
}

void BatchCrossStationRunner::request_stop() {
    if (!running_ || stop_requested_) {
        return;
    }
    stop_requested_ = true;
    stats_.stopped = true;
    stopping_workers_ = true;
    for (Worker& worker : workers_) {
        if (worker.sn_index >= 0) {
            worker.runner->request_stop();
        }
    }
    stopping_workers_ = false;
    if (active_workers_ == 0)
        finish_batch();
}

void BatchCrossStationRunner::dispatch_available() {
    if (!running_ || stop_requested_) {
        return;
    }
    const auto generation = generation_;
    for (int index = 0; index < worker_count_; ++index) {
        Worker& worker = workers_[index];
        if (worker.sn_index >= 0) {
            continue;
        }
        while (next_sn_index_ < sns_.size() && !selected_tasks_.isEmpty()
               && !selected_tasks_.contains(next_sn_index_)) {
            ++next_sn_index_;
        }
        if (next_sn_index_ >= sns_.size()) {
            break;
        }
        worker.sn_index = next_sn_index_++;
        worker.completed = 0;
        ++active_workers_;

        CrossStationJobConfig inner;
        inner.input_sn = sns_.at(worker.sn_index);
        if (selected_tasks_.isEmpty()) {
            inner.tasks = config_.tasks;
        } else {
            const auto selected = selected_tasks_.constFind(worker.sn_index);
            inner.tasks.reserve(selected->size());
            for (const int task_index : selected.value())
                inner.tasks.append(config_.tasks.at(task_index));
        }
        inner.max_concurrency = config_.max_concurrency / worker_count_
            + (index < config_.max_concurrency % worker_count_ ? 1 : 0);
        inner.max_retries = config_.max_retries;
        worker.runner->start(inner, budget_);
        if (!running_ || stop_requested_ || generation != generation_)
            return;
    }
    if (active_workers_ == 0 && next_sn_index_ >= sns_.size()) {
        finish_batch();
    }
}

void BatchCrossStationRunner::finish_batch() {
    if (!running_) {
        return;
    }
    running_ = false;
    const auto snapshot = stats_;
    emit finished(snapshot);
}

int BatchCrossStationRunner::flat_index(int sn_index, int task_index) const {
    return batch_cross_station_flat_index(sn_index, task_count_, task_index);
}

void BatchCrossStationRunner::on_inner_row_updated(int worker, int task_index,
                                                  const CrossStationResultRow& row) {
    const int sn_index = workers_.at(worker).sn_index;
    if (sn_index < 0) {
        return;
    }
    int original_task_index = task_index;
    if (!selected_tasks_.isEmpty()) {
        const auto indices = selected_tasks_.constFind(sn_index);
        if (indices == selected_tasks_.cend() || task_index < 0 || task_index >= indices->size())
            return;
        original_task_index = indices->at(task_index);
    }
    CrossStationResultRow mapped = row;
    mapped.task_index = original_task_index;
    emit rowUpdated(flat_index(sn_index, original_task_index), mapped);
}

void BatchCrossStationRunner::on_inner_progress_changed(int worker_index, int completed,
                                                        const QString& status) {
    Worker& worker = workers_[worker_index];
    if (worker.sn_index < 0) {
        return;
    }
    completed_tasks_ += completed - worker.completed;
    worker.completed = completed;
    if (completed_tasks_ < total_tasks_ && progress_clock_.elapsed() < 50)
        return;
    progress_clock_.restart();
    const QString sn_status = QStringLiteral("SN %1/%2：%3")
                                  .arg(worker.sn_index + 1)
                                  .arg(sns_.size())
                                  .arg(status);
    emit progressChanged(completed_tasks_, total_tasks_, sn_status);
}

void BatchCrossStationRunner::on_inner_finished(int worker_index,
                                               const CrossStationJobStats& inner_stats) {
    Worker& worker = workers_[worker_index];
    if (worker.sn_index < 0) {
        return;
    }
    worker.sn_index = -1;
    --active_workers_;
    stats_.succeeded += inner_stats.succeeded;
    stats_.failed += inner_stats.failed;
    if (stop_requested_) {
        // Small workers finish inside request_stop(). Larger ones yield between
        // cancellation slices and must retain their row mapping until this slot.
        if (!stopping_workers_ && active_workers_ == 0)
            finish_batch();
        return;
    }
    if (!inner_stats.error.isEmpty() && !stop_requested_) {
        stats_.error = inner_stats.error;
        request_stop();
        return;
    }
    if (!stop_requested_) {
        // Let the inner runner return from finished before reusing its state.
        QTimer::singleShot(0, this, [this, generation = generation_] {
            if (generation == generation_) {
                dispatch_available();
            }
        });
    }
}
