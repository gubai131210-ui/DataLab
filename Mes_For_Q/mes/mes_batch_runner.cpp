#include "mes_batch_runner.h"

#include "mes_batch_result_builder.h"
#include "route_filter.h"

#include <QJsonValue>
#include <QMetaType>
#include <QSet>
#include <QTimer>

namespace {

QString resolve_error_message(const ApiResult& result) {
    return result.fail_description.isEmpty()
        ? QStringLiteral("GetSnInfo 查询失败。")
        : result.fail_description;
}

}  // namespace

MesBatchRunner::MesBatchRunner(MesApiService* service, QObject* parent)
    : QObject(parent), service_(service) {
    qRegisterMetaType<BatchRow>("BatchRow");
    qRegisterMetaType<BatchJobStats>("BatchJobStats");
}

bool MesBatchRunner::is_running() const {
    return running_;
}

void MesBatchRunner::start(const BatchJobConfig& config) {
    const bool is_time_range = config.api_name == QLatin1String("TimeRangeTestValueQuery");
    if (running_ || (config.tasks.isEmpty() && !is_time_range)) {
        return;
    }
    if (is_time_range && config.route_filter_input_sns.isEmpty()) {
        return;
    }
    service_->begin_request_generation();
    config_ = config;
    running_ = true;
    stop_requested_ = false;
    active_count_ = 0;
    completed_count_ = 0;
    results_.clear();
    sn_cache_.clear();
    sn_failed_.clear();
    route_pass_times_.clear();
    pending_resolve_sns_.clear();
    pending_route_sns_.clear();
    pending_query_indices_.clear();
    route_filter_total_ = 0;
    route_filter_completed_ = 0;

    if (is_time_range) {
        begin_route_filter_phase();
        return;
    }

    results_.resize(config_.tasks.size());
    if (needs_route_lookup_phase()) {
        begin_route_lookup_phase();
        return;
    }

    if (needs_resolve_phase()) {
        phase_ = Phase::ResolveSn;
        const QStringList resolve_sns = unique_input_sns();
        for (const QString& sn : resolve_sns) {
            pending_resolve_sns_.enqueue(sn);
        }
        emit phaseChanged(QStringLiteral("ResolveSn"));
        update_progress(QStringLiteral("正在解析 SN..."));
        dispatch_resolve();
        return;
    }

    prefill_direct_sn_cache();
    begin_query_phase();
}

void MesBatchRunner::request_stop() {
    if (!running_ || stop_requested_) {
        return;
    }
    stop_requested_ = true;
    service_->abort_all();
    pending_resolve_sns_.clear();
    pending_route_sns_.clear();
    pending_query_indices_.clear();
    active_count_ = 0;
    cancel_unfilled_tasks();
    finish_job();
}

bool MesBatchRunner::needs_route_lookup_phase() const {
    return config_.api_name == QLatin1String("TestValueQuery")
        && !config_.wip_group.trimmed().isEmpty();
}

bool MesBatchRunner::needs_resolve_phase() const {
    if (config_.api_name == QLatin1String("GetSnInfo")) {
        return false;
    }
    if (is_test_value_api() && config_.use_internal_sn_direct) {
        return false;
    }
    return true;
}

bool MesBatchRunner::is_test_value_api() const {
    return config_.api_name == QLatin1String("TestValueQuery")
        || config_.api_name == QLatin1String("TimeRangeTestValueQuery");
}

QStringList MesBatchRunner::unique_input_sns() const {
    QSet<QString> sns;
    for (const BatchTask& task : config_.tasks) {
        sns.insert(task.input_sn);
    }
    return sns.values();
}

void MesBatchRunner::prefill_direct_sn_cache() {
    if (!is_test_value_api() || !config_.use_internal_sn_direct) {
        return;
    }
    for (const QString& sn : unique_input_sns()) {
        sn_cache_.insert(sn, make_direct_test_value_info(sn, config_.wip_group));
    }
}

void MesBatchRunner::begin_route_lookup_phase() {
    phase_ = Phase::RouteLookup;
    const QStringList lookup_sns = unique_input_sns();
    route_filter_total_ = lookup_sns.size();
    route_filter_completed_ = 0;
    for (const QString& sn : lookup_sns) {
        pending_route_sns_.enqueue(sn);
    }
    emit phaseChanged(QStringLiteral("RouteLookup"));
    update_progress(QStringLiteral("正在查询途程过站时间…"));
    dispatch_route_filter();
}

void MesBatchRunner::begin_route_filter_phase() {
    phase_ = Phase::RouteFilter;
    route_filter_total_ = config_.route_filter_input_sns.size();
    route_filter_completed_ = 0;
    for (const QString& sn : config_.route_filter_input_sns) {
        pending_route_sns_.enqueue(sn);
    }
    emit phaseChanged(QStringLiteral("RouteFilter"));
    update_progress(QStringLiteral("正在查询途程记录并筛选 SN..."));
    dispatch_route_filter();
}

void MesBatchRunner::dispatch_route_filter() {
    if (stop_requested_) {
        if (active_count_ == 0) {
            finish_job();
        }
        return;
    }
    while (active_count_ < config_.max_concurrency && !pending_route_sns_.isEmpty()) {
        const QString sn = pending_route_sns_.dequeue();
        ++active_count_;
        service_->get_sn_route_info(sn, [this, sn](const ApiResult& result) {
            on_route_filter_finished(sn, result);
        });
    }
    if (pending_route_sns_.isEmpty() && active_count_ == 0) {
        if (phase_ == Phase::RouteFilter) {
            finalize_route_filter_and_build_tasks();
        } else if (phase_ == Phase::RouteLookup) {
            finalize_route_lookup_and_continue();
        }
    }
}

void MesBatchRunner::on_route_filter_finished(const QString& sn, const ApiResult& result) {
    --active_count_;
    ++route_filter_completed_;
    if (result.result) {
        const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
        const QString description_text = description.isString() ? description.toString() : QString{};
        if (phase_ == Phase::RouteLookup) {
            const RouteFilterResult looked_up =
                lookup_latest_pass_time_for_wip_group(description_text, config_.wip_group);
            if (looked_up.matched) {
                route_pass_times_.insert(sn, looked_up.pass_time_text);
            }
        } else {
            const RouteFilterResult filtered =
                filter_route_for_wip_group(description_text, config_.wip_group,
                                           config_.route_start_time, config_.route_end_time);
            if (filtered.matched) {
                route_pass_times_.insert(sn, filtered.pass_time_text);
            }
        }
    }

    update_progress(phase_ == Phase::RouteLookup
                        ? QStringLiteral("过站时间 %1/%2")
                              .arg(route_filter_completed_)
                              .arg(route_filter_total_)
                        : QStringLiteral("途程筛选 %1/%2").arg(route_filter_completed_)
                              .arg(route_filter_total_));
    if (phase_ == Phase::RouteFilter || phase_ == Phase::RouteLookup) {
        if (!stop_requested_) {
            dispatch_route_filter();
        } else if (active_count_ == 0) {
            finish_job();
        }
    }
}

void MesBatchRunner::finalize_route_filter_and_build_tasks() {
    QStringList passed_sns;
    for (const QString& sn : config_.route_filter_input_sns) {
        if (route_pass_times_.contains(sn)) {
            passed_sns.append(sn);
        }
    }
    emit routeFilterCompleted(config_.route_filter_input_sns.size(), passed_sns.size(), passed_sns);

    if (passed_sns.isEmpty()) {
        finish_job();
        return;
    }

    config_.tasks = expand_test_value_batch_tasks(passed_sns, config_.test_items);
    for (BatchTask& task : config_.tasks) {
        task.route_pass_time = route_pass_times_.value(task.input_sn);
    }
    results_.resize(config_.tasks.size());
    completed_count_ = 0;

  update_progress(QStringLiteral("输入 %1 条，途程筛选通过 %2 条，开始查询测试值…")
                        .arg(config_.route_filter_input_sns.size())
                        .arg(passed_sns.size()));

    if (needs_resolve_phase()) {
        phase_ = Phase::ResolveSn;
        pending_resolve_sns_.clear();
        for (const QString& sn : passed_sns) {
            pending_resolve_sns_.enqueue(sn);
        }
        emit phaseChanged(QStringLiteral("ResolveSn"));
        update_progress(QStringLiteral("正在解析 SN..."));
        dispatch_resolve();
        return;
    }

    prefill_direct_sn_cache();
    begin_query_phase();
}

void MesBatchRunner::finalize_route_lookup_and_continue() {
    for (BatchTask& task : config_.tasks) {
        task.route_pass_time = route_pass_times_.value(task.input_sn);
    }

    if (needs_resolve_phase()) {
        phase_ = Phase::ResolveSn;
        pending_resolve_sns_.clear();
        for (const QString& sn : unique_input_sns()) {
            pending_resolve_sns_.enqueue(sn);
        }
        emit phaseChanged(QStringLiteral("ResolveSn"));
        update_progress(QStringLiteral("正在解析 SN..."));
        dispatch_resolve();
        return;
    }

    prefill_direct_sn_cache();
    begin_query_phase();
}

void MesBatchRunner::begin_query_phase() {
    phase_ = Phase::Query;
    pending_query_indices_.clear();
    for (const BatchTask& task : config_.tasks) {
        if (task.index < 0 || task.index >= results_.size()) {
            continue;
        }
        if (results_.at(task.index).filled) {
            continue;
        }
        pending_query_indices_.enqueue(task.index);
    }
    emit phaseChanged(QStringLiteral("Query"));
    if (stop_requested_) {
        cancel_unfilled_tasks();
        maybe_finish();
        return;
    }
    update_progress(QStringLiteral("正在查询..."));
    dispatch_query();
}

void MesBatchRunner::dispatch_resolve() {
    if (stop_requested_) {
        if (active_count_ == 0) {
            cancel_unfilled_tasks();
            maybe_finish();
        }
        return;
    }
    while (active_count_ < config_.max_concurrency && !pending_resolve_sns_.isEmpty()) {
        const QString sn = pending_resolve_sns_.dequeue();
        ++active_count_;
        service_->get_sn_info(sn, [this, sn](const ApiResult& result) {
            on_resolve_finished(sn, result);
        });
    }
    if (pending_resolve_sns_.isEmpty() && active_count_ == 0) {
        begin_query_phase();
    }
}

void MesBatchRunner::dispatch_query() {
    if (stop_requested_) {
        if (active_count_ == 0) {
            cancel_unfilled_tasks();
            maybe_finish();
        }
        return;
    }
    while (active_count_ < config_.max_concurrency && !pending_query_indices_.isEmpty()) {
        const int task_index = pending_query_indices_.dequeue();
        if (task_index < 0 || task_index >= results_.size()) {
            continue;
        }
        if (results_.at(task_index).filled) {
            continue;
        }
        ++active_count_;
        run_query_with_retry(task_index, 0);
    }
    if (pending_query_indices_.isEmpty() && active_count_ == 0) {
        maybe_finish();
    }
}

void MesBatchRunner::on_resolve_finished(const QString& sn, const ApiResult& result) {
    --active_count_;
    const QJsonValue description = result.raw_json.value(QStringLiteral("description"));
    if (result.result && description.isObject()) {
        SnInfo info = sn_info_from_json(description.toObject());
        if (is_test_value_api()) {
            info.wip_group = config_.wip_group;
        }
        sn_cache_.insert(sn, info);
    } else if (is_test_value_api()) {
        const QString error = resolve_error_message(result);
        sn_failed_.insert(sn, error);
        fail_tasks_for_sn(sn, error);
    } else {
        sn_failed_.insert(sn, resolve_error_message(result));
        for (const BatchTask& task : config_.tasks) {
            if (task.input_sn != sn || task.index < 0 || task.index >= results_.size()
                || results_.at(task.index).filled) {
                continue;
            }
            complete_task(task.index, build_flexible_link_row(task, result));
        }
    }

    if (phase_ == Phase::ResolveSn) {
        if (!stop_requested_) {
            dispatch_resolve();
        } else if (active_count_ == 0) {
            cancel_unfilled_tasks();
            maybe_finish();
        }
    }
}

void MesBatchRunner::run_query_with_retry(int task_index, int attempt) {
    if (stop_requested_) {
        --active_count_;
        const BatchTask& task = task_at(task_index);
        complete_task(task_index, build_cancelled_row(task, config_.api_name));
        if (phase_ == Phase::Query) {
            dispatch_query();
        }
        return;
    }

    const BatchTask& task = task_at(task_index);
    const auto finish = [this, task_index, attempt](const ApiResult& result) {
        if (!result.result && is_retriable_failure(result) && attempt < config_.max_retries
            && !stop_requested_) {
            QTimer::singleShot(1000, this, [this, task_index, attempt]() {
                if (stop_requested_) {
                    --active_count_;
                    const BatchTask& stopped_task = task_at(task_index);
                    complete_task(task_index,
                                  build_cancelled_row(stopped_task, config_.api_name));
                    if (phase_ == Phase::Query) {
                        dispatch_query();
                    }
                    return;
                }
                run_query_with_retry(task_index, attempt + 1);
            });
            return;
        }
        on_query_finished(task_index, result);
    };

    if (config_.api_name == QLatin1String("GetSnInfo")) {
        service_->get_sn_info(task.input_sn, finish);
        return;
    }

    const auto cached = sn_cache_.constFind(task.input_sn);
    if (cached == sn_cache_.cend()) {
        ApiResult missing;
        missing.result = false;
        missing.fail_description = sn_failed_.value(
            task.input_sn, QStringLiteral("SN 解析结果不可用。"));
        finish(missing);
        return;
    }

    if (config_.api_name == QLatin1String("QueryFlexibleLink")) {
        service_->query_flexible_link(cached.value(), config_.flexible_link_group, finish);
        return;
    }

    service_->test_value_query(cached.value(), task.test_item.test_item,
                               task.test_item.test_spec, finish);
}

void MesBatchRunner::on_query_finished(int task_index, const ApiResult& result) {
    --active_count_;
    const BatchTask& task = task_at(task_index);
    BatchRow row;
    if (config_.api_name == QLatin1String("GetSnInfo")) {
        row = build_get_sn_info_row(task, result);
    } else if (config_.api_name == QLatin1String("QueryFlexibleLink")) {
        row = build_flexible_link_row(task, result);
    } else if (config_.api_name == QLatin1String("TimeRangeTestValueQuery")) {
        row = build_time_range_test_value_row(task, result);
    } else {
        row = build_test_value_row(task, result);
    }
    if (!result.result) {
        qWarning().noquote() << QStringLiteral("批量查询失败 [%1] %2：%3")
            .arg(config_.api_name, task.input_sn, result.fail_description);
    }
    complete_task(task_index, row);
    if (phase_ == Phase::Query) {
        dispatch_query();
    }
}

void MesBatchRunner::fail_tasks_for_sn(const QString& sn, const QString& error) {
    for (const BatchTask& task : config_.tasks) {
        if (task.input_sn != sn || task.index < 0 || task.index >= results_.size()
            || results_.at(task.index).filled) {
            continue;
        }
        if (config_.api_name == QLatin1String("TimeRangeTestValueQuery")) {
            complete_task(task.index, build_time_range_test_value_failure_row(task, error));
        } else {
            complete_task(task.index, build_test_value_failure_row(task, error));
        }
    }
    qWarning().noquote() << QStringLiteral("批量 GetSnInfo 失败 [%1]：%2").arg(sn, error);
}

void MesBatchRunner::complete_task(int index, BatchRow row) {
    if (index < 0 || index >= results_.size() || results_.at(index).filled) {
        return;
    }
    results_[index] = row;
    emit taskCompleted(index, row);
    ++completed_count_;
    update_progress();
}

void MesBatchRunner::cancel_unfilled_tasks() {
    for (const BatchTask& task : config_.tasks) {
        if (task.index < 0 || task.index >= results_.size()
            || results_.at(task.index).filled) {
            continue;
        }
        complete_task(task.index, build_cancelled_row(task, config_.api_name));
    }
}

void MesBatchRunner::maybe_finish() {
    if (!running_) {
        return;
    }
    if (config_.tasks.isEmpty() && phase_ != Phase::RouteFilter && phase_ != Phase::RouteLookup) {
        finish_job();
        return;
    }
    if (completed_count_ < config_.tasks.size()) {
        return;
    }
    finish_job();
}

void MesBatchRunner::finish_job() {
    if (!running_) {
        return;
    }
    running_ = false;
    phase_ = Phase::None;

    BatchJobStats stats;
    stats.total = config_.tasks.size();
    for (const BatchRow& row : results_) {
        if (row.values.size() < 2) {
            ++stats.failed;
            continue;
        }
        const QString status = row.values.at(row.values.size() - 2);
        if (status == QStringLiteral("成功")) {
            ++stats.succeeded;
        } else {
            ++stats.failed;
        }
    }
    emit finished(stats);
}

void MesBatchRunner::update_progress(const QString& status) {
    QString message = status;
    if (message.isEmpty()) {
        message = QStringLiteral("已完成 %1/%2")
            .arg(completed_count_)
            .arg(config_.tasks.size());
    }
    emit progressChanged(completed_count_, config_.tasks.size(), message);
}

bool MesBatchRunner::is_retriable_failure(const ApiResult& result) {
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

const BatchTask& MesBatchRunner::task_at(int index) const {
    return config_.tasks.at(index);
}
