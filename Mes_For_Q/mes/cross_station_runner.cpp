#include "cross_station_runner.h"

#include "cross_station_result_builder.h"
#include "route_filter.h"

#include <QMetaType>
#include <QTimer>
#include <QVariantMap>

CrossStationRunner::CrossStationRunner(MesApiService* service, QObject* parent)
    : QObject(parent), service_(service) {
    qRegisterMetaType<CrossStationResultRow>("CrossStationResultRow");
    qRegisterMetaType<CrossStationJobStats>("CrossStationJobStats");
}

bool CrossStationRunner::is_running() const {
    return running_;
}

void CrossStationRunner::start(const CrossStationJobConfig& config) {
    if (running_ || config.tasks.isEmpty() || config.input_sn.trimmed().isEmpty()) {
        return;
    }
    ++job_generation_;
    service_->begin_request_generation();
    config_ = config;
    running_ = true;
    stop_requested_ = false;
    flex_loaded_ = false;
    flex_load_started_ = false;
    active_count_ = 0;
    completed_count_ = 0;
    pending_direct_.clear();
    pending_fallback_.clear();
    flex_sns_.clear();
    flex_links_raw_.clear();
    get_sn_cache_.clear();
    get_sn_failed_.clear();
    route_pass_cache_.clear();
    route_flex_waiters_.clear();

    runtimes_.clear();
    runtimes_.reserve(config_.tasks.size());
    for (int index = 0; index < config_.tasks.size(); ++index) {
        TaskRuntime runtime;
        runtime.task = config_.tasks.at(index);
        runtime.result = make_cross_station_pending_row(runtime.task, config_.input_sn, index);
        runtimes_.append(runtime);
        pending_direct_.enqueue(index);
    }

    begin_direct_phase();
}

void CrossStationRunner::request_stop() {
    if (!running_ || stop_requested_) {
        return;
    }
    ++job_generation_;
    stop_requested_ = true;
    service_->abort_all();
    pending_direct_.clear();
    pending_fallback_.clear();
    active_count_ = 0;
    finish_job();
}

void CrossStationRunner::begin_direct_phase() {
    phase_ = Phase::Direct;
    emit phaseChanged(QStringLiteral("Direct"));
    update_progress(QStringLiteral("正在直连查询测试数据…"));
    dispatch_direct();
}

void CrossStationRunner::dispatch_direct() {
    if (stop_requested_) {
        if (active_count_ == 0) {
            finish_job();
        }
        return;
    }
    while (active_count_ < config_.max_concurrency && !pending_direct_.isEmpty()) {
        const int task_index = pending_direct_.dequeue();
        TaskRuntime& runtime = runtime_at(task_index);
        if (runtime.result.filled) {
            continue;
        }
        runtime.result.status = CrossStationRowStatus::Querying;
        runtime.active = true;
        emit rowUpdated(task_index, runtime.result);
        ++active_count_;
        run_direct_with_retry(task_index, 0);
    }
    if (pending_direct_.isEmpty() && active_count_ == 0) {
        if (pending_fallback_.isEmpty()) {
            maybe_finish();
            return;
        }
        begin_load_flex_phase();
    }
}

void CrossStationRunner::run_direct_with_retry(int task_index, int attempt) {
    if (stop_requested_) {
        --active_count_;
        runtime_at(task_index).active = false;
        dispatch_direct();
        return;
    }

    const TaskRuntime& runtime = runtime_at(task_index);
    const QString test_item = runtime.task.test_item.trimmed();
    const QString test_spec = runtime.task.test_spec.trimmed();
    // TestItem / TestSpec 允许其中之一为空，两个都为空才视为无效任务。
    if (test_item.isEmpty() && test_spec.isEmpty()) {
        --active_count_;
        runtime_at(task_index).active = false;
        complete_task(task_index,
                      make_cross_station_final_failure(
                          runtime.task, config_.input_sn, task_index,
                          QStringLiteral("TestItem 与 TestSpec 均为空。"), 0));
        dispatch_direct();
        return;
    }
    const SnInfo info = make_direct_test_value_info(config_.input_sn, runtime.task.wip_group);
    const int generation = job_generation_;

    service_->test_value_query(info, test_item, test_spec,
                               [this, task_index, attempt, generation](const ApiResult& result) {
        if (generation != job_generation_) {
            return;
        }
        if (!result.result && is_retriable_failure(result) && attempt < config_.max_retries
            && !stop_requested_) {
            QTimer::singleShot(1000, this, [this, task_index, attempt, generation]() {
                if (generation != job_generation_) {
                    // stop/start already reset active_count_; do not decrement again
                    return;
                }
                if (stop_requested_) {
                    --active_count_;
                    runtime_at(task_index).active = false;
                    dispatch_direct();
                    return;
                }
                run_direct_with_retry(task_index, attempt + 1);
            });
            return;
        }
        on_direct_finished(task_index, result, attempt);
    });
}

void CrossStationRunner::on_direct_finished(int task_index, const ApiResult& result, int) {
    --active_count_;
    TaskRuntime& runtime = runtime_at(task_index);
    runtime.active = false;

    if (result.result) {
        CrossStationResultRow row = make_cross_station_direct_success(
            runtime.task, config_.input_sn, task_index, result);
        row.filled = false;
        start_route_lookup(task_index, row);
        dispatch_direct();
        return;
    }

    runtime.direct_failed = true;
    runtime.direct_error = result.fail_description.isEmpty()
        ? QStringLiteral("查询测试数据失败。")
        : result.fail_description;
    runtime.result.status = CrossStationRowStatus::Querying;
    emit rowUpdated(task_index, runtime.result);
    pending_fallback_.enqueue(task_index);
    dispatch_direct();
}

void CrossStationRunner::begin_load_flex_phase() {
    if (flex_load_started_) {
        if (flex_loaded_) {
            begin_fallback_phase();
        }
        return;
    }
    flex_load_started_ = true;
    phase_ = Phase::LoadFlex;
    emit phaseChanged(QStringLiteral("LoadFlex"));
    update_progress(QStringLiteral("正在查询灵活关联…"));

    if (stop_requested_) {
        fail_all_pending_with_flex_error(QStringLiteral("查询已停止。"));
        return;
    }

    ++active_count_;
    const SnInfo info = make_direct_test_value_info(config_.input_sn, QString{});
    service_->query_flexible_link(info, QString{}, [this](const ApiResult& result) {
        on_flex_loaded(result);
    });
}

void CrossStationRunner::on_flex_loaded(const ApiResult& result) {
    --active_count_;
    flex_loaded_ = true;

    if (!result.result) {
        const QString error = result.fail_description.isEmpty()
            ? QStringLiteral("灵活关联查询失败。")
            : result.fail_description;
        fail_all_pending_with_flex_error(error);
        return;
    }

    flex_links_raw_ = result.object.toList();
    flex_sns_ = extract_flex_sn_list(flex_links_raw_);
    if (flex_sns_.isEmpty()) {
        fail_all_pending_with_flex_error(QStringLiteral("灵活关联未返回可用 SN。"));
        return;
    }

    begin_fallback_phase();
}

void CrossStationRunner::begin_fallback_phase() {
    phase_ = Phase::Fallback;
    emit phaseChanged(QStringLiteral("Fallback"));
    update_progress(QStringLiteral("正在通过灵活关联 SN 兜底查询…"));
    dispatch_fallback();
}

void CrossStationRunner::dispatch_fallback() {
    if (stop_requested_) {
        if (active_count_ == 0) {
            finish_job();
        }
        return;
    }

    while (active_count_ < config_.max_concurrency && !pending_fallback_.isEmpty()) {
        const int task_index = pending_fallback_.dequeue();
        TaskRuntime& runtime = runtime_at(task_index);
        if (runtime.result.filled) {
            continue;
        }
        start_fallback_task(task_index);
    }

    if (pending_fallback_.isEmpty() && active_count_ == 0) {
        maybe_finish();
    }
}

void CrossStationRunner::start_fallback_task(int task_index) {
    TaskRuntime& runtime = runtime_at(task_index);
    if (runtime.flex_sn_index >= flex_sns_.size()) {
        complete_task(task_index,
                      make_cross_station_final_failure(runtime.task, config_.input_sn, task_index,
                                                       runtime.direct_error,
                                                       runtime.flex_sn_attempts));
        dispatch_fallback();
        return;
    }

    const QString flex_sn = flex_sns_.at(runtime.flex_sn_index);
    ++runtime.flex_sn_index;
    ++runtime.flex_sn_attempts;
    runtime.result.status = CrossStationRowStatus::Querying;
    runtime.active = true;
    emit rowUpdated(task_index, runtime.result);
    update_progress(QStringLiteral("兜底 %1/%2：%3 / %4")
                        .arg(completed_count_)
                        .arg(config_.tasks.size())
                        .arg(runtime.task.wip_group, runtime.task.test_item));

    if (get_sn_cache_.contains(flex_sn)) {
        const SnInfo cached = get_sn_cache_.value(flex_sn);
        SnInfo query_info = cached;
        query_info.wip_group = runtime.task.wip_group;
        const QString test_item = runtime.task.test_item.trimmed();
        const QString test_spec = runtime.task.test_spec.trimmed();
        ++active_count_;
        service_->test_value_query(query_info, test_item, test_spec,
                                   [this, task_index, used_sn = cached.sn](const ApiResult& result) {
            on_fallback_test_finished(task_index, result, used_sn);
        });
        return;
    }

    if (get_sn_failed_.contains(flex_sn)) {
        runtime.active = false;
        pending_fallback_.enqueue(task_index);
        dispatch_fallback();
        return;
    }

    ++active_count_;
    service_->get_sn_info(flex_sn, [this, task_index, flex_sn](const ApiResult& result) {
        on_get_sn_finished(task_index, flex_sn, result);
    });
}

void CrossStationRunner::on_get_sn_finished(int task_index, const QString& flex_sn,
                                            const ApiResult& result) {
    TaskRuntime& runtime = runtime_at(task_index);
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (result.result && description.isObject()) {
        SnInfo info = sn_info_from_json(description.toObject());
        get_sn_cache_.insert(flex_sn, info);
        SnInfo query_info = info;
        query_info.wip_group = runtime.task.wip_group;
        const QString test_item = runtime.task.test_item.trimmed();
        const QString test_spec = runtime.task.test_spec.trimmed();
        service_->test_value_query(query_info, test_item, test_spec,
                                   [this, task_index, used_sn = info.sn](const ApiResult& test_result) {
            on_fallback_test_finished(task_index, test_result, used_sn);
        });
        return;
    }

    const QString error = result.fail_description.isEmpty()
        ? QStringLiteral("GetSnInfo 查询失败。")
        : result.fail_description;
    get_sn_failed_.insert(flex_sn, error);
    --active_count_;
    runtime.active = false;
    pending_fallback_.enqueue(task_index);
    dispatch_fallback();
}

void CrossStationRunner::on_fallback_test_finished(int task_index, const ApiResult& result,
                                                   const QString& used_sn) {
    --active_count_;
    TaskRuntime& runtime = runtime_at(task_index);
    runtime.active = false;

    if (result.result) {
        CrossStationResultRow row = make_cross_station_flex_success(
            runtime.task, config_.input_sn, task_index, result, used_sn);
        row.filled = false;
        start_route_lookup(task_index, row);
        dispatch_fallback();
        return;
    }

    pending_fallback_.enqueue(task_index);
    dispatch_fallback();
}

void CrossStationRunner::start_route_lookup(int task_index, CrossStationResultRow row) {
    if (stop_requested_) {
        row.filled = true;
        complete_task(task_index, row);
        return;
    }

    TaskRuntime& runtime = runtime_at(task_index);
    runtime.pending_success_row = row;
    runtime.route_lookup_active = true;
    runtime.result = row;
    runtime.result.filled = false;
    runtime.result.status = CrossStationRowStatus::Querying;
    emit rowUpdated(task_index, runtime.result);
    ++active_count_;
    update_progress(QStringLiteral("正在查询过站时间…"));

    if (row.query_path == CrossStationQueryPath::Direct) {
        try_route_for_sn(task_index, config_.input_sn, true);
    } else {
        ensure_flex_loaded_for_route([this, task_index]() {
            begin_route_flex_tier1(task_index);
        });
    }
}

void CrossStationRunner::finish_route_lookup(int task_index, const QString& pass_time) {
    --active_count_;
    TaskRuntime& runtime = runtime_at(task_index);
    if (!runtime.route_lookup_active) {
        return;
    }
    runtime.route_lookup_active = false;
    CrossStationResultRow row = runtime.pending_success_row;
    row.route_pass_time = pass_time;
    row.filled = true;
    complete_task(task_index, row);
    if (phase_ == Phase::Direct) {
        dispatch_direct();
    } else if (phase_ == Phase::Fallback) {
        dispatch_fallback();
    }
    maybe_finish();
}

QString CrossStationRunner::cached_route_pass_time(const QString& sn, const QString& wip_group,
                                                   bool* cached) const {
    *cached = false;
    const auto sn_it = route_pass_cache_.constFind(sn);
    if (sn_it == route_pass_cache_.constEnd()) {
        return {};
    }
    const auto wip_it = sn_it->constFind(wip_group);
    if (wip_it == sn_it->constEnd()) {
        return {};
    }
    *cached = true;
    return wip_it.value();
}

void CrossStationRunner::store_route_pass_cache(const QString& sn, const QString& wip_group,
                                                const QString& pass_time) {
    route_pass_cache_[sn][wip_group] = pass_time;
}

QString CrossStationRunner::parse_route_pass_from_result(const ApiResult& result,
                                                         const QString& wip_group) const {
    if (!result.result) {
        return {};
    }
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    const QString description_text =
        description.isString() ? description.toString() : QString{};
    const RouteFilterResult looked_up =
        lookup_latest_pass_time_for_wip_group(description_text, wip_group);
    return looked_up.matched ? looked_up.pass_time_text : QString{};
}

void CrossStationRunner::try_route_for_sn(int task_index, const QString& sn,
                                          bool allow_flex_fallback) {
    if (stop_requested_) {
        finish_route_lookup(task_index, {});
        return;
    }

    const QString wip_group = runtime_at(task_index).task.wip_group;
    bool cached = false;
    const QString cached_time = cached_route_pass_time(sn, wip_group, &cached);
    if (cached) {
        if (!cached_time.isEmpty()) {
            finish_route_lookup(task_index, cached_time);
            return;
        }
        if (!allow_flex_fallback) {
            finish_route_lookup(task_index, {});
            return;
        }
        ensure_flex_loaded_for_route([this, task_index]() {
            begin_route_flex_tier1(task_index);
        });
        return;
    }

    service_->get_sn_route_info(sn, [this, task_index, sn, wip_group, allow_flex_fallback](
                                        const ApiResult& result) {
        const QString pass_time = parse_route_pass_from_result(result, wip_group);
        store_route_pass_cache(sn, wip_group, pass_time);
        if (!pass_time.isEmpty()) {
            finish_route_lookup(task_index, pass_time);
            return;
        }
        if (!allow_flex_fallback) {
            finish_route_lookup(task_index, {});
            return;
        }
        ensure_flex_loaded_for_route([this, task_index]() {
            begin_route_flex_tier1(task_index);
        });
    });
}

void CrossStationRunner::begin_route_flex_tier1(int task_index) {
    continue_route_flex_tier1(task_index, 0);
}

void CrossStationRunner::continue_route_flex_tier1(int task_index, int flex_index) {
    if (stop_requested_) {
        finish_route_lookup(task_index, {});
        return;
    }
    if (flex_index >= flex_sns_.size()) {
        begin_route_flex_tier2(task_index);
        return;
    }

    const QString flex_sn = flex_sns_.at(flex_index);
    const QString wip_group = runtime_at(task_index).task.wip_group;
    bool cached = false;
    const QString cached_time = cached_route_pass_time(flex_sn, wip_group, &cached);
    if (cached) {
        if (!cached_time.isEmpty()) {
            finish_route_lookup(task_index, cached_time);
            return;
        }
        continue_route_flex_tier1(task_index, flex_index + 1);
        return;
    }

    service_->get_sn_route_info(flex_sn, [this, task_index, flex_index, flex_sn, wip_group](
                                             const ApiResult& result) {
        const QString pass_time = parse_route_pass_from_result(result, wip_group);
        store_route_pass_cache(flex_sn, wip_group, pass_time);
        if (!pass_time.isEmpty()) {
            finish_route_lookup(task_index, pass_time);
            return;
        }
        continue_route_flex_tier1(task_index, flex_index + 1);
    });
}

void CrossStationRunner::begin_route_flex_tier2(int task_index) {
    continue_route_flex_tier2(task_index, 0);
}

void CrossStationRunner::continue_route_flex_tier2(int task_index, int flex_index) {
    if (stop_requested_) {
        finish_route_lookup(task_index, {});
        return;
    }
    if (flex_index >= flex_sns_.size()) {
        finish_route_lookup(task_index, {});
        return;
    }

    const QString flex_sn = flex_sns_.at(flex_index);
    const QString wip_group = runtime_at(task_index).task.wip_group;

    const auto query_resolved_sn = [this, task_index, flex_index, wip_group](
                                       const QString& resolved_sn) {
        bool cached = false;
        const QString cached_time = cached_route_pass_time(resolved_sn, wip_group, &cached);
        if (cached) {
            if (!cached_time.isEmpty()) {
                finish_route_lookup(task_index, cached_time);
                return;
            }
            continue_route_flex_tier2(task_index, flex_index + 1);
            return;
        }

        service_->get_sn_route_info(resolved_sn, [this, task_index, flex_index, resolved_sn,
                                                  wip_group](const ApiResult& result) {
            const QString pass_time = parse_route_pass_from_result(result, wip_group);
            store_route_pass_cache(resolved_sn, wip_group, pass_time);
            if (!pass_time.isEmpty()) {
                finish_route_lookup(task_index, pass_time);
                return;
            }
            continue_route_flex_tier2(task_index, flex_index + 1);
        });
    };

    if (get_sn_cache_.contains(flex_sn)) {
        query_resolved_sn(get_sn_cache_.value(flex_sn).sn);
        return;
    }
    if (get_sn_failed_.contains(flex_sn)) {
        continue_route_flex_tier2(task_index, flex_index + 1);
        return;
    }

    service_->get_sn_info(flex_sn, [this, task_index, flex_index, flex_sn,
                                    query_resolved_sn](const ApiResult& result) {
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        if (result.result && description.isObject()) {
            const SnInfo info = sn_info_from_json(description.toObject());
            get_sn_cache_.insert(flex_sn, info);
            query_resolved_sn(info.sn);
            return;
        }
        const QString error = result.fail_description.isEmpty()
            ? QStringLiteral("GetSnInfo 查询失败。")
            : result.fail_description;
        get_sn_failed_.insert(flex_sn, error);
        continue_route_flex_tier2(task_index, flex_index + 1);
    });
}

void CrossStationRunner::ensure_flex_loaded_for_route(const std::function<void()>& continuation) {
    if (flex_loaded_) {
        continuation();
        return;
    }
    route_flex_waiters_.append(continuation);
    if (flex_load_started_) {
        return;
    }
    flex_load_started_ = true;
    ++active_count_;
    const SnInfo info = make_direct_test_value_info(config_.input_sn, QString{});
    service_->query_flexible_link(info, QString{}, [this](const ApiResult& result) {
        on_route_flex_loaded(result);
    });
}

void CrossStationRunner::on_route_flex_loaded(const ApiResult& result) {
    --active_count_;
    flex_loaded_ = true;
    if (!result.result) {
        flex_sns_.clear();
    } else {
        flex_links_raw_ = result.object.toList();
        flex_sns_ = extract_flex_sn_list(flex_links_raw_);
    }

    const QVector<std::function<void()>> waiters = route_flex_waiters_;
    route_flex_waiters_.clear();
    for (const std::function<void()>& waiter : waiters) {
        waiter();
    }

    if (phase_ == Phase::Direct && pending_direct_.isEmpty() && active_count_ == 0
        && !pending_fallback_.isEmpty()) {
        begin_load_flex_phase();
    }
}

void CrossStationRunner::complete_task(int task_index, CrossStationResultRow row) {
    TaskRuntime& runtime = runtime_at(task_index);
    if (runtime.result.filled) {
        return;
    }
    runtime.result = row;
    runtime.active = false;
    emit rowUpdated(task_index, row);
    ++completed_count_;
    update_progress();
}

void CrossStationRunner::fail_all_pending_with_flex_error(const QString& error) {
    QQueue<int> remaining = pending_fallback_;
    pending_fallback_.clear();
    while (!remaining.isEmpty()) {
        const int task_index = remaining.dequeue();
        TaskRuntime& runtime = runtime_at(task_index);
        if (runtime.result.filled) {
            continue;
        }
        const QString message = runtime.flex_sn_attempts > 0
            ? QStringLiteral("%1（已尝试 %2 个关联 SN）")
                  .arg(error)
                  .arg(runtime.flex_sn_attempts)
            : error;
        complete_task(task_index,
                      make_cross_station_final_failure(runtime.task, config_.input_sn, task_index,
                                                       runtime.direct_error.isEmpty()
                                                           ? message
                                                           : runtime.direct_error + QLatin1Char(' ')
                                                                 + message,
                                                       runtime.flex_sn_attempts));
    }
    maybe_finish();
}

void CrossStationRunner::maybe_finish() {
    if (!running_) {
        return;
    }
    if (completed_count_ < config_.tasks.size()) {
        return;
    }
    finish_job();
}

void CrossStationRunner::finish_job() {
    if (!running_) {
        return;
    }

    if (stop_requested_) {
        for (TaskRuntime& runtime : runtimes_) {
            if (runtime.result.filled) {
                continue;
            }
            complete_task(runtime.result.task_index,
                          make_cross_station_final_failure(
                              runtime.task, config_.input_sn, runtime.result.task_index,
                              runtime.direct_error.isEmpty()
                                  ? QStringLiteral("查询已停止。")
                                  : runtime.direct_error,
                              runtime.flex_sn_attempts));
        }
    }

    running_ = false;
    phase_ = Phase::Done;

    CrossStationJobStats stats;
    stats.total = config_.tasks.size();
    for (const TaskRuntime& runtime : runtimes_) {
        if (runtime.result.status == CrossStationRowStatus::Succeeded) {
            ++stats.succeeded;
        } else if (runtime.result.filled) {
            ++stats.failed;
        }
    }
    emit finished(stats);
}

void CrossStationRunner::update_progress(const QString& status) {
    QString message = status;
    if (message.isEmpty()) {
        message = QStringLiteral("已完成 %1/%2")
                      .arg(completed_count_)
                      .arg(config_.tasks.size());
    }
    emit progressChanged(completed_count_, config_.tasks.size(), message);
}

bool CrossStationRunner::is_retriable_failure(const ApiResult& result) {
    if (result.result) {
        return false;
    }
    if (result.http_status >= 500) {
        return true;
    }
    const QString message = result.fail_description;
    return message.contains(QStringLiteral("timed out"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("Timeout"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("Network error"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("Connection"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("连接"), Qt::CaseInsensitive);
}

CrossStationRunner::TaskRuntime& CrossStationRunner::runtime_at(int index) {
    return runtimes_[index];
}
