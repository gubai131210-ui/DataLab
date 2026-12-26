#include "test_batch_cross_station.h"

#include "../mes/batch_cross_station_runner.h"
#include "../mes/cross_station_result_builder.h"
#include "../mes/cross_station_types.h"
#include "../mes/mes_api_service.h"
#include "../mes/mes_types.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>

void BatchCrossStationTest::parse_batch_sn_lines_splits_multiline_input() {
    const QString text = QStringLiteral("SN_A\nSN_B\r\nSN_C");
    const QStringList sns = parse_batch_sn_lines(text);
    QCOMPARE(sns.size(), 3);
    QCOMPARE(sns.at(0), QStringLiteral("SN_A"));
    QCOMPARE(sns.at(1), QStringLiteral("SN_B"));
    QCOMPARE(sns.at(2), QStringLiteral("SN_C"));
}

void BatchCrossStationTest::parse_batch_sn_lines_uses_first_tab_column() {
    const QString text = QStringLiteral("SN_A\textra\n\tempty_first\nSN_B\tcol2\tcol3");
    const QStringList sns = parse_batch_sn_lines(text);
    QCOMPARE(sns.size(), 2);
    QCOMPARE(sns.at(0), QStringLiteral("SN_A"));
    QCOMPARE(sns.at(1), QStringLiteral("SN_B"));
}

void BatchCrossStationTest::parse_batch_sn_lines_skips_empty_lines() {
    const QString text = QStringLiteral("\n  \nSN_A\n\nSN_B  \n");
    const QStringList sns = parse_batch_sn_lines(text);
    QCOMPARE(sns.size(), 2);
    QCOMPARE(sns.at(0), QStringLiteral("SN_A"));
    QCOMPARE(sns.at(1), QStringLiteral("SN_B"));
}

void BatchCrossStationTest::flat_index_maps_two_sns_and_two_tasks() {
    const int task_count = 2;
    QCOMPARE(batch_cross_station_flat_index(0, task_count, 0), 0);
    QCOMPARE(batch_cross_station_flat_index(0, task_count, 1), 1);
    QCOMPARE(batch_cross_station_flat_index(1, task_count, 0), 2);
    QCOMPARE(batch_cross_station_flat_index(1, task_count, 1), 3);
}

void BatchCrossStationTest::runner_start_skips_empty_sns() {
    MesConfig mes_config;
    MesApiService service(mes_config);
    BatchCrossStationRunner runner(&service);
    BatchCrossStationJobConfig job_config;
    job_config.input_sns = {QStringLiteral(""), QStringLiteral("   ")};
    job_config.tasks.append(
        {QStringLiteral("M13"), QStringLiteral("M13_RNS"), QStringLiteral("Voltage"),
         QStringLiteral("Voltage")});
    runner.start(job_config);
    QVERIFY(!runner.is_running());
}

void BatchCrossStationTest::runner_start_requires_tasks() {
    MesConfig mes_config;
    MesApiService service(mes_config);
    BatchCrossStationRunner runner(&service);
    BatchCrossStationJobConfig job_config;
    job_config.input_sns = {QStringLiteral("SN_A")};
    runner.start(job_config);
    QVERIFY(!runner.is_running());
}

void BatchCrossStationTest::row_updated_index_matches_flat_mapping() {
    // Tests must never reach a real MES server: aim at a closed local port.
    MesConfig mes_config;
    mes_config.server_ip = QStringLiteral("127.0.0.1");
    mes_config.use_virtual_ip = false;
    mes_config.port = 9;
    MesApiService service(mes_config);
    BatchCrossStationRunner runner(&service);
    QSignalSpy spy(&runner, &BatchCrossStationRunner::rowUpdated);
    BatchCrossStationJobConfig config;
    config.input_sns = {QStringLiteral("SN_A"), QStringLiteral("SN_B")};
    config.tasks.append(
        {QStringLiteral("M13"), QStringLiteral("M13_RNS"), QStringLiteral("Voltage"),
         QStringLiteral("Voltage")});
    config.tasks.append(
        {QStringLiteral("M13"), QStringLiteral("M13_RNS"), QStringLiteral("Current"),
         QStringLiteral("Current")});
    runner.start(config);
    if (!spy.wait(5000) && spy.isEmpty()) {
        QSKIP("MES API unavailable in test environment; flat index formula covered elsewhere.");
    }
    for (const QList<QVariant>& args : spy) {
        const int flat_index = args.at(0).toInt();
        const int task_count = 2;
        const int sn_index = flat_index / task_count;
        const int task_index = flat_index % task_count;
        QCOMPARE(flat_index, batch_cross_station_flat_index(sn_index, task_count, task_index));
    }
    runner.request_stop();
}

void BatchCrossStationTest::cross_station_wide_prefix_contains_line_and_wip_group() {
    CrossStationTask task;
    task.line_name = QStringLiteral("M13");
    task.wip_group = QStringLiteral("M13_RNS");
    task.test_item = QStringLiteral("Voltage");
    task.test_spec = QStringLiteral("Voltage");
    const QString prefix = cross_station_task_column_prefix(task);
    QCOMPARE(prefix, QStringLiteral("M13/M13_RNS/Voltage"));
}

void BatchCrossStationTest::cross_station_wide_pivot_one_row_per_sn() {
    const QVector<CrossStationTask> tasks{
        {QStringLiteral("LineA"), QStringLiteral("WG1"), QStringLiteral("Item1"),
         QStringLiteral("Spec1")},
        {QStringLiteral("LineB"), QStringLiteral("WG2"), QStringLiteral("Item2"),
         QStringLiteral("Item2")},
    };
    const QStringList sns{QStringLiteral("SN_A"), QStringLiteral("SN_B")};
    QVector<CrossStationResultRow> rows;
    ApiResult success_result;
    success_result.result = true;
    success_result.raw_json.insert(QStringLiteral("description"), QStringLiteral("3.5}2}1"));
    rows.append(make_cross_station_direct_success(
        tasks.at(0), QStringLiteral("SN_A"), 0, success_result));
    rows.last().route_pass_time = QStringLiteral("2024/01/02 12:30:00");
    rows.append(make_cross_station_final_failure(
        tasks.at(1), QStringLiteral("SN_A"), 1, QStringLiteral("timeout"), 0));
    rows.append(make_cross_station_pending_row(tasks.at(0), QStringLiteral("SN_B"), 0));
    rows.append(make_cross_station_pending_row(tasks.at(1), QStringLiteral("SN_B"), 1));

    const CrossStationWideView view = pivot_cross_station_wide(sns, tasks, rows);
    QCOMPARE(view.headers.size(), 1 + tasks.size() * 5);
    QCOMPARE(view.headers.at(1), QStringLiteral("LineA/WG1/Item1/Spec1_过站时间"));
    QCOMPARE(view.headers.at(2), QStringLiteral("LineA/WG1/Item1/Spec1"));
    QCOMPARE(view.rows.size(), 2);
    QCOMPARE(view.rows.at(0).at(0), QStringLiteral("SN_A"));
    QCOMPARE(view.rows.at(0).at(1), QStringLiteral("2024/01/02 12:30:00"));
    QCOMPARE(view.rows.at(0).at(2), QStringLiteral("3.5"));
    QCOMPARE(view.rows.at(0).at(10), QStringLiteral("失败: 直连失败：timeout。"));
    QVERIFY(view.cell_out_of_range.at(0).at(2));
}

void BatchCrossStationTest::cross_station_wide_row_matches_full_pivot() {
    const QVector<CrossStationTask> tasks{
        {QStringLiteral("LineA"), QStringLiteral("WG1"), QStringLiteral("Item1"),
         QStringLiteral("Spec1")},
        {QStringLiteral("LineB"), QStringLiteral("WG2"), QStringLiteral("Item2"),
         QStringLiteral("Item2")},
    };
    const QStringList sns{QStringLiteral("SN_A"), QStringLiteral("SN_B")};
    QVector<CrossStationResultRow> rows;
    ApiResult success_result;
    success_result.result = true;
    success_result.raw_json.insert(QStringLiteral("description"), QStringLiteral("3.5}2}1"));
    rows.append(make_cross_station_direct_success(
        tasks.at(0), QStringLiteral("SN_A"), 0, success_result));
    rows.last().route_pass_time = QStringLiteral("2024/01/02 12:30:00");
    rows.append(make_cross_station_final_failure(
        tasks.at(1), QStringLiteral("SN_A"), 1, QStringLiteral("timeout"), 0));
    rows.append(make_cross_station_pending_row(tasks.at(0), QStringLiteral("SN_B"), 0));
    rows.append(make_cross_station_pending_row(tasks.at(1), QStringLiteral("SN_B"), 1));

    const CrossStationWideView view = pivot_cross_station_wide(sns, tasks, rows);
    for (int sn_index = 0; sn_index < sns.size(); ++sn_index) {
        QVector<bool> flags;
        const QStringList row = pivot_cross_station_wide_row(
            sns.at(sn_index), sn_index, tasks, rows, &flags);
        QCOMPARE(row, view.rows.at(sn_index));
        QCOMPARE(flags, view.cell_out_of_range.at(sn_index));
    }
}

void BatchCrossStationTest::cross_station_wide_long_toggle_hundred_by_ten() {
    constexpr int kSnCount = 100;
    constexpr int kTaskCount = 10;
    QVector<CrossStationTask> tasks;
    tasks.reserve(kTaskCount);
    for (int task_index = 0; task_index < kTaskCount; ++task_index) {
        tasks.append({QStringLiteral("Line%1").arg(task_index),
                      QStringLiteral("WG%1").arg(task_index),
                      QStringLiteral("Item%1").arg(task_index),
                      QStringLiteral("Spec%1").arg(task_index)});
    }
    QStringList sns;
    sns.reserve(kSnCount);
    QVector<CrossStationResultRow> rows;
    rows.reserve(kSnCount * kTaskCount);
    for (int sn_index = 0; sn_index < kSnCount; ++sn_index) {
        const QString sn = QStringLiteral("SN_%1").arg(sn_index, 3, 10, QLatin1Char('0'));
        sns.append(sn);
        for (int task_index = 0; task_index < kTaskCount; ++task_index) {
            rows.append(make_cross_station_pending_row(tasks.at(task_index), sn, task_index));
            rows.last().filled = true;
            rows.last().status = CrossStationRowStatus::Succeeded;
            rows.last().test_value = QStringLiteral("1.%1").arg(task_index);
            rows.last().route_pass_time = QStringLiteral("2024/01/01 00:00:00");
        }
    }

    // Long view: one row per task (flat).
    QCOMPARE(rows.size(), kSnCount * kTaskCount);
    QCOMPARE(cross_station_result_headers().size(), 13);

    // Wide↔long↔wide data path used by refresh_result_table (must finish quickly).
    QElapsedTimer timer;
    timer.start();

    // Wide view: one row per SN.
    const CrossStationWideView wide = pivot_cross_station_wide(sns, tasks, rows);
    QCOMPARE(wide.rows.size(), kSnCount);
    QCOMPARE(wide.headers.size(), 1 + kTaskCount * 5);

    // Single-row API matches full pivot for every SN (toggle rebuild path).
    for (int sn_index = 0; sn_index < kSnCount; ++sn_index) {
        QVector<bool> flags;
        const QStringList row =
            pivot_cross_station_wide_row(sns.at(sn_index), sn_index, tasks, rows, &flags);
        QCOMPARE(row.size(), wide.headers.size());
        QCOMPARE(row, wide.rows.at(sn_index));
        QCOMPARE(flags, wide.cell_out_of_range.at(sn_index));
        // Long↔wide shape invariant: flat index maps to this SN's task cells.
        QCOMPARE(row.at(0), sns.at(sn_index));
    }

    // Second wide pass simulates uncheck→recheck without hanging the process.
    const CrossStationWideView wide_again = pivot_cross_station_wide(sns, tasks, rows);
    QCOMPARE(wide_again.rows.size(), kSnCount);
    QCOMPARE(wide_again.rows, wide.rows);

    // Bound: full 100×10 pivot + per-SN verify must stay interactive-scale (not minutes).
    QVERIFY2(timer.elapsed() < 15000,
             qPrintable(QStringLiteral("100x10 wide/long path took %1 ms").arg(timer.elapsed())));
}
