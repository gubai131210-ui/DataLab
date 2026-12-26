#include "test_offline_mes.h"
#include "../mes/route_filter.h"

#include "../mes/batch_cross_station_runner.h"
#include "../mes/cross_station_runner.h"
#include "../mes/cross_station_result_builder.h"
#include "../mes/mes_api_service.h"
#include "../mes/mes_batch_runner.h"
#include "../mes/preset_repository.h"

#include <QEventLoop>
#include <QFile>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <optional>

namespace {

bool wait_finished(QSignalSpy& spy, int timeout_ms) {
    return spy.count() > 0 || spy.wait(timeout_ms);
}

QStringList make_sns(int count) {
    QStringList sns;
    for (int index = 0; index < count; ++index) {
        sns.append(QStringLiteral("SN%1").arg(index, 4, 10, QLatin1Char('0')));
    }
    return sns;
}

// Ten tasks over three stations, the shape that used to trigger repeated route lookups.
QVector<CrossStationTask> make_tasks() {
    QVector<CrossStationTask> tasks;
    const QStringList groups{QStringLiteral("G1"), QStringLiteral("G1"), QStringLiteral("G1"),
                             QStringLiteral("G1"), QStringLiteral("G2"), QStringLiteral("G2"),
                             QStringLiteral("G2"), QStringLiteral("G3"), QStringLiteral("G3"),
                             QStringLiteral("G3")};
    for (int index = 0; index < groups.size(); ++index) {
        tasks.append({QStringLiteral("L1"), groups.at(index), QStringLiteral("T%1").arg(index),
                      QStringLiteral("S%1").arg(index)});
    }
    return tasks;
}

QString expected_pass_time(const QString& wip_group) {
    if (wip_group == QLatin1String("G1")) {
        return QStringLiteral("2026/09/01 10:00:00");
    }
    if (wip_group == QLatin1String("G2")) {
        return QStringLiteral("2026/09/01 11:00:00");
    }
    return QStringLiteral("2026/09/01 12:00:00");
}

}  // namespace

void OfflineMesTest::initTestCase() {
    QVERIFY(server_.listen(QHostAddress::LocalHost, 0));
    config_.server_ip = QStringLiteral("127.0.0.1");
    config_.token_id.clear();
    config_.secret_key.clear();
    config_.use_virtual_ip = false;
    config_.port = server_.serverPort();
}

void OfflineMesTest::init() {
    server_.reset();
    server_.latency_ms = 20;
    server_.behavior = mock_mes_behavior();
}

OfflineMesTest::SingleQueryOutcome OfflineMesTest::run_single_get_sn_info(
    const MockMesReply& reply, int timeout_ms) {
    server_.behavior = [reply](const QString&, const QString&) { return reply; };
    MesConfig config = config_;
    config.timeout_ms = timeout_ms;
    MesApiService service(config);
    MesBatchRunner runner(&service);
    SingleQueryOutcome outcome;
    connect(&runner, &MesBatchRunner::taskCompleted, this,
            [&outcome](int, const BatchRow& row) {
                outcome.error_shown = row.values.value(row.values.size() - 1);
            });
    QSignalSpy finished(&runner, &MesBatchRunner::finished);
    BatchJobConfig job;
    job.api_name = QStringLiteral("GetSnInfo");
    job.tasks = expand_sn_batch_tasks({QStringLiteral("SN0001")});
    runner.start(job);
    outcome.finished = wait_finished(finished, 20000);
    outcome.requests_seen = server_.total;
    return outcome;
}

void OfflineMesTest::dropped_connection_is_reported_and_retried() {
    MockMesReply reply;
    reply.mode = MockMesReply::Mode::CloseSocket;
    const SingleQueryOutcome outcome = run_single_get_sn_info(reply, 30000);
    QVERIFY(outcome.finished);
    // First attempt plus max_retries (2). Qt may add its own transparent resend.
    QVERIFY2(outcome.requests_seen >= 3, qPrintable(QString::number(outcome.requests_seen)));
    QVERIFY2(outcome.error_shown.contains(QStringLiteral("网络错误")),
             qPrintable(outcome.error_shown));
}

void OfflineMesTest::timeout_is_reported_and_retried() {
    MockMesReply reply;
    reply.mode = MockMesReply::Mode::NeverRespond;
    const SingleQueryOutcome outcome = run_single_get_sn_info(reply, 300);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.requests_seen, 3);
    QVERIFY2(outcome.error_shown.contains(QStringLiteral("请求超时")),
             qPrintable(outcome.error_shown));
}

void OfflineMesTest::timeout_after_headers_is_retried() {
    MockMesReply reply;
    reply.body = mock_mes_ok(QStringLiteral("unused"));
    reply.mode = MockMesReply::Mode::HeadersOnly;
    const SingleQueryOutcome outcome = run_single_get_sn_info(reply, 300);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.requests_seen, 3);
    QVERIFY2(outcome.error_shown.contains(QStringLiteral("请求超时")),
             qPrintable(outcome.error_shown));
}

void OfflineMesTest::refused_connection_is_flagged_as_network_error() {
    QTcpServer placeholder;
    QVERIFY(placeholder.listen(QHostAddress::LocalHost, 0));
    MesConfig config = config_;
    config.port = placeholder.serverPort();
    placeholder.close();

    MesApiService service(config);
    ApiResult received;
    bool done = false;
    QEventLoop loop;
    service.get_sn_info(QStringLiteral("SN0001"), [&](const ApiResult& result) {
        received = result;
        done = true;
        loop.quit();
    });
    QTimer::singleShot(20000, &loop, &QEventLoop::quit);
    loop.exec();

    QVERIFY(done);
    QVERIFY(!received.result);
    QVERIFY(received.network_error);
    QCOMPARE(received.http_status, 0);
    QVERIFY2(received.fail_description.startsWith(QStringLiteral("网络错误")),
             qPrintable(received.fail_description));
}

void OfflineMesTest::http_500_is_retried_and_shows_status() {
    MockMesReply reply;
    reply.status = 500;
    const SingleQueryOutcome outcome = run_single_get_sn_info(reply, 30000);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.requests_seen, 3);
    QVERIFY2(outcome.error_shown.contains(QStringLiteral("HTTP 500")),
             qPrintable(outcome.error_shown));
}

void OfflineMesTest::business_failure_is_not_retried() {
    // The wording contains "连接", which the old text-matching rule mistook for a network fault.
    MockMesReply reply;
    reply.body = mock_mes_fail(QStringLiteral("FAIL:序号未连接工单"));
    const SingleQueryOutcome outcome = run_single_get_sn_info(reply, 30000);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.requests_seen, 1);
    QVERIFY2(outcome.error_shown.contains(QStringLiteral("序号未连接工单")),
             qPrintable(outcome.error_shown));
}

void OfflineMesTest::batch_cross_asks_route_once_per_sn() {
    const QStringList sns = make_sns(5);
    const QVector<CrossStationTask> tasks = make_tasks();
    MesApiService service(config_);
    BatchCrossStationRunner runner(&service);
    QHash<int, CrossStationResultRow> final_rows;
    connect(&runner, &BatchCrossStationRunner::rowUpdated, this,
            [&final_rows](int index, const CrossStationResultRow& row) {
                if (row.filled) {
                    final_rows.insert(index, row);
                }
            });
    QSignalSpy finished(&runner, &BatchCrossStationRunner::finished);
    BatchCrossStationJobConfig job;
    job.input_sns = sns;
    job.tasks = tasks;
    runner.start(job);
    QVERIFY(wait_finished(finished, 60000));

    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), sns.size());
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), sns.size() * tasks.size());
    QCOMPARE(server_.duplicates(), 0);
    QCOMPARE(final_rows.size(), sns.size() * tasks.size());
    for (auto it = final_rows.cbegin(); it != final_rows.cend(); ++it) {
        QCOMPARE(it.value().status, CrossStationRowStatus::Succeeded);
        QCOMPARE(it.value().route_pass_time, expected_pass_time(it.value().task.wip_group));
        QCOMPARE(it.value().test_value, QStringLiteral("1.5"));
    }
}

void OfflineMesTest::batch_cross_queries_multiple_sns_concurrently() {
    server_.hold_replies();
    MesApiService service(config_);
    BatchCrossStationRunner runner(&service);
    BatchCrossStationJobConfig config;
    config.input_sns = {QStringLiteral("SN_A"), QStringLiteral("SN_B"), QStringLiteral("SN_C")};
    config.tasks = {make_tasks().front()};
    config.max_concurrency = 3;
    QSignalSpy finished(&runner, &BatchCrossStationRunner::finished);
    QSignalSpy rows(&runner, &BatchCrossStationRunner::rowUpdated);
    runner.start(config);
    QTRY_COMPARE_WITH_TIMEOUT(server_.in_flight, 3, 5000);
    server_.release_replies();
    QVERIFY(wait_finished(finished, 5000));
    QCOMPARE(server_.peak, 3);
    const auto stats = qvariant_cast<CrossStationJobStats>(finished.first().front());
    QCOMPARE(stats.succeeded, 3);
    QSet<int> completed;
    for (const auto& signal : rows) {
        const auto row = qvariant_cast<CrossStationResultRow>(signal.at(1));
        if (row.filled) {
            const int index = signal.front().toInt();
            QCOMPARE(row.input_sn, config.input_sns.at(index));
            completed.insert(index);
        }
    }
    QCOMPARE(completed.size(), 3);
}

void OfflineMesTest::batch_cross_fallback_has_no_duplicate_requests() {
    // T8 only has data on a linked SN; T9 only on the second linked SN.
    server_.behavior = mock_mes_behavior([](const QString& sn, const QString& item) {
        if (item == QLatin1String("T8")) {
            return sn.startsWith(QLatin1String("SN"));
        }
        if (item == QLatin1String("T9")) {
            return !sn.startsWith(QLatin1String("INT-FB-"));
        }
        return false;
    });
    const QStringList sns = make_sns(5);
    const QVector<CrossStationTask> tasks = make_tasks();
    MesApiService service(config_);
    BatchCrossStationRunner runner(&service);
    QHash<int, CrossStationResultRow> final_rows;
    connect(&runner, &BatchCrossStationRunner::rowUpdated, this,
            [&final_rows](int index, const CrossStationResultRow& row) {
                if (row.filled) {
                    final_rows.insert(index, row);
                }
            });
    QSignalSpy finished(&runner, &BatchCrossStationRunner::finished);
    BatchCrossStationJobConfig job;
    job.input_sns = sns;
    job.tasks = tasks;
    runner.start(job);
    QVERIFY(wait_finished(finished, 60000));

    QCOMPARE(server_.duplicates(), 0);
    QCOMPARE(server_.count("QUERY_FLEXIBLE_LINK"), sns.size());
    QCOMPARE(server_.count("GET_SN_INFO"), sns.size() * 2);
    QCOMPARE(final_rows.size(), sns.size() * tasks.size());
    int via_flex = 0;
    for (auto it = final_rows.cbegin(); it != final_rows.cend(); ++it) {
        QCOMPARE(it.value().status, CrossStationRowStatus::Succeeded);
        QVERIFY(!it.value().route_pass_time.isEmpty());
        if (it.value().query_path == CrossStationQueryPath::FlexibleLink) {
            ++via_flex;
        }
    }
    QCOMPARE(via_flex, sns.size() * 2);
}

void OfflineMesTest::route_lookup_survives_one_dropped_connection() {
    const auto dropped = std::make_shared<int>(0);
    const MockMesServer::Behavior normal = mock_mes_behavior();
    server_.behavior = [dropped, normal](const QString& type, const QString& routing) {
        if (type == QLatin1String("GET_SN_ROUTE_INFO") && *dropped == 0) {
            ++*dropped;
            MockMesReply reply;
            reply.mode = MockMesReply::Mode::CloseSocket;
            return reply;
        }
        return normal(type, routing);
    };
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    QHash<int, CrossStationResultRow> final_rows;
    connect(&runner, &CrossStationRunner::rowUpdated, this,
            [&final_rows](int index, const CrossStationResultRow& row) {
                if (row.filled) {
                    final_rows.insert(index, row);
                }
            });
    QSignalSpy finished(&runner, &CrossStationRunner::finished);
    CrossStationJobConfig job;
    job.input_sn = QStringLiteral("SN0001");
    job.tasks = make_tasks().mid(0, 5);
    runner.start(job);
    QVERIFY(wait_finished(finished, 30000));

    QCOMPARE(*dropped, 1);
    QCOMPARE(final_rows.size(), 5);
    for (auto it = final_rows.cbegin(); it != final_rows.cend(); ++it) {
        QCOMPARE(it.value().route_pass_time, expected_pass_time(it.value().task.wip_group));
    }
}

void OfflineMesTest::runners_given_one_service_do_not_cancel_each_other() {
    server_.latency_ms = 100;
    MesApiService service(config_);
    MesBatchRunner batch(&service);
    CrossStationRunner cross(&service);
    QSignalSpy batch_finished(&batch, &MesBatchRunner::finished);
    QSignalSpy cross_finished(&cross, &CrossStationRunner::finished);

    BatchJobConfig job;
    job.api_name = QStringLiteral("GetSnInfo");
    job.tasks = expand_sn_batch_tasks(make_sns(20));
    batch.start(job);
    QTest::qWait(150);
    QVERIFY(batch.is_running());

    CrossStationJobConfig cross_job;
    cross_job.input_sn = QStringLiteral("SN9999");
    cross_job.tasks = make_tasks().mid(0, 2);
    cross.start(cross_job);

    QVERIFY(wait_finished(cross_finished, 20000));
    QVERIFY(wait_finished(batch_finished, 20000));
    const BatchJobStats stats = batch_finished.first().first().value<BatchJobStats>();
    QCOMPARE(stats.total, 20);
    QCOMPARE(stats.succeeded, 20);
}

void OfflineMesTest::stop_then_restart_finishes() {
    server_.latency_ms = 100;
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = QStringLiteral("GetSnInfo");
    job.tasks = expand_sn_batch_tasks(make_sns(20));
    runner.start(job);
    QTest::qWait(150);
    runner.request_stop();
    QVERIFY(!runner.is_running());

    QSignalSpy finished(&runner, &MesBatchRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(finished, 20000));
    const BatchJobStats stats = finished.first().first().value<BatchJobStats>();
    QCOMPARE(stats.succeeded, 20);
}

void OfflineMesTest::retry_timer_of_stopped_job_leaves_next_job_alone() {
    // Job 1 fails with HTTP 500, which arms the one-second retry timer.
    server_.behavior = [](const QString&, const QString&) {
        MockMesReply reply;
        reply.status = 500;
        return reply;
    };
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = QStringLiteral("GetSnInfo");
    job.tasks = expand_sn_batch_tasks({QStringLiteral("SN0000")});
    runner.start(job);
    QTRY_COMPARE_WITH_TIMEOUT(server_.total, 1, 5000);
    QTest::qWait(150);
    runner.request_stop();
    QVERIFY(!runner.is_running());

    // Job 2 is still running when that timer fires: one request at a time, 400 ms each.
    server_.reset();
    server_.latency_ms = 400;
    server_.behavior = mock_mes_behavior();
    QSignalSpy finished(&runner, &MesBatchRunner::finished);
    job.tasks = expand_sn_batch_tasks(make_sns(5));
    job.max_concurrency = 1;
    runner.start(job);
    QVERIFY(wait_finished(finished, 20000));
    // Let a stray request from the old timer reach the server before counting.
    QTest::qWait(600);

    QCOMPARE(finished.count(), 1);
    const BatchJobStats stats = finished.first().first().value<BatchJobStats>();
    QCOMPARE(stats.total, 5);
    QCOMPARE(stats.succeeded, 5);
    QCOMPARE(server_.total, 5);
    QCOMPARE(server_.duplicates(), 0);
    QCOMPARE(server_.peak, 1);
}

void OfflineMesTest::zero_concurrency_still_finishes() {
    MesApiService service(config_);
    MesBatchRunner batch(&service);
    QSignalSpy batch_finished(&batch, &MesBatchRunner::finished);
    BatchJobConfig job;
    job.api_name = QStringLiteral("GetSnInfo");
    job.tasks = expand_sn_batch_tasks(make_sns(3));
    job.max_concurrency = 0;
    batch.start(job);
    QVERIFY(wait_finished(batch_finished, 20000));
    QCOMPARE(batch_finished.first().first().value<BatchJobStats>().succeeded, 3);

    CrossStationRunner cross(&service);
    QSignalSpy cross_finished(&cross, &CrossStationRunner::finished);
    CrossStationJobConfig cross_job;
    cross_job.input_sn = QStringLiteral("SN0001");
    cross_job.tasks = make_tasks().mid(0, 3);
    cross_job.max_concurrency = 0;
    cross.start(cross_job);
    QVERIFY(wait_finished(cross_finished, 20000));
    QCOMPARE(cross_finished.first().first().value<CrossStationJobStats>().succeeded, 3);
}

void OfflineMesTest::preset_repository_releases_its_connection() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QStringList before = QSqlDatabase::connectionNames();
    const QString db_path = dir.filePath(QStringLiteral("presets.db"));
    {
        PresetRepository repository;
        QString error;
        QVERIFY2(repository.open_at(db_path, &error), qPrintable(error));
        QCOMPARE(QSqlDatabase::connectionNames().size(), before.size() + 1);

        // A directory cannot be opened as a database file.
        QVERIFY(!repository.open_at(dir.path(), &error));
        QVERIFY(!repository.is_open());
        QCOMPARE(QSqlDatabase::connectionNames(), before);

        QVERIFY2(repository.open_at(db_path, &error), qPrintable(error));
    }
    QCOMPARE(QSqlDatabase::connectionNames(), before);
    // Windows refuses to delete a file that still has an open handle.
    QVERIFY(QFile::remove(db_path));
}

void OfflineMesTest::pool_reuses_connections_and_honours_new_limit() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    for (int limit : {1, 10, 5000}) {
        server_.reset();
        server_.hold_replies();
        job.max_concurrency = limit;
        job.tasks = expand_sn_batch_tasks(make_sns(limit == 1 ? 2 : 40));
        QSignalSpy done(&runner, &MesBatchRunner::finished);
        runner.start(job);
        QTRY_COMPARE_WITH_TIMEOUT(server_.in_flight, qMin(limit, kMesMaxConcurrency), 5000);
        server_.release_replies();
        QVERIFY(wait_finished(done, 10000));
        QCOMPARE(done.count(), 1);
        QCOMPARE(server_.peak, qMin(limit, kMesMaxConcurrency));
        QVERIFY(server_.connections <= qMin(limit, kMesMaxConcurrency));
        QCOMPARE(server_.total, job.tasks.size());
        QCOMPARE(qvariant_cast<BatchJobStats>(done.first().front()).succeeded, job.tasks.size());
    }
}

void OfflineMesTest::retry_wait_allows_unrelated_reads() {
    QStringList requests;
    server_.behavior = [&requests, normal = mock_mes_behavior()](const QString& type,
                                                                const QString& routing) {
        requests << routing;
        if (requests.size() == 1)
            return MockMesReply{503, mock_mes_fail("busy")};
        return normal(type, routing);
    };
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    job.max_concurrency = 1;
    job.tasks = expand_sn_batch_tasks({"A", "B", "C"});
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 8000));
    QCOMPARE(requests, QStringList({"A}", "B}", "C}", "A}"}));
    QCOMPARE(server_.peak, 1);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.first().front()).succeeded, 3);
}

void OfflineMesTest::identical_reads_preserve_row_order_and_times() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "TimeRangeTestValueQuery";
    job.tasks = {{0, "A", {"T", "X"}, "09:00"}, {1, "B", {"T", "X"}, "10:00"},
                 {2, "A", {"T", "X"}, "11:00"}, {3, "A", {"t", "X"}, "12:00"},
                 {4, "a", {"T", "X"}, "13:00"}, {5, "A", {"T", "x"}, "14:00"}};
    QVector<BatchRow> rows(job.tasks.size());
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&rows](int i, const BatchRow& row) {
        QVERIFY(i >= 0 && i < rows.size());
        QVERIFY(!rows.at(i).filled);
        rows[i] = row;
    });
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QCOMPARE(server_.total, 5);
    QCOMPARE(server_.duplicates(), 0);
    for (int i = 0; i < rows.size(); ++i) {
        QVERIFY(rows.at(i).filled);
        QCOMPARE(rows.at(i).values[0], job.tasks[i].input_sn);
        QCOMPARE(rows.at(i).values[1], job.tasks[i].route_pass_time);
        QCOMPARE(rows.at(i).values[3], QStringLiteral("1.5"));
    }
    QCOMPARE(qvariant_cast<BatchJobStats>(done.first().front()).succeeded, rows.size());
}

void OfflineMesTest::reentrant_stop_and_restart_do_not_mix_rows() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    job.tasks = expand_sn_batch_tasks({"A", "B", "C", "D"});
    job.max_concurrency = 1;
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    QStringList delivered;
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int, const BatchRow& row) {
        delivered << row.values.front();
        if (delivered.size() == 1)
            runner.request_stop();
    });
    QStringList second_receiver;
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int, const BatchRow& row) {
        second_receiver << row.values.front();
        QCOMPARE(done.size(), row.values.front() == "NEXT" ? 1 : 0);
    });
    connect(&runner, &MesBatchRunner::finished, this, [&](const BatchJobStats&) {
        if (done.size() == 1) {
            job.tasks = expand_sn_batch_tasks({"NEXT"});
            runner.start(job);
        }
    });
    runner.start(job);
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 5000);
    QCOMPARE(delivered, QStringList({"A", "B", "C", "D", "NEXT"}));
    QCOMPARE(second_receiver, delivered);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.at(0).front()).succeeded, 1);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.at(0).front()).failed, 3);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.at(1).front()).succeeded, 1);
    QCOMPARE(server_.total, 2);
    QVERIFY(!runner.is_running());
}

void OfflineMesTest::ambiguous_route_resolution_data() {
    QTest::addColumn<QString>("mode");
    for (const auto& mode : {"link_error", "alias_error", "alias_invalid", "broken_group", "no_record"})
        QTest::newRow(mode) << QString::fromLatin1(mode);
}

void OfflineMesTest::ambiguous_route_resolution() {
    QFETCH(QString, mode);
    server_.behavior = [mode, normal = mock_mes_behavior()](const QString& type, const QString& key) {
        if (type == "GET_SN_ROUTE_INFO") {
            if (mode == "broken_group" && key.startsWith("SN0"))
                return MockMesReply{200, mock_mes_ok("G1;bad}G2;2026/09/01 11:00:00}")};
            if (!key.startsWith("INT-FB-"))
                return MockMesReply{200, mock_mes_ok("G2;2026/09/01 11:00:00}")};
        }
        if (type == "QUERY_FLEXIBLE_LINK") {
            if (mode == "link_error")
                return MockMesReply{503, mock_mes_fail("busy")};
            if (mode == "no_record")
                return MockMesReply{200, mock_mes_ok(QJsonObject{{"FlexSNinfo", QJsonArray{}}})};
        }
        if (type == "GET_SN_INFO" && key.startsWith("FA-")) {
            if (mode == "alias_error")
                return MockMesReply{503, mock_mes_fail("busy")};
            if (mode == "alias_invalid")
                return MockMesReply{200, mock_mes_ok(QJsonObject{})};
        }
        return normal(type, key);
    };
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "SN0";
    job.tasks = {make_tasks().at(0), make_tasks().at(1)};
    job.max_retries = 0;
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    QSignalSpy rows(&runner, &CrossStationRunner::rowUpdated);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    int filled = 0;
    for (const auto& event : rows) {
        const auto row = qvariant_cast<CrossStationResultRow>(event.at(1));
        if (!row.filled)
            continue;
        ++filled;
        QCOMPARE(row.used_sn, QStringLiteral("SN0"));
        QCOMPARE(row.test_value, QStringLiteral("1.5"));
        QVERIFY(row.route_pass_time.isEmpty());
        QCOMPARE(row.error_message.isEmpty(), mode == "no_record");
        QCOMPARE(row.status, mode == "no_record" ? CrossStationRowStatus::Succeeded
                                                : CrossStationRowStatus::Failed);
    }
    QCOMPARE(filled, 2);
    QCOMPARE(server_.count("QUERY_FLEXIBLE_LINK"), mode == "broken_group" ? 0 : 1);
    QCOMPARE(server_.count("GET_SN_INFO"), mode.startsWith("alias") ? 1 : 0);
}

void OfflineMesTest::stopping_during_route_lookup_preserves_the_measurement() {
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "MEASURED";
    job.tasks = {make_tasks().first()};
    CrossStationResultRow saved;
    connect(&runner, &CrossStationRunner::rowUpdated, this, [&](int, const CrossStationResultRow& row) {
        if (row.filled)
            saved = row;
        else if (!row.test_value.isEmpty())
            runner.request_stop();
    });
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QVERIFY(qvariant_cast<CrossStationJobStats>(done.at(0).first()).stopped);
    QVERIFY(saved.filled && saved.cancelled);
    QCOMPARE(saved.test_value, QStringLiteral("1.5"));
    QCOMPARE(saved.used_sn, job.input_sn);
    QVERIFY(saved.route_pass_time.isEmpty());
    QVERIFY(!saved.error_message.isEmpty());
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 0);
}

void OfflineMesTest::large_cross_stop_waits_for_both_workers_and_restarts_cleanly() {
    MesApiService service(config_);
    BatchCrossStationRunner runner(&service);
    BatchCrossStationJobConfig job;
    job.input_sns = {"A", "B", "C"};
    job.max_concurrency = 2;
    job.tasks = QVector<CrossStationTask>(6000, make_tasks().first());
    int rows = 0;
    int missing_at_finish = -1;
    QBitArray visited(12000);
    int invalid = 0;
    connect(&runner, &BatchCrossStationRunner::rowUpdated, this, [&](int i, const CrossStationResultRow& row) {
        if (!row.cancelled)
            return;
        if (i < 0 || i >= visited.size() || visited.testBit(i)
            || row.input_sn != job.input_sns.value(i / 6000) || row.task_index != i % 6000) {
            ++invalid;
            return;
        }
        visited.setBit(i);
        ++rows;
    });
    connect(&runner, &BatchCrossStationRunner::finished, this, [&] {
        missing_at_finish = visited.count(false);
    });
    QSignalSpy done(&runner, &BatchCrossStationRunner::finished);
    runner.start(job);
    runner.request_stop();
    QVERIFY(runner.is_running());
    QVERIFY(rows < visited.size());
    QVERIFY(wait_finished(done, 10000));
    QCOMPARE(invalid, 0);
    QCOMPARE(missing_at_finish, 0);
    QCOMPARE(rows, visited.size());
    QCOMPARE(done.size(), 1);
    QVERIFY(qvariant_cast<CrossStationJobStats>(done.at(0).first()).stopped);
    job.input_sns = {"new"};
    job.tasks = {make_tasks().first()};
    runner.start(job);
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 5000);
    const auto stats = qvariant_cast<CrossStationJobStats>(done.last().first());
    QVERIFY(!stats.stopped);
    QCOMPARE(stats.succeeded, 1);
    QCOMPARE(invalid, 0);
}

void OfflineMesTest::oversized_and_malformed_success_are_not_retried() {
    MesConfig config = config_;
    config.batch_response_limit = 256;
    MesApiService service(config);
    MesBatchRunner runner(&service);
    server_.behavior = [](const QString&, const QString& key) {
        if (key.startsWith("BIG"))
            return MockMesReply{200, mock_mes_ok(QString(65536, 'X'))};
        return MockMesReply{200, mock_mes_ok(QJsonObject{})};
    };
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    job.tasks = expand_sn_batch_tasks({"BIG", "MISSING"});
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    QSignalSpy rows(&runner, &MesBatchRunner::taskCompleted);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QCOMPARE(server_.total, 2);
    QCOMPARE(rows.count(), 2);
    for (const auto& entry : rows) {
        const auto row = qvariant_cast<BatchRow>(entry.at(1));
        QVERIFY(is_failed_batch_row(row));
        QVERIFY(row.values.back().contains(row.values.front() == "BIG"
            ? QStringLiteral("256") : QStringLiteral("缺少有效数据")));
    }
}

void OfflineMesTest::route_filter_tracks_missing_requests_and_preserves_duplicates() {
    server_.behavior = [normal = mock_mes_behavior()](const QString& type, const QString& key) {
        if (type == "GET_SN_ROUTE_INFO" && key.startsWith("BAD"))
            return MockMesReply{500, mock_mes_fail("unavailable")};
        return normal(type, key);
    };
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "TimeRangeTestValueQuery";
    job.route_filter_input_sns = {"A", "BAD", "A"};
    job.test_items = {{"Temp", "V"}};
    job.wip_group = "G1";
    job.route_start_time = parse_route_pass_time("2026/09/01 10:00:00");
    job.route_end_time = job.route_start_time;
    job.max_retries = 1;
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 6000));
    const auto stats = qvariant_cast<BatchJobStats>(done.first().front());
    QCOMPARE(stats.route_failures, 1);
    QCOMPARE(stats.succeeded, 2);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 3);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 1);
    QCOMPARE(runner.tasks().at(1).route_pass_time, QStringLiteral("2026/09/01 10:00:00"));
}

void OfflineMesTest::fallback_uses_only_the_measurement_source_time() {
    const auto normal = mock_mes_behavior([](const QString& sn, const QString&) {
        return !sn.startsWith("INT-FB-");
    });
    server_.behavior = [normal](const QString& type, const QString& key) {
        if (type != "GET_SN_ROUTE_INFO")
            return normal(type, key);
        if (key.startsWith("INT-FB-"))
            return MockMesReply{200, mock_mes_ok("G1;bad}G1;2026/09/01 12:11:00}G1;2026/09/01 11:00:00}")};
        return MockMesReply{200, mock_mes_ok("G1;2026/09/01 01:00:00}")};
    };
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "SN0";
    job.tasks = {make_tasks().front()};
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    QSignalSpy rows(&runner, &CrossStationRunner::rowUpdated);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    const auto row = qvariant_cast<CrossStationResultRow>(rows.last().at(1));
    QVERIFY(row.filled);
    QCOMPARE(row.used_sn, QStringLiteral("INT-FB-SN0"));
    QCOMPARE(row.route_pass_time, QStringLiteral("2026/09/01 12:11:00"));
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 1);
}

void OfflineMesTest::large_invalid_cross_job_is_iterative() {
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "SN";
    job.tasks.resize(50000);
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QCOMPARE(done.count(), 1);
    QCOMPARE(qvariant_cast<CrossStationJobStats>(done.first().front()).failed, 50000);
    QCOMPARE(server_.total, 0);
}

void OfflineMesTest::filtered_restart_does_not_dispatch_old_queries() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "TimeRangeTestValueQuery";
    job.route_filter_input_sns = {"A"};
    job.test_items = {{"item", "spec"}};
    job.wip_group = "G1";
    job.route_start_time = parse_route_pass_time("2026/09/01 10:00:00");
    job.route_end_time = job.route_start_time;
    connect(&runner, &MesBatchRunner::routeFilterCompleted, this, [&] {
        runner.request_stop();
        BatchJobConfig next;
        next.api_name = "GetSnInfo";
        next.tasks = expand_sn_batch_tasks({"next"});
        runner.start(next);
    });
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    runner.start(job);
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 5000);
    QCOMPARE(server_.total, 2);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 0);
    QCOMPARE(runner.tasks().first().input_sn, QStringLiteral("next"));
}

void OfflineMesTest::chunked_limit_rejects_only_the_oversized_row() {
    auto config = config_;
    config.batch_response_limit = 512;
    MesApiService service(config);
    MesBatchRunner runner(&service);
    server_.behavior = [](const QString&, const QString& key) {
        const auto body = mock_mes_ok(QJsonObject{{"SN", key.startsWith("long")
            ? QString(100000, QChar('x')) : QStringLiteral("OK")}});
        return MockMesReply{200, body, MockMesReply::Mode::Chunked};
    };
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    job.tasks = expand_sn_batch_tasks({"long", "short"});
    job.max_concurrency = 1;
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    QSignalSpy rows(&runner, &MesBatchRunner::taskCompleted);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QCOMPARE(server_.total, 2);
    QCOMPARE(rows.count(), 2);
    const auto bad = qvariant_cast<BatchRow>(rows[0][1]);
    QVERIFY(is_failed_batch_row(bad));
    QVERIFY(bad.values.back().contains(QStringLiteral("512")));
    QCOMPARE(qvariant_cast<BatchRow>(rows[1][1]).values.at(1), QStringLiteral("OK"));
}

void OfflineMesTest::cross_stop_from_first_receiver_preserves_second_receivers_snapshot() {
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "first";
    job.tasks = make_tasks();
    bool restarted = false;
    bool snapshot_intact = false;
    connect(&runner, &CrossStationRunner::rowUpdated, this, [&](int, const CrossStationResultRow& row) {
        if (restarted || row.filled)
            return;
        restarted = true;
        runner.request_stop();
        job.input_sn = "second";
        job.tasks.resize(1);
        runner.start(job);
    });
    connect(&runner, &CrossStationRunner::rowUpdated, this, [&](int, const CrossStationResultRow& row) {
        if (row.input_sn == "first" && !row.filled)
            snapshot_intact = row.status == CrossStationRowStatus::Querying;
    });
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    runner.start(job);
    QTRY_COMPARE_WITH_TIMEOUT(done.count(), 2, 5000);
    QVERIFY(snapshot_intact);
    QCOMPARE(qvariant_cast<CrossStationJobStats>(done.at(1).at(0)).succeeded, 1);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 1);
}

void OfflineMesTest::cross_link_communication_failure_never_switches_measurement_source() {
    for (const auto& broken : {QStringLiteral("direct"), QStringLiteral("resolve"),
                               QStringLiteral("linked"), QStringLiteral("malformed")}) {
        server_.reset();
        server_.behavior = [normal = mock_mes_behavior(), broken](const QString& type, const QString& key) {
            if (type == "TEST_VALUE_QUERY" && key.startsWith("SN0")) {
                if (broken == "direct")
                    return MockMesReply{503, mock_mes_fail("busy")};
                if (broken == "malformed")
                    return MockMesReply{200, mock_mes_ok("}2}0")};
                return MockMesReply{200, mock_mes_fail("FAIL:no value")};
            }
            if (type == "GET_SN_INFO" && key.startsWith("FA-") && broken == "resolve")
                return MockMesReply{503, mock_mes_fail("busy")};
            if (type == "TEST_VALUE_QUERY" && key.startsWith("INT-FA-"))
                return MockMesReply{503, mock_mes_fail("busy")};
            if (type == "TEST_VALUE_QUERY" && key.startsWith("INT-FB-"))
                return MockMesReply{200, mock_mes_ok("9.99}10}1")};
            return normal(type, key);
        };
        MesApiService service(config_);
        CrossStationRunner runner(&service);
        CrossStationJobConfig job;
        job.input_sn = "SN0";
        job.tasks = {make_tasks().front()};
        job.max_retries = 0;
        QSignalSpy done(&runner, &CrossStationRunner::finished);
        QSignalSpy rows(&runner, &CrossStationRunner::rowUpdated);
        runner.start(job);
        QVERIFY(wait_finished(done, 5000));
        const auto row = qvariant_cast<CrossStationResultRow>(rows.last().at(1));
        QCOMPARE(row.status, CrossStationRowStatus::Failed);
        QVERIFY(row.test_value.isEmpty());
        QCOMPARE(server_.count("GET_SN_INFO"), broken == "resolve" || broken == "linked" ? 1 : 0);
        QCOMPARE(server_.count("TEST_VALUE_QUERY"), broken == "linked" ? 2 : 1);
    }
}

void OfflineMesTest::cross_transient_reads_retry_same_alias_only() {
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    int links = 0;
    int tests = 0;
    const auto normal = mock_mes_behavior();
    server_.behavior = [&](const QString& type, const QString& key) {
        if (type == "TEST_VALUE_QUERY" && key.startsWith("SN0"))
            return MockMesReply{200, mock_mes_fail("FAIL:no data")};
        if (type == "QUERY_FLEXIBLE_LINK" && ++links == 1)
            return MockMesReply{503, mock_mes_fail("busy")};
        if (type == "TEST_VALUE_QUERY" && key.startsWith("INT-FA-") && ++tests == 1)
            return MockMesReply{503, mock_mes_fail("busy")};
        return normal(type, key);
    };
    CrossStationJobConfig job;
    job.input_sn = "SN0";
    job.tasks = {make_tasks().front()};
    job.max_retries = 1;
    job.max_concurrency = 1;
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    QSignalSpy rows(&runner, &CrossStationRunner::rowUpdated);
    runner.start(job);
    QVERIFY(wait_finished(done, 7500));
    const auto row = qvariant_cast<CrossStationResultRow>(rows.last().at(1));
    QCOMPARE(row.status, CrossStationRowStatus::Succeeded);
    QCOMPARE(row.used_sn, QStringLiteral("INT-FA-SN0"));
    QCOMPARE(links, 2);
    QCOMPARE(tests, 2);
    QCOMPARE(server_.peak, 1);
    QCOMPARE(server_.count("GET_SN_INFO"), 1);
}

void OfflineMesTest::response_budget_stops_batch_and_resets_for_next_generation() {
    auto config = config_;
    const auto body = mock_mes_ok(QJsonObject{{"SN", "OK"}});
    config.batch_payload_limit = body.size();
    server_.behavior = [body](const QString&, const QString&) {
        return MockMesReply{200, body};
    };
    MesApiService service(config);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    job.tasks = expand_sn_batch_tasks(make_sns(100));
    job.max_concurrency = 1;
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    QSignalSpy rows(&runner, &MesBatchRunner::taskCompleted);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    const auto stats = qvariant_cast<BatchJobStats>(done.takeFirst().first());
    QCOMPARE(stats.succeeded, 1);
    QCOMPARE(stats.failed, 99);
    QVERIFY(!stats.error.isEmpty());
    QCOMPARE(rows.count(), 100);
    QCOMPARE(server_.total, 2);
    job.tasks.resize(1);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    const auto next = qvariant_cast<BatchJobStats>(done.first().first());
    QVERIFY(next.error.isEmpty());
    QCOMPARE(next.succeeded, 1);
}

void OfflineMesTest::route_cache_exhaustion_keeps_the_measurement() {
    QSet<QString> groups;
    QString text;
    for (int group = 0; group < 5000; ++group) {
        const auto name = QStringLiteral("G%1").arg(group);
        groups.insert(name);
        text += name + QStringLiteral(";2026/09/01 10:00:00}");
    }
    const auto limited = latest_route_pass_times(text, groups, 1024);
    QVERIFY(limited.estimated_bytes > 1024);
    QVERIFY(limited.routes.size() < 4);
    const auto same = latest_route_pass_times(mock_mes_route_text(), {"G1"}, 4096);
    const auto twice = latest_route_pass_times(mock_mes_route_text() + mock_mes_route_text(),
                                                {"G1"}, same.estimated_bytes);
    QCOMPARE(twice.estimated_bytes, same.estimated_bytes);
    QCOMPARE(twice.routes.value("G1").pass_time_text, expected_pass_time("G1"));

    auto config = config_;
    config.batch_payload_limit = mock_mes_ok("1.5}2.0}1.0").size() + same.estimated_bytes - 1;
    MesApiService service(config);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "MEASURED";
    job.tasks = {make_tasks().first()};
    QSignalSpy rows(&runner, &CrossStationRunner::rowUpdated);
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    const auto stats = qvariant_cast<CrossStationJobStats>(done.first().first());
    QVERIFY(stats.stopped && !stats.error.isEmpty());
    QVERIFY(!rows.isEmpty());
    const auto row = qvariant_cast<CrossStationResultRow>(rows.last().at(1));
    QVERIFY(row.filled && row.cancelled);
    QCOMPARE(row.test_value, QStringLiteral("1.5"));
    QVERIFY(row.route_pass_time.isEmpty());
    QCOMPARE(server_.count("QUERY_FLEXIBLE_LINK"), 0);
}

void OfflineMesTest::shared_link_diagnostics_preserve_distinct_direct_failures() {
    const QString reason(2048, QLatin1Char('X'));
    server_.latency_ms = 0;
    server_.behavior = [reason](const QString& type, const QString& key) {
        return MockMesReply{200, mock_mes_fail(type == "TEST_VALUE_QUERY"
            ? QStringLiteral("FAIL:") + key.section('}', 2, 2) : reason)};
    };
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "SHARED";
    job.max_concurrency = 10;
    for (int i = 0; i < 1200; ++i)
        job.tasks.append({"L1", "G1", QStringLiteral("Name-%1").arg(i), "S1"});
    int filled = 0, errors = 0;
    QString first;
    connect(&runner, &CrossStationRunner::rowUpdated, this, [&](int i, const CrossStationResultRow& row) {
        if (!row.filled)
            return;
        if (++filled == 1)
            first = row.link_error;
        if (first.constData() != row.link_error.constData()
            || !row.error_message.contains(job.tasks.at(i).test_item)
            || !cross_station_row_values(row).last().contains(reason)
            || !cross_station_wide_task_values(&row).last().contains(reason))
            ++errors;
    });
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 20000));
    QCOMPARE(server_.count("QUERY_FLEXIBLE_LINK"), 1);
    QCOMPARE(filled, job.tasks.size());
    QCOMPARE(errors, 0);
}

void OfflineMesTest::mixed_link_failures_describe_only_existing_values() {
    server_.behavior = [](const QString& type, const QString& key) {
        if (type == "GET_SN_ROUTE_INFO")
            return MockMesReply{200, mock_mes_ok("G2;2026/09/01 11:00:00}")};
        if (type == "QUERY_FLEXIBLE_LINK")
            return MockMesReply{200, mock_mes_fail("FAIL:missing link")};
        return MockMesReply{200, key.section('}', 2, 2) == "T0"
            ? mock_mes_ok("1.5}2.0}1.0") : mock_mes_fail("FAIL:no data")};
    };
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "MIXED";
    job.tasks = {make_tasks().at(0), make_tasks().at(1)};
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    QSignalSpy rows(&runner, &CrossStationRunner::rowUpdated);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    int filled = 0;
    for (const auto& event : rows) {
        const auto row = qvariant_cast<CrossStationResultRow>(event.at(1));
        if (!row.filled)
            continue;
        ++filled;
        const auto detail = cross_station_row_values(row).last();
        QVERIFY(detail.contains("missing link"));
        QCOMPARE(detail.contains(QStringLiteral("已保留测量值")), row.task_index == 0);
    }
    QCOMPARE(filled, 2);
    QCOMPARE(server_.count("QUERY_FLEXIBLE_LINK"), 1);
}

void OfflineMesTest::response_budget_is_shared_by_all_cross_station_workers() {
    auto config = config_;
    const auto cost = latest_route_pass_times(mock_mes_route_text(), {"G1"}, 4096).estimated_bytes;
    config.batch_payload_limit = 2 * (cost + mock_mes_ok("1.5}2.0}1.0").size());
    MesApiService service(config);
    BatchCrossStationRunner runner(&service);
    BatchCrossStationJobConfig job;
    job.input_sns = make_sns(50);
    job.tasks = {make_tasks().front()};
    job.max_concurrency = 4;
    QSignalSpy done(&runner, &BatchCrossStationRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    const auto stats = qvariant_cast<CrossStationJobStats>(done.first().first());
    QVERIFY(!stats.error.isEmpty());
    QVERIFY(runner.was_stopped());
    QVERIFY(stats.succeeded <= 2);
    QVERIFY(server_.count("TEST_VALUE_QUERY") < 10);
    QTest::qWait(80);
    QCOMPARE(done.count(), 1);
    done.clear();
    job.input_sns = {"new"};
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QCOMPARE(qvariant_cast<CrossStationJobStats>(done.first().first()).succeeded, 1);
}

void OfflineMesTest::nested_event_loop_cannot_finish_before_duplicate_rows() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    job.max_concurrency = 2;
    job.tasks = expand_sn_batch_tasks({"A", "A", "B", "B"});
    QSet<int> rows;
    int delivered_at_end = 0;
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int i, const BatchRow&) {
        rows.insert(i);
        if (rows.size() == 1) {
            QEventLoop modal;
            QTimer::singleShot(200, &modal, &QEventLoop::quit);
            modal.exec();
        }
    });
    connect(&runner, &MesBatchRunner::finished, this, [&] { delivered_at_end = rows.size(); });
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QCOMPARE(server_.total, 2);
    QCOMPARE(delivered_at_end, 4);
    QCOMPARE(rows.size(), 4);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.first().first()).succeeded, 4);
}

void OfflineMesTest::failed_lookup_yields_between_duplicate_and_distinct_test_rows() {
    server_.behavior = [](const QString&, const QString&) {
        return MockMesReply{200, mock_mes_fail("unknown")};
    };
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "TestValueQuery";
    job.use_internal_sn_direct = false;
    for (int i = 0; i < 5003; ++i) {
        const auto item = i % 3 ? QStringLiteral("shared") : QString::number(i);
        job.tasks.append({i, "S", {item, item}, QString::number(i)});
    }
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    QSet<int> seen;
    int between = -1;
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int i, const BatchRow& row) {
        QVERIFY(i >= 0 && i < job.tasks.size() && !seen.contains(i));
        seen.insert(i);
        if (seen.size() == 1)
            QTimer::singleShot(0, &runner, [&] { between = seen.size(); });
        QVERIFY(row.filled && is_failed_batch_row(row) && !row.cancelled);
        QCOMPARE(row.values.value(1), job.tasks.at(i).route_pass_time);
        QCOMPARE(row.values.value(2), job.tasks.at(i).test_item.test_item);
    });
    runner.start(job);
    QVERIFY(wait_finished(done, 10000));
    QVERIFY(between > 0 && between < job.tasks.size());
    QCOMPARE(seen.size(), job.tasks.size());
    QCOMPARE(qvariant_cast<BatchJobStats>(done.first().first()).failed, seen.size());
    QCOMPARE(server_.total, 1);
}

void OfflineMesTest::shared_measurement_storage_survives_slice_boundaries() {
    const QString value(64 * 1024, QLatin1Char('7'));
    server_.behavior = [value](const QString&, const QString&) {
        return MockMesReply{200, mock_mes_ok(value + "}10}1")};
    };
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "TimeRangeTestValueQuery";
    for (int i = 0; i < 5003; ++i)
        job.tasks.append({i, "S", {"T", "T"}, QString::number(i)});
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    QVector<BatchRow> saved;
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int i, const BatchRow& row) {
        QCOMPARE(i, saved.size());
        saved.append(row);
    });
    runner.start(job);
    QVERIFY(wait_finished(done, 10000));
    QCOMPARE(saved.size(), job.tasks.size());
    QCOMPARE(server_.total, 1);
    const auto& first = saved.constFirst().values.at(3);
    QCOMPARE(first, value);
    for (int i = 0; i < saved.size(); ++i) {
        QCOMPARE(saved.at(i).values.at(1), QString::number(i));
        QVERIFY(saved.at(i).values.at(3).constData() == first.constData());
    }
}

void OfflineMesTest::stop_during_shared_reply_can_restart_without_stale_delivery() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "GetSnInfo";
    job.tasks = expand_sn_batch_tasks(QStringList(5003, "first"));
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    int read = 0, cancelled = 0, fresh = 0;
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int i, const BatchRow& row) {
        if (!done.isEmpty()) {
            QCOMPARE(i, 0);
            QCOMPARE(row.values.value(0), QStringLiteral("second"));
            ++fresh;
        } else if (row.cancelled) {
            ++cancelled;
        } else if (++read == 1) {
            QTimer::singleShot(0, &runner, &MesBatchRunner::request_stop);
        }
    });
    connect(&runner, &MesBatchRunner::finished, this, [&](const BatchJobStats& stats) {
        if (stats.stopped) {
            auto second = job;
            second.tasks = expand_sn_batch_tasks({"second"});
            runner.start(second);
        }
    });
    runner.start(job);
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 10000);
    QVERIFY(read > 0 && cancelled > 0);
    QCOMPARE(read + cancelled, job.tasks.size());
    QCOMPARE(qvariant_cast<BatchJobStats>(done.first().first()).succeeded, read);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.last().first()).succeeded, 1);
    QCOMPARE(fresh, 1);
    QCOMPARE(server_.total, 2);
}

void OfflineMesTest::route_transport_failure_never_substitutes_another_sn_time() {
    server_.behavior = [normal = mock_mes_behavior()](const QString& type, const QString& key) {
        if (type == "GET_SN_ROUTE_INFO" && key.startsWith("SN0"))
            return MockMesReply{503, mock_mes_fail("busy")};
        return normal(type, key);
    };
    MesApiService service(config_);
    CrossStationRunner runner(&service);
    CrossStationJobConfig job;
    job.input_sn = "SN0";
    job.tasks = {make_tasks().front(), make_tasks().last()};
    job.max_retries = 0;
    QSignalSpy done(&runner, &CrossStationRunner::finished);
    QSignalSpy rows(&runner, &CrossStationRunner::rowUpdated);
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    int filled = 0;
    for (const auto& entry : rows) {
        const auto row = qvariant_cast<CrossStationResultRow>(entry.at(1));
        if (!row.filled)
            continue;
        ++filled;
        QCOMPARE(row.used_sn, QStringLiteral("SN0"));
        QCOMPARE(row.test_value, QStringLiteral("1.5"));
        QVERIFY(row.route_pass_time.isEmpty());
        QVERIFY(!row.error_message.isEmpty());
        QCOMPARE(row.status, CrossStationRowStatus::Failed);
    }
    QCOMPARE(filled, 2);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 1);
    QCOMPARE(server_.count("QUERY_FLEXIBLE_LINK"), 0);
}

void OfflineMesTest::partial_retry_keeps_the_original_pass_time_snapshot() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "TestValueQuery";
    job.wip_group = "G1";
    job.reuse_route_times = true;
    job.tasks = expand_test_value_batch_tasks({"A", "B", "C"}, {{"V", "1"}});
    const QString original = QStringLiteral("2020/02/29 11:22:33");
    job.tasks[0].route_pass_time = original;
    job.tasks[1].route_checked = true;
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    QHash<int, QString> times;
    connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int i, const BatchRow& row) {
        times.insert(i, row.values.value(1));
    });
    runner.start(job);
    QVERIFY(wait_finished(done, 5000));
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 1);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 3);
    QCOMPARE(times.size(), 3);
    QCOMPARE(times.value(0), original);
    QVERIFY(times.value(1).isEmpty());
    QCOMPARE(times.value(2), expected_pass_time("G1"));
    QVERIFY(runner.tasks().at(2).route_checked);
}

void OfflineMesTest::route_parser_matches_qt_and_ignores_corrupt_entries() {
    const QStringList formats{"yyyy/MM/dd HH:mm:ss", "yyyy-MM-dd HH:mm:ss", "yyyy/MM/dd HH:mm"};
    for (int i = 0; i < 1000; ++i) {
        const QDateTime candidate(QDate(2023, 1, 1).addDays(i), QTime(i % 24, i % 60, (i * 3) % 60));
        for (const auto& format : formats) {
            const auto text = candidate.toString(format);
            QCOMPARE(parse_route_pass_time(" " + text + " "), QDateTime::fromString(text, format));
        }
    }
    for (auto bad : {"2023/02/29 00:00:00", "2024/02/30 10:00", "2024/02/29 25:00:00",
                     "2024/02/29 12:60:00", "2024/02/29 01:1x:30", "2024-02-29 00:00"})
        QVERIFY2(!parse_route_pass_time(bad).isValid(), bad);
    QVERIFY(valid_route_description("  "));
    QVERIFY(!valid_route_description("not a route"));
    QVERIFY(!valid_route_description("G1;bad};2024/01/01 00:00:00}"));
    QVERIFY(valid_route_description("G1;bad}G2;2024/01/01 00:00:00;ignored}"));
}

void OfflineMesTest::batch_link_and_route_payload_validation() {
    MesApiService service(config_);
    service.begin_batch_reads();
    SnInfo info;
    info.sn = "TEST";
    const QJsonObject sn{{"SN", "B"}};
    QJsonArray excessive;
    for (int i = 0; i < 4096; ++i)
        excessive.append(sn);
    const QList<QJsonArray> values{{}, {sn}, {QJsonValue::Null}, {QJsonObject{}},
                                    {sn, QJsonObject{{"SN", " "}}}, excessive};
    for (qsizetype i = 0; i < values.size(); ++i) {
        const auto data = mock_mes_ok(QJsonObject{{"FlexSNinfo", values.at(i)}});
        server_.behavior = [data](const QString&, const QString&) { return MockMesReply{200, data}; };
        std::optional<bool> received;
        service.query_flexible_link(info, "G", [&](const ApiResult& result) { received = result.result; });
        QTRY_VERIFY_WITH_TIMEOUT(received.has_value(), 3000);
        QCOMPARE(*received, i < 2);
    }
    server_.behavior = [](const QString&, const QString&) {
        return MockMesReply{200, mock_mes_ok("G1;invalid}")};
    };
    std::optional<bool> accepted;
    service.get_sn_route_info(info.sn, [&](const ApiResult& result) { accepted = result.result; });
    QTRY_VERIFY_WITH_TIMEOUT(accepted.has_value(), 3000);
    QVERIFY(!*accepted);
}

void OfflineMesTest::large_stop_yields_events_and_finishes_once_before_restart() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    BatchJobConfig job;
    job.api_name = "TestValueQuery";
    const auto items = QVector<TestValueInput>(100, TestValueInput{"V", "1"});
    QStringList sns;
    for (int i = 0; i < 1000; ++i)
        sns.append(QString::number(i));
    job.tasks = expand_test_value_batch_tasks(sns, items);
    QSignalSpy done(&runner, &MesBatchRunner::finished);
    int callbacks = 0;
    int errors = 0;
    auto check = connect(&runner, &MesBatchRunner::taskCompleted, this, [&](int i, const BatchRow& row) {
        if (i != callbacks || row.values.value(0) != QString::number(i / 100)
            || row.values.constLast() != QStringLiteral("已停止"))
            ++errors;
        ++callbacks;
    });
    runner.start(job);
    int progress = -1;
    QTimer::singleShot(0, &runner, [&] { progress = callbacks; });
    runner.request_stop();
    runner.request_stop();
    QVERIFY(runner.is_running());
    runner.start(job);
    QVERIFY(wait_finished(done, 10000));
    QVERIFY(progress > 0 && progress < job.tasks.size());
    QCOMPARE(callbacks, job.tasks.size());
    QCOMPARE(errors, 0);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.first().first()).failed, callbacks);
    disconnect(check);
    job.tasks = expand_test_value_batch_tasks({"next"}, {{"I", "1"}});
    runner.start(job);
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 5000);
    QCOMPARE(qvariant_cast<BatchJobStats>(done.last().first()).succeeded, 1);
    QVERIFY(!runner.is_running());
}
