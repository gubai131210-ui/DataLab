#include "cross_station_runner.h"

#include "cross_station_result_builder.h"
#include "route_filter.h"
#include "mes_batch_types.h"

#include <QMetaType>
#include <QTimer>
#include <QVariantMap>

namespace {
constexpr int kRetryDelayMs = 1000;

bool can_try_another_sn(const ApiResult& result) {
    // A communication error does not establish that a measurement is absent.
    if (result.network_error || result.http_status < 200 || result.http_status >= 300)
        return false;
    const auto state = result.raw_json.value(QStringLiteral("result")).toString();
    return state.compare(QLatin1String("FAIL"), Qt::CaseInsensitive) == 0
        || state.compare(QLatin1String("OK"), Qt::CaseInsensitive) == 0;
}
}

CrossStationRunner::CrossStationRunner(MesApiService* service, QObject* parent)
    : QObject(parent)
    , config_source_(service)
    , service_(new MesApiService(service != nullptr ? service->config() : MesConfig{}, this)) {
    connect(service_, &MesApiService::batchLimitReached, this, [this](const QString& message) {
        batch_error_ = message;
        request_stop();
    });
    qRegisterMetaType<CrossStationResultRow>("CrossStationResultRow");
    qRegisterMetaType<CrossStationJobStats>("CrossStationJobStats");
}

bool CrossStationRunner::is_running() const {
    return running_;
}

bool CrossStationRunner::current(quint64 generation) const {
    return running_ && !stop_requested_ && generation == job_generation_;
}

void CrossStationRunner::start(const CrossStationJobConfig& config, std::shared_ptr<MesReadBudget> budget) {
    if (running_ || config.tasks.isEmpty() || config.input_sn.trimmed().isEmpty()) {
        return;
    }
    if (config.tasks.size() > kMesMaxBatchRows) {
        emit finished({static_cast<int>(config.tasks.size()), 0, static_cast<int>(config.tasks.size())});
        return;
    }
    ++job_generation_;
    progress_clock_.start();
    dispatching_fallback_ = false;
    if (!config_source_.isNull()) {
        service_->set_config(config_source_->config());
    }
    service_->begin_batch_reads(std::move(budget));
    batch_error_.clear();
    config_ = config;
    // With no slot the dispatch loops never send a request and the job never finishes.
    config_.max_concurrency = qBound(1, config_.max_concurrency, kMesMaxConcurrency);
    running_ = true;
    stop_requested_ = false;
    flex_loaded_ = false;
    flex_lookup_error_.clear();
    flex_load_started_ = false;
    active_count_ = 0;
    completed_count_ = 0;
    pending_direct_.clear();
    pending_fallback_.clear();
    flex_sns_.clear();
    requested_groups_.clear();
    get_sn_cache_.clear();
    get_sn_failed_.clear();
    resolution_errors_.clear();
    sn_info_waiters_.clear();
    route_cache_.clear();
    route_errors_.clear();
    route_waiters_.clear();
    route_flex_waiters_.clear();

    runtimes_.clear();
    runtimes_.reserve(config_.tasks.size());
    for (int index = 0; index < config_.tasks.size(); ++index) {
        TaskRuntime runtime;
        const auto& task = config_.tasks.at(index);
        requested_groups_.insert(task.wip_group.trimmed());
        runtime.result = make_cross_station_pending_row(task, config_.input_sn, index);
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
    finish_cancelled_rows(0);
}

void CrossStationRunner::finish_cancelled_rows(int first) {
    const int end = qMin(first + 1024, static_cast<int>(runtimes_.size()));
    for (int i = first; i < end; ++i) {
        const auto& runtime = runtimes_.at(i);
        if (runtime.result.filled)
            continue;
        auto row = runtime.route_lookup_active ? runtime.result
            : make_cross_station_final_failure(runtime.result.task, config_.input_sn, i,
                                                runtime.direct_error.isEmpty()
                                                    ? QStringLiteral("查询已停止。")
                                                    : runtime.direct_error,
                                                runtime.flex_sn_attempts);
        row.cancelled = true;
        row.filled = true;
        row.status = CrossStationRowStatus::Failed;
        if (runtime.route_lookup_active)
            row.error_message = QStringLiteral("查询已停止，已保留测量值，过站时间未确认。");
        complete_task(i, std::move(row));
    }
    if (end < runtimes_.size()) {
        QTimer::singleShot(0, this, [this, end] { finish_cancelled_rows(end); });
        return;
    }
    finish_job();
}

void CrossStationRunner::begin_direct_phase() {
    const quint64 generation = job_generation_;
    phase_ = Phase::Direct;
    emit phaseChanged(QStringLiteral("Direct"));
    if (current(generation))
        update_progress(QStringLiteral("正在直连查询测试数据…"));
    if (current(generation))
        dispatch_direct();
}

void CrossStationRunner::dispatch_direct() {
    const quint64 generation = job_generation_;
    if (!current(generation) || phase_ != Phase::Direct)
        return;
    while (active_count_ < config_.max_concurrency && !pending_direct_.isEmpty()) {
        const int index = pending_direct_.dequeue();
        runtime_at(index).result.status = CrossStationRowStatus::Querying;
        // A direct slot can stop this job and reallocate the runtime vector.
        const auto row = runtime_at(index).result;
        ++active_count_;
        emit rowUpdated(index, row);
        if (!current(generation))
            return;
        run_direct_with_retry(index, 0);
        if (!current(generation))
            return;
    }
    if (!pending_direct_.isEmpty() || active_count_ > 0)
        return;
    if (pending_fallback_.isEmpty())
        maybe_finish();
    else
        begin_load_flex_phase();
}

void CrossStationRunner::run_direct_with_retry(int task_index, int attempt) {
    const TaskRuntime& runtime = runtime_at(task_index);
    const QString test_item = runtime.result.task.test_item.trimmed();
    const QString test_spec = runtime.result.task.test_spec.trimmed();
    // TestItem / TestSpec 允许其中之一为空，两个都为空才视为无效任务。
    if (test_item.isEmpty() && test_spec.isEmpty()) {
        --active_count_;
        complete_task(task_index,
                      make_cross_station_final_failure(
                          runtime.result.task, config_.input_sn, task_index,
                          QStringLiteral("TestItem 与 TestSpec 均为空。"), 0));
        return;
    }
    const SnInfo info = make_direct_test_value_info(config_.input_sn, runtime.result.task.wip_group);
    const quint64 generation = job_generation_;

    service_->test_value_query(info, test_item, test_spec,
                               [this, task_index, attempt, generation](const ApiResult& result) {
        if (!current(generation)) {
            return;
        }
        if (!result.result && is_retriable_failure(result) && attempt < config_.max_retries
            && !stop_requested_) {
            QTimer::singleShot(kRetryDelayMs, this, [this, task_index, attempt, generation]() {
                if (current(generation))
                    run_direct_with_retry(task_index, attempt + 1);
            });
            return;
        }
        on_direct_finished(task_index, result, attempt);
    });
}

void CrossStationRunner::on_direct_finished(int task_index, const ApiResult& result, int) {
    const quint64 generation = job_generation_;
    --active_count_;
    auto& runtime = runtime_at(task_index);
    const auto& task = runtime.result.task;
    if (result.result) {
        start_route_lookup(task_index, make_cross_station_direct_success(
                                          task, config_.input_sn, task_index, result));
    } else if (!can_try_another_sn(result)) {
        complete_task(task_index, make_cross_station_final_failure(
            task, config_.input_sn, task_index, result.fail_description, 0));
    } else {
        runtime.direct_error = result.fail_description.isEmpty()
            ? QStringLiteral("查询测试数据失败。") : result.fail_description;
        pending_fallback_.enqueue(task_index);
    }
    if (current(generation))
        dispatch_direct();
}

void CrossStationRunner::begin_load_flex_phase() {
    if (flex_load_started_) {
        if (!flex_lookup_error_.isEmpty())
            fail_all_pending_with_flex_error(flex_lookup_error_);
        else if (flex_loaded_)
            begin_fallback_phase();
        return;
    }
    const quint64 generation = job_generation_;
    flex_load_started_ = true;
    phase_ = Phase::LoadFlex;
    emit phaseChanged(QStringLiteral("LoadFlex"));
    if (!current(generation))
        return;
    update_progress(QStringLiteral("正在查询灵活关联…"));
    if (!current(generation))
        return;
    ++active_count_;
    request_flex(false, 0);
}

void CrossStationRunner::request_flex(bool for_routes, int attempt) {
    const SnInfo info = make_direct_test_value_info(config_.input_sn, {});
    const auto generation = job_generation_;
    service_->query_flexible_link(info, {}, [this, generation, for_routes, attempt](const ApiResult& result) {
        if (!current(generation))
            return;
        if (is_retriable_failure(result) && attempt < config_.max_retries) {
            QTimer::singleShot(kRetryDelayMs, this, [this, generation, for_routes, attempt] {
                if (current(generation))
                    request_flex(for_routes, attempt + 1);
            });
        } else if (for_routes) {
            on_route_flex_loaded(result);
        } else {
            on_flex_loaded(result);
        }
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

    flex_sns_ = flex_sns_from_response(result);
    if (flex_sns_.isEmpty()) {
        fail_all_pending_with_flex_error(QStringLiteral("灵活关联未返回可用 SN。"));
        return;
    }

    begin_fallback_phase();
}

void CrossStationRunner::begin_fallback_phase() {
    const quint64 generation = job_generation_;
    phase_ = Phase::Fallback;
    emit phaseChanged(QStringLiteral("Fallback"));
    if (current(generation))
        update_progress(QStringLiteral("正在通过灵活关联 SN 兜底查询…"));
    if (current(generation))
        dispatch_fallback();
}

void CrossStationRunner::dispatch_fallback() {
    const quint64 generation = job_generation_;
    if (!current(generation) || phase_ != Phase::Fallback || dispatching_fallback_)
        return;
    // A cached miss can synchronously enqueue another candidate. Drain those
    // candidates iteratively instead of nesting dispatch calls on the C++ stack.
    dispatching_fallback_ = true;
    while (active_count_ < config_.max_concurrency && !pending_fallback_.isEmpty()) {
        const int index = pending_fallback_.dequeue();
        if (!runtime_at(index).result.filled)
            start_fallback_task(index);
        if (!current(generation))
            return;
    }
    dispatching_fallback_ = false;
    if (pending_fallback_.isEmpty() && active_count_ == 0)
        maybe_finish();
}

void CrossStationRunner::start_fallback_task(int index) {
    auto& runtime = runtime_at(index);
    if (runtime.flex_sn_index >= flex_sns_.size()) {
        complete_task(index, make_cross_station_final_failure(
            runtime.result.task, config_.input_sn, index, runtime.direct_error,
            runtime.flex_sn_attempts));
        return;
    }
    const auto sn = flex_sns_.at(runtime.flex_sn_index++);
    ++runtime.flex_sn_attempts;
    ++active_count_;
    fetch_sn_info(sn, [this, index](bool ok, const SnInfo& info) {
        on_fallback_resolved(index, ok, info);
    });
}

void CrossStationRunner::on_fallback_resolved(int index, bool ok, const SnInfo& info) {
    if (!ok) {
        --active_count_;
        const auto generation = job_generation_;
        const auto& runtime = runtime_at(index);
        const auto alias = flex_sns_.value(runtime.flex_sn_index - 1);
        if (resolution_errors_.contains(alias)) {
            complete_task(index, link_failure(index, get_sn_failed_.value(alias)));
        } else {
            pending_fallback_.enqueue(index);
        }
        if (current(generation))
            dispatch_fallback();
        return;
    }
    request_fallback_value(index, info, 0);
}

void CrossStationRunner::request_fallback_value(int index, const SnInfo& info, int attempt) {
    SnInfo query = info;
    const auto& task = runtime_at(index).result.task;
    query.wip_group = task.wip_group;
    service_->test_value_query(query, task.test_item.trimmed(), task.test_spec.trimmed(),
                               [this, index, info, attempt, generation = job_generation_](const ApiResult& result) {
        if (!current(generation))
            return;
        if (is_retriable_failure(result) && attempt < config_.max_retries) {
            QTimer::singleShot(kRetryDelayMs, this, [this, index, info, generation, attempt] {
                if (current(generation))
                    request_fallback_value(index, info, attempt + 1);
            });
            return;
        }
        on_fallback_test_finished(index, result, info.sn);
    });
}

void CrossStationRunner::fetch_sn_info(const QString& flex_sn, SnInfoCallback callback) {
    const auto cached = get_sn_cache_.constFind(flex_sn);
    if (cached != get_sn_cache_.constEnd()) {
        const SnInfo info = cached.value();
        callback(true, info);
        return;
    }
    if (get_sn_failed_.contains(flex_sn)) {
        callback(false, SnInfo{});
        return;
    }
    QVector<SnInfoCallback>& waiters = sn_info_waiters_[flex_sn];
    waiters.append(std::move(callback));
    if (waiters.size() == 1) {
        request_sn_info(flex_sn, 0);
    }
}

void CrossStationRunner::request_sn_info(const QString& flex_sn, int attempt) {
    const quint64 generation = job_generation_;
    service_->get_sn_info(flex_sn, [this, flex_sn, attempt, generation](const ApiResult& result) {
        if (!current(generation)) {
            return;
        }
        if (!result.result && is_retriable_failure(result) && attempt < config_.max_retries) {
            QTimer::singleShot(kRetryDelayMs, this, [this, flex_sn, attempt, generation]() {
                if (current(generation)) {
                    request_sn_info(flex_sn, attempt + 1);
                }
            });
            return;
        }
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        const bool ok = result.result && description.isObject();
        SnInfo info;
        if (ok) {
            info = sn_info_from_json(description.toObject());
            get_sn_cache_.insert(flex_sn, info);
        } else {
            if (!can_try_another_sn(result))
                resolution_errors_.insert(flex_sn);
            get_sn_failed_.insert(flex_sn, result.fail_description.isEmpty()
                                               ? QStringLiteral("GetSnInfo 查询失败。")
                                               : result.fail_description);
        }
        const QVector<SnInfoCallback> waiters = sn_info_waiters_.take(flex_sn);
        for (const SnInfoCallback& waiter : waiters) {
            if (!current(generation)) {
                return;
            }
            waiter(ok, info);
        }
    });
}

void CrossStationRunner::on_fallback_test_finished(int task_index, const ApiResult& result,
                                                    const QString& used_sn) {
    const quint64 generation = job_generation_;
    --active_count_;
    const auto& task = runtime_at(task_index).result.task;
    if (result.result) {
        start_route_lookup(task_index, make_cross_station_flex_success(
            task, config_.input_sn, task_index, result, used_sn));
    } else if (!can_try_another_sn(result)) {
        complete_task(task_index, make_cross_station_final_failure(
            task, config_.input_sn, task_index, result.fail_description,
            runtime_at(task_index).flex_sn_attempts));
    } else {
        pending_fallback_.enqueue(task_index);
    }
    if (current(generation))
        dispatch_fallback();
}

void CrossStationRunner::start_route_lookup(int task_index, CrossStationResultRow row) {
    const quint64 generation = job_generation_;
    auto& runtime = runtime_at(task_index);
    runtime.route_lookup_active = true;
    row.status = CrossStationRowStatus::Querying;
    row.filled = false;
    runtime.result = row;
    ++active_count_;
    emit rowUpdated(task_index, row);
    if (!current(generation))
        return;
    if (row.query_path == CrossStationQueryPath::Direct)
        try_route_for_sn(task_index, config_.input_sn, true);
    else
        lookup_used_sn(task_index, row.used_sn);
}

void CrossStationRunner::lookup_used_sn(int task_index, const QString& sn) {
    const auto& runtime = runtime_at(task_index);
    const auto group = runtime.result.task.wip_group;
    const auto alias = flex_sns_.value(runtime.flex_sn_index - 1);
    // Only the actual measurement source and its own alias are interchangeable.
    lookup_route_pass_time(task_index, sn, group, [this, task_index, alias, sn](const QString& pass) {
        if (!pass.isEmpty() || alias.isEmpty() || alias == sn)
            finish_route_lookup(task_index, pass);
        else
            try_route_for_sn(task_index, alias, false);
    });
}

void CrossStationRunner::finish_route_lookup(int task_index, const QString& pass_time,
                                             const QString& error) {
    auto& runtime = runtime_at(task_index);
    if (!runtime.route_lookup_active)
        return;
    --active_count_;
    runtime.route_lookup_active = false;
    auto row = runtime.result;
    row.status = error.isEmpty() ? CrossStationRowStatus::Succeeded : CrossStationRowStatus::Failed;
    row.error_message = error;
    row.route_pass_time = pass_time;
    row.filled = true;
    const auto generation = job_generation_;
    complete_task(task_index, std::move(row));
    if (!current(generation))
        return;
    if (phase_ == Phase::Direct)
        dispatch_direct();
    else if (phase_ == Phase::Fallback)
        dispatch_fallback();
}

void CrossStationRunner::request_route_text(const QString& sn, int attempt) {
    const quint64 generation = job_generation_;
    service_->get_sn_route_info(sn, [this, sn, attempt, generation](const ApiResult& result) {
        if (!current(generation)) {
            return;
        }
        if (!result.result && is_retriable_failure(result) && attempt < config_.max_retries) {
            QTimer::singleShot(kRetryDelayMs, this, [this, sn, attempt, generation]() {
                if (current(generation)) {
                    request_route_text(sn, attempt + 1);
                }
            });
            return;
        }
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        const QString text =
            result.result && description.isString() ? description.toString() : QString{};
        RouteIndexResult index;
        if (result.result) {
            index = latest_route_pass_times(text, requested_groups_, service_->remaining_batch_bytes());
            if (!service_->account_batch_bytes(index.estimated_bytes))
                return;
            route_cache_.insert(sn, index.routes);
        } else {
            const auto error = QStringLiteral("途程查询失败，已保留测量值。%1").arg(result.fail_description);
            if (!service_->account_batch_bytes(128 + 2 * error.size()))
                return;
            route_errors_.insert(sn, error);
        }
        const auto waiters = route_waiters_.take(sn);
        for (const auto& waiter : waiters) {
            if (!current(generation))
                return;
            waiter(index.routes);
        }
    });
}

void CrossStationRunner::lookup_route_pass_time(
    int task_index, const QString& sn, const QString& wip_group,
    std::function<void(const QString& pass_time)> done) {
    const auto group = wip_group.trimmed();
    auto deliver = [this, task_index, sn, group, done = std::move(done)](const RoutePassIndex& routes) {
        const auto match = routes.value(group);
        if (route_errors_.contains(sn))
            finish_route_lookup(task_index, {}, route_errors_.value(sn));
        else if (match.invalid_time)
            finish_route_lookup(task_index, {}, QStringLiteral("目标工站的过站时间无效，已保留测量值。"));
        else
            done(match.pass_time_text);
    };
    const auto cached = route_cache_.constFind(sn);
    if (cached != route_cache_.cend() || route_errors_.contains(sn)) {
        deliver(cached == route_cache_.cend() ? RoutePassIndex{} : cached.value());
        return;
    }
    auto& waiters = route_waiters_[sn];
    waiters.append(std::move(deliver));
    if (waiters.size() == 1)
        request_route_text(sn, 0);
}

void CrossStationRunner::try_route_for_sn(int task_index, const QString& sn,
                                          bool allow_flex_fallback) {
    if (stop_requested_) {
        finish_route_lookup(task_index, {});
        return;
    }

    lookup_route_pass_time(task_index, sn, runtime_at(task_index).result.task.wip_group,
                           [this, task_index, allow_flex_fallback](const QString& pass_time) {
        if (!pass_time.isEmpty() || !allow_flex_fallback) {
            finish_route_lookup(task_index, pass_time);
            return;
        }
        ensure_flex_loaded_for_route([this, task_index]() {
            begin_route_flex_tier1(task_index);
        });
    });
}

void CrossStationRunner::begin_route_flex_tier1(int task_index) {
    if (!flex_lookup_error_.isEmpty()) {
        runtime_at(task_index).result.link_error = flex_lookup_error_;
        finish_route_lookup(task_index, {}, QStringLiteral("过站时间未确认，已保留测量值。"));
        return;
    }
    continue_route_flex_tier1(task_index, 0);
}

void CrossStationRunner::continue_route_flex_tier1(int task_index, int flex_index) {
    const auto group = runtime_at(task_index).result.task.wip_group.trimmed();
    for (int i = flex_index; i < flex_sns_.size(); ++i) {
        const auto& sn = flex_sns_.at(i);
        const auto cached = route_cache_.constFind(sn);
        if (cached == route_cache_.cend() || cached->value(group).invalid_time) {
            lookup_route_pass_time(task_index, sn, group, [this, task_index, i](const QString& time) {
                if (!time.isEmpty())
                    finish_route_lookup(task_index, time);
                else
                    continue_route_flex_tier1(task_index, i + 1);
            });
            return;
        }
        const auto time = cached->value(group).pass_time_text;
        if (!time.isEmpty()) {
            finish_route_lookup(task_index, time);
            return;
        }
    }
    continue_route_flex_tier2(task_index, 0);
}

void CrossStationRunner::continue_route_flex_tier2(int task_index, int flex_index) {
    const auto group = runtime_at(task_index).result.task.wip_group.trimmed();
    for (int i = flex_index; i < flex_sns_.size(); ++i) {
        const auto& sn = flex_sns_.at(i);
        if (resolution_errors_.contains(sn)) {
            finish_route_lookup(task_index, {}, get_sn_failed_.value(sn));
            return;
        }
        if (get_sn_failed_.contains(sn))
            continue;
        const auto info = get_sn_cache_.constFind(sn);
        if (info == get_sn_cache_.cend()) {
            fetch_sn_info(sn, [this, task_index, i](bool, const SnInfo&) {
                continue_route_flex_tier2(task_index, i);
            });
            return;
        }
        const auto cached = route_cache_.constFind(info->sn);
        if (cached == route_cache_.cend() || cached->value(group).invalid_time) {
            lookup_route_pass_time(task_index, info->sn, group, [this, task_index, i](const QString& time) {
                if (!time.isEmpty())
                    finish_route_lookup(task_index, time);
                else
                    continue_route_flex_tier2(task_index, i + 1);
            });
            return;
        }
        const auto time = cached->value(group).pass_time_text;
        if (!time.isEmpty()) {
            finish_route_lookup(task_index, time);
            return;
        }
    }
    finish_route_lookup(task_index, {});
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
    request_flex(true, 0);
}

void CrossStationRunner::on_route_flex_loaded(const ApiResult& result) {
    --active_count_;
    flex_loaded_ = true;
    if (!result.result) {
        flex_sns_.clear();
        flex_lookup_error_ = QStringLiteral("关联查询失败。%1").arg(result.fail_description);
    } else {
        flex_sns_ = flex_sns_from_response(result);
    }

    const QVector<std::function<void()>> waiters = route_flex_waiters_;
    route_flex_waiters_.clear();
    const auto generation = job_generation_;
    for (const auto& waiter : waiters) {
        if (!current(generation))
            return;
        waiter();
    }
    if (!current(generation))
        return;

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
    runtime.direct_error.clear();
    ++completed_count_;
    const auto generation = job_generation_;
    emit rowUpdated(task_index, row);
    if (current(generation))
        update_progress();
}

CrossStationResultRow CrossStationRunner::link_failure(int index, const QString& shared_error) {
    const auto& runtime = runtime_at(index);
    auto row = make_cross_station_final_failure(runtime.result.task, config_.input_sn, index,
                                                 runtime.direct_error, runtime.flex_sn_attempts);
    row.link_error = shared_error;
    return row;
}

void CrossStationRunner::fail_all_pending_with_flex_error(const QString& error) {
    const auto generation = job_generation_;
    phase_ = Phase::LoadFlex;
    for (int sent = 0; current(generation) && !pending_fallback_.isEmpty() && sent < 1024; ++sent) {
        const int index = pending_fallback_.dequeue();
        complete_task(index, link_failure(index, error));
    }
    if (!current(generation))
        return;
    if (pending_fallback_.isEmpty()) {
        maybe_finish();
        return;
    }
    QTimer::singleShot(0, this, [this, generation, error] {
        if (current(generation))
            fail_all_pending_with_flex_error(error);
    });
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

    running_ = false;
    phase_ = Phase::Done;

    CrossStationJobStats stats;
    stats.error = batch_error_;
    stats.stopped = stop_requested_;
    stats.total = config_.tasks.size();
    for (const TaskRuntime& runtime : runtimes_) {
        if (runtime.result.status == CrossStationRowStatus::Succeeded) {
            ++stats.succeeded;
        } else if (runtime.result.filled) {
            ++stats.failed;
        }
    }
    route_waiters_.clear();
    route_flex_waiters_.clear();
    sn_info_waiters_.clear();
    route_cache_.clear();
    route_errors_.clear();
    get_sn_cache_.clear();
    get_sn_failed_.clear();
    resolution_errors_.clear();
    flex_sns_.clear();
    runtimes_.clear();
    emit finished(stats);
}

void CrossStationRunner::update_progress(const QString& status) {
    if (completed_count_ < config_.tasks.size() && status.isEmpty() && progress_clock_.elapsed() < 50)
        return;
    progress_clock_.restart();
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
    return result.network_error || result.http_status >= 500;
}

CrossStationRunner::TaskRuntime& CrossStationRunner::runtime_at(int index) {
    return runtimes_[index];
}
