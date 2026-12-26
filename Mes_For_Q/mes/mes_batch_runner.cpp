#include "mes_batch_runner.h"

#include "mes_batch_result_builder.h"
#include "route_filter.h"

#include <QJsonValue>
#include <QMetaType>
#include <utility>

namespace {
constexpr int kRetryDelayMs = 1000;
constexpr int kProgressIntervalMs = 50;
constexpr int kRowsPerSlice = 1024;

bool transient_read_error(const ApiResult& result) {
    return !result.result && (result.network_error || result.http_status >= 500);
}
}  // namespace

MesBatchRunner::MesBatchRunner(MesApiService* service, QObject* parent)
    : QObject(parent)
    , config_source_(service)
    , service_(new MesApiService(service ? service->config() : MesConfig{}, this))
    , retry_timer_(new QTimer(this)) {
    connect(service_, &MesApiService::batchLimitReached, this, [this](const QString& message) {
        stats_.error = message;
        request_stop();
    });
    qRegisterMetaType<BatchRow>("BatchRow");
    qRegisterMetaType<BatchJobStats>("BatchJobStats");
    retry_timer_->setSingleShot(true);
    retry_timer_->setTimerType(Qt::PreciseTimer);
    connect(retry_timer_, &QTimer::timeout, this, &MesBatchRunner::pump);
}

bool MesBatchRunner::is_running() const {
    return running_;
}

const QVector<BatchTask>& MesBatchRunner::tasks() const {
    return config_.tasks;
}

void MesBatchRunner::release_finished_tasks() {
    if (!running_)
        config_ = {};
}

bool MesBatchRunner::current(quint64 generation) const {
    return running_ && !stopping_ && generation == generation_;
}

bool MesBatchRunner::is_test_value_api() const {
    return config_.api_name == QLatin1String("TestValueQuery")
        || config_.api_name == QLatin1String("TimeRangeTestValueQuery");
}

bool MesBatchRunner::needs_resolve() const {
    return config_.api_name != QLatin1String("GetSnInfo")
        && !(is_test_value_api() && config_.use_internal_sn_direct);
}

void MesBatchRunner::start(const BatchJobConfig& config) {
    // A time-range retry already carries filtered rows with their pass times.
    const bool filter = config.api_name == QLatin1String("TimeRangeTestValueQuery")
        && config.tasks.isEmpty();
    if (running_ || (filter ? config.route_filter_input_sns.isEmpty() : config.tasks.isEmpty()))
        return;
    if (config_source_)
        service_->set_config(config_source_->config());
    service_->begin_batch_reads();
    ++generation_;
    config_ = config;
    config_.max_concurrency = qBound(1, config.max_concurrency, kMesMaxConcurrency);
    running_ = true;
    stopping_ = false;
    filtering_ = filter;
    query_announced_ = false;
    stats_ = {};
    route_count_ = 0;
    next_input_ = 0;
    active_ = 0;
    clock_.start();
    last_progress_ms_ = -kProgressIntervalMs;
    if (config.tasks.size() > kMesMaxBatchRows
        || (filter && (config.route_filter_input_sns.size() > kMesMaxBatchRows
                        || config.test_items.isEmpty()))) {
        stats_.error = QStringLiteral("请检查测试项，并将每批输入或结果控制在 %1 行以内。")
                           .arg(kMesMaxBatchRows);
        finish_job();
        return;
    }
    if (filter)
        start_filter();
    else
        start_tasks();
}

void MesBatchRunner::request_stop() {
    if (!running_ || stopping_)
        return;
    stopping_ = true;
    stats_.stopped = true;
    ++generation_;
    retry_timer_->stop();
    service_->abort_all();
    // A direct receiver may stop the job and a finished receiver may start
    // another one. Every receiver must see this row before either notification.
    if (task_signal_depth_ > 0) {
        stop_after_delivery_ = true;
        return;
    }
    finish_cancelled_rows(0);
}

void MesBatchRunner::finish_cancelled_rows(int first) {
    // Do not run a nested event loop here. Stop owns the batch until the last
    // slice is delivered. The QObject context drops deferred work on close.
    const int end = qMin(first + kRowsPerSlice, static_cast<int>(filled_.size()));
    for (int i = first; i < end; ++i) {
        if (!filled_.testBit(i))
            complete_task(i, build_cancelled_row(task_at(i), config_.api_name));
    }
    if (end < filled_.size()) {
        QTimer::singleShot(0, this, [this, end] { finish_cancelled_rows(end); });
        return;
    }
    finish_job();
}

void MesBatchRunner::start_filter() {
    const quint64 generation = generation_;
    filter_inputs_ = dedupe_sn_list(config_.route_filter_input_sns);
    emit phaseChanged(QStringLiteral("RouteFilter"));
    if (current(generation))
        update_progress(QStringLiteral("正在查询途程记录并筛选 SN…"));
    if (current(generation))
        pump();
}

void MesBatchRunner::finish_filter() {
    const quint64 generation = generation_;
    QStringList passed;
    for (const auto& sn : std::as_const(config_.route_filter_input_sns)) {
        if (pass_times_.contains(sn))
            passed.append(sn);
    }
    if (!passed.isEmpty() && !mes_batch_fits(passed.size(), config_.test_items.size())) {
        stats_.error = QStringLiteral("筛选后超过 %1 行，请分批查询。").arg(kMesMaxBatchRows);
        finish_job();
        return;
    }
    emit routeFilterCompleted(config_.route_filter_input_sns.size(), passed.size(), passed);
    if (!current(generation))
        return;
    if (passed.isEmpty()) {
        finish_job();
        return;
    }
    config_.tasks = expand_test_value_batch_tasks(passed, config_.test_items);
    for (BatchTask& task : config_.tasks)
        task.route_pass_time = pass_times_.value(task.input_sn);
    pass_times_.clear();
    filter_inputs_.clear();
    filtering_ = false;
    start_tasks();
}

void MesBatchRunner::start_tasks() {
    const quint64 generation = generation_;
    const int n = static_cast<int>(config_.tasks.size());
    for (int i = 0; i < n; ++i) {
        // The signal index addresses the caller's row, also for a retry subset.
        if (task_at(i).index != i)
            config_.tasks[i].index = i;
    }
    plan_.build(config_.tasks, is_test_value_api());
    stats_.total = n;
    filled_.fill(false, n);
    next_input_ = 0;
    const bool route = config_.api_name == QLatin1String("TestValueQuery")
        && !config_.wip_group.trimmed().isEmpty();
    first_kind_ = route ? Kind::Route : needs_resolve() ? Kind::Resolve : Kind::Query;
    if (route || needs_resolve()) {
        emit phaseChanged(route ? QStringLiteral("RouteLookup") : QStringLiteral("ResolveSn"));
        if (current(generation))
            update_progress(route ? QStringLiteral("正在查询过站时间…") : QStringLiteral("正在解析 SN…"));
    }
    if (current(generation))
        pump();
}

bool MesBatchRunner::take_work(Work& work) {
    if (!waiting_.isEmpty() && waiting_.head().due <= clock_.elapsed()) {
        work = waiting_.dequeue().work;
        return true;
    }
    // Retry waits release their slot, but a server outage must not build an
    // unbounded backlog of delayed requests. The cap includes live requests.
    if (waiting_.size() + active_ >= 2 * config_.max_concurrency)
        return false;
    if (!ready_.isEmpty()) {
        work = ready_.dequeue();
        return true;
    }
    if (filtering_ && next_input_ < filter_inputs_.size()) {
        work = {Kind::Filter, next_input_++};
        return true;
    }
    if (!filtering_ && next_input_ < plan_.group_count()) {
        work = {first_kind_, plan_.first(next_input_++)};
        if (work.kind == Kind::Route && config_.reuse_route_times) {
            const auto& task = task_at(work.index);
            if (task.route_checked || !task.route_pass_time.isEmpty())
                work.kind = needs_resolve() ? Kind::Resolve : Kind::Query;
        }
        return true;
    }
    return false;
}

void MesBatchRunner::pump() {
    const quint64 generation = generation_;
    Work work{};
    while (current(generation) && active_ < config_.max_concurrency && take_work(work)) {
        ++active_;
        if (work.kind == Kind::Query && !query_announced_) {
            query_announced_ = true;
            emit phaseChanged(QStringLiteral("Query"));
            if (!current(generation))
                return;
        }
        submit(work);
    }
    if (!current(generation))
        return;
    if (!waiting_.isEmpty() && active_ < config_.max_concurrency) {
        const auto delay = qMax<qint64>(0, waiting_.head().due - clock_.elapsed());
        retry_timer_->start(static_cast<int>(delay));
    }
    if (active_ != 0 || !waiting_.isEmpty())
        return;
    retry_timer_->stop();
    if (filtering_)
        finish_filter();
    else if (stats_.succeeded + stats_.failed == stats_.total)
        finish_job();
    else {
        stats_.error = QStringLiteral("结果行数不完整，已停止本批查询，请重试未完成项。");
        request_stop();
    }
}

void MesBatchRunner::submit(Work work) {
    const auto done = [this, work, generation = generation_](const ApiResult& result) {
        if (current(generation))
            received(work, result);
    };
    if (work.kind == Kind::Filter) {
        service_->get_sn_route_info(filter_inputs_.at(work.index), done);
        return;
    }
    const auto& task = task_at(work.index);
    if (work.kind == Kind::Route) {
        service_->get_sn_route_info(task.input_sn, done);
        return;
    }
    if (work.kind == Kind::Resolve) {
        service_->get_sn_info(task.input_sn, done);
        return;
    }
    // Queue only the next distinct test for this SN; retries must not enqueue it twice.
    if (!work.attempt && plan_.next(work.index) >= 0)
        ready_.enqueue({Kind::Query, plan_.next(work.index)});
    if (config_.api_name == QLatin1String("GetSnInfo")) {
        service_->get_sn_info(task.input_sn, done);
        return;
    }
    const auto info = needs_resolve() ? resolved_.value(task.input_sn).info
        : make_direct_test_value_info(task.input_sn, config_.wip_group);
    if (config_.api_name == QLatin1String("QueryFlexibleLink"))
        service_->query_flexible_link(info, config_.flexible_link_group, done);
    else
        service_->test_value_query(info, task.test_item.test_item, task.test_item.test_spec, done);
}

void MesBatchRunner::received(Work work, const ApiResult& result) {
    const quint64 generation = generation_;
    if (transient_read_error(result) && work.attempt < config_.max_retries) {
        ++work.attempt;
        waiting_.enqueue({work, clock_.elapsed() + kRetryDelayMs});
    } else if (work.kind == Kind::Filter || work.kind == Kind::Route) {
        received_route(work, result);
    } else if (work.kind == Kind::Resolve) {
        received_sn(work.index, result);
        return;
    } else {
        deliver_query(work.index, result);
        return;
    }
    finish_read(generation);
}

void MesBatchRunner::finish_read(quint64 generation) {
    // A receiver can open a nested event loop. Keep this slot active until
    // every duplicate row has been delivered, even if other replies finish.
    if (current(generation)) {
        --active_;
        pump();
    }
}

void MesBatchRunner::received_route(Work work, const ApiResult& result) {
    const auto desc = result.raw_json.value(QStringLiteral("description"));
    ++route_count_;
    const QString text = result.result ? desc.toString() : QString{};
    const auto match = work.kind == Kind::Filter
        ? filter_route_for_wip_group(text, config_.wip_group, config_.route_start_time,
                                     config_.route_end_time)
        : lookup_latest_pass_time_for_wip_group(text, config_.wip_group);
    const bool checked = result.result && desc.isString() && !match.invalid_time;
    if (!checked)
        ++stats_.route_failures;
    if (work.kind == Kind::Filter) {
        if (match.matched)
            pass_times_.insert(filter_inputs_.at(work.index), match.pass_time_text);
    } else {
        for (int i = work.index; i >= 0; i = plan_.next(i)) {
            for (int row = i; row >= 0; row = plan_.duplicate(row)) {
                config_.tasks[row].route_pass_time = match.pass_time_text;
                config_.tasks[row].route_checked = checked;
            }
        }
        ready_.enqueue({needs_resolve() ? Kind::Resolve : Kind::Query, work.index});
    }
    update_progress();
}

void MesBatchRunner::received_sn(int first, const ApiResult& result) {
    const auto desc = result.raw_json.value(QStringLiteral("description"));
    SnInfo info = sn_info_from_json(desc.toObject());
    if (!result.result || info.sn.trimmed().isEmpty()) {
        ApiResult error = result;
        error.result = false;
        if (error.fail_description.isEmpty())
            error.fail_description = QStringLiteral("GetSnInfo 未返回有效 SN。");
        deliver_rows(first, plan_.next(first), error);
        return;
    }
    if (is_test_value_api())
        info.wip_group = config_.wip_group;
    int reads = 0;
    for (int i = first; i >= 0; i = plan_.next(i))
        ++reads;
    resolved_.insert(task_at(first).input_sn, ResolvedSn{std::move(info), reads});
    ready_.enqueue({Kind::Query, first});
    finish_read(generation_);
}

void MesBatchRunner::deliver_query(int leader, const ApiResult& result) {
    if (needs_resolve()) {
        auto entry = resolved_.find(task_at(leader).input_sn);
        if (entry != resolved_.end() && --entry->remaining == 0)
            resolved_.erase(entry);
    }
    deliver_rows(leader, -1, result);
}

BatchRow MesBatchRunner::result_row(int index, const ApiResult& result) const {
    const auto& task = task_at(index);
    if (config_.api_name == QLatin1String("GetSnInfo"))
        return build_get_sn_info_row(task, result);
    if (config_.api_name == QLatin1String("QueryFlexibleLink"))
        return build_flexible_link_row(task, result);
    if (config_.api_name == QLatin1String("TimeRangeTestValueQuery"))
        return build_time_range_test_value_row(task, result);
    return build_test_value_row(task, result);
}

void MesBatchRunner::deliver_rows(int index, int next_test, const ApiResult& result, BatchRow row) {
    const quint64 generation = generation_;
    int remaining = kRowsPerSlice;
    // A failed SN lookup covers all its tests. Preserve the next distinct test
    // even when the slice ends partway through a chain of duplicate rows.
    while (index >= 0 && remaining-- > 0) {
        if (!row.filled)
            row = result_row(index, result);
        else if (is_test_value_api() && row.values.at(1) != task_at(index).route_pass_time)
            row.values[1] = task_at(index).route_pass_time;
        complete_task(index, row);
        if (!current(generation))
            return;
        index = plan_.duplicate(index);
        if (index < 0 && next_test >= 0) {
            index = next_test;
            next_test = plan_.next(index);
            row = {};
        }
    }
    if (index < 0) {
        finish_read(generation);
        return;
    }
    // Carry the parsed fields across slices so a large reading has one backing store.
    QTimer::singleShot(0, this, [this, generation, index, next_test, result, row = std::move(row)]() mutable {
        if (current(generation))
            deliver_rows(index, next_test, result, std::move(row));
    });
}

void MesBatchRunner::complete_task(int index, const BatchRow& row) {
    if (filled_.testBit(index))
        return;
    filled_.setBit(index);
    if (is_failed_batch_row(row))
        ++stats_.failed;
    else
        ++stats_.succeeded;
    const quint64 generation = generation_;
    ++task_signal_depth_;
    emit taskCompleted(index, row);
    --task_signal_depth_;
    if (!task_signal_depth_ && stop_after_delivery_) {
        stop_after_delivery_ = false;
        finish_cancelled_rows(0);
        return;
    }
    if (current(generation))
        update_progress();
}

void MesBatchRunner::finish_job() {
    if (!running_)
        return;
    retry_timer_->stop();
    ready_.clear();
    waiting_.clear();
    resolved_.clear();
    filter_inputs_.clear();
    pass_times_.clear();
    plan_ = {};
    filled_ = {};
    active_ = 0;
    running_ = false;
    // A direct connection may start a new batch before the next receiver runs.
    const BatchJobStats snapshot = stats_;
    emit finished(snapshot);
}

void MesBatchRunner::update_progress(const QString& status) {
    const int done = filtering_ ? route_count_ : stats_.succeeded + stats_.failed;
    const int total = filtering_ ? static_cast<int>(filter_inputs_.size()) : stats_.total;
    const qint64 now = clock_.elapsed();
    if (status.isEmpty() && done < total && now - last_progress_ms_ < kProgressIntervalMs)
        return;
    last_progress_ms_ = now;
    QString message = status;
    if (message.isEmpty()) {
        message = (filtering_ ? QStringLiteral("途程筛选 %1/%2") : QStringLiteral("已完成 %1/%2"))
                      .arg(done).arg(total);
    }
    emit progressChanged(done, total, message);
}
