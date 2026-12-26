#include "test_ui_pages.h"
#include "../mes/mes_batch_result_builder.h"
#include "../ui/mes_batch_table_model.h"
#include <QAbstractItemModelTester>
#include <QCheckBox>
#include <QComboBox>
#include <limits>
#include <QFile>
#include <QFileDialog>
#include <QSpinBox>
#include <QTimer>
#include <xlsxdocument.h>
#include <xlsxcell.h>
#include <xlsxformat.h>

#include "../mes/batch_cross_station_runner.h"
#include "../mes/cross_station_profile.h"
#include "../mes/mes_api_service.h"
#include "../mes/mes_batch_runner.h"
#include "../mes/mes_batch_types.h"
#include "../mes/preset_repository.h"
#include "../ui/batch_cross_station_page.h"
#include "../ui/cross_station_page.h"
#include "../ui/cross_station_tables.h"
#include "../mes/cross_station_result_builder.h"
#include "../ui/batch_query_page.h"
#include "../ui/table_copy.h"

#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QSemaphore>
#include <QtConcurrent/QtConcurrentRun>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>

#include <memory>

namespace {

constexpr int kStatusColumn = 9;
constexpr int kErrorColumn = 12;
constexpr int kRunTimeoutMs = 60000;

QPushButton* find_button(const QWidget& page, const QString& text_prefix) {
    const QList<QPushButton*> buttons = page.findChildren<QPushButton*>();
    for (QPushButton* button : buttons) {
        if (button->text().startsWith(text_prefix)) {
            return button;
        }
    }
    return nullptr;
}

bool any_label_contains(const QWidget& page, const QString& text) {
    const QList<QLabel*> labels = page.findChildren<QLabel*>();
    for (const QLabel* label : labels) {
        if (label->text().contains(text)) {
            return true;
        }
    }
    return false;
}

QVector<CrossStationTask> three_tasks() {
    return {{QStringLiteral("L1"), QStringLiteral("G1"), QStringLiteral("T0"), QStringLiteral("S0")},
            {QStringLiteral("L1"), QStringLiteral("G2"), QStringLiteral("T1"), QStringLiteral("S1")},
            {QStringLiteral("L1"), QStringLiteral("G3"), QStringLiteral("T2"), QStringLiteral("S2")}};
}

bool load_tasks(BatchCrossStationPage* page, const QTemporaryDir& dir) {
    const QString path = dir.filePath(QStringLiteral("tasks.mesxq"));
    CrossStationProfile profile;
    profile.tasks = three_tasks();
    QString error;
    return save_cross_station_profile(path, profile, &error)
        && page->open_profile_file(path, false, &error);
}

int count_status(const QVector<QStringList>& rows, int status_column, const QString& status) {
    int count = 0;
    for (const QStringList& row : rows) {
        if (row.value(status_column) == status) {
            ++count;
        }
    }
    return count;
}

QTableWidget* make_grid(QWidget* parent) {
    QTableWidget* table = new QTableWidget(3, 3, parent);
    table->setHorizontalHeaderLabels(
        {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            table->setItem(row, column, new QTableWidgetItem(
                                            QStringLiteral("r%1c%2").arg(row).arg(column)));
        }
    }
    return table;
}

}  // namespace

void UiPagesTest::initTestCase() {
    QVERIFY(server_.listen(QHostAddress::LocalHost, 0));
    config_.server_ip = QStringLiteral("127.0.0.1");
    config_.token_id.clear();
    config_.secret_key.clear();
    config_.use_virtual_ip = false;
    config_.port = server_.serverPort();
}

void UiPagesTest::init() {
    server_.reset();
    server_.latency_ms = 5;
    server_.behavior = mock_mes_behavior();
}

void UiPagesTest::dedupe_keeps_first_occurrence_in_order() {
    int removed = -1;
    const QStringList unique = dedupe_sn_list(
        {QStringLiteral("B"), QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"),
         QStringLiteral("A"), QStringLiteral("b")},
        &removed);
    QCOMPARE(unique, (QStringList{QStringLiteral("B"), QStringLiteral("A"), QStringLiteral("C"),
                                  QStringLiteral("b")}));
    QCOMPARE(removed, 2);
    QVERIFY(dedupe_sn_list({}).isEmpty());
}

void UiPagesTest::selection_text_is_a_tab_separated_grid() {
    QWidget host;
    const QTableWidget* table = make_grid(&host);
    const QAbstractItemModel* model = table->model();
    const QModelIndexList block{model->index(1, 2), model->index(0, 1), model->index(0, 2),
                                model->index(1, 1)};
    QCOMPARE(table_selection_to_text(*model, block, false),
             QStringLiteral("r0c1\tr0c2\nr1c1\tr1c2"));
    QCOMPARE(table_selection_to_text(*model, {}, true), QString{});
}

void UiPagesTest::selection_text_handles_gaps_headers_and_tabs() {
    QWidget host;
    QTableWidget* table = make_grid(&host);
    table->item(2, 2)->setText(QStringLiteral("a\tb\nc"));
    const QAbstractItemModel* model = table->model();
    const QModelIndexList corners{model->index(0, 0), model->index(2, 2)};
    QCOMPARE(table_selection_to_text(*model, corners, true),
             QStringLiteral("A\tC\nr0c0\t\n\ta b c"));
}

void UiPagesTest::batch_cross_runner_queries_only_selected_rows() {
    MesApiService service(config_);
    BatchCrossStationRunner runner(&service);
    QHash<int, CrossStationResultRow> filled;
    connect(&runner, &BatchCrossStationRunner::rowUpdated, this,
            [&filled](int index, const CrossStationResultRow& row) {
                if (row.filled) {
                    filled.insert(index, row);
                }
            });
    QSignalSpy finished(&runner, &BatchCrossStationRunner::finished);
    BatchCrossStationJobConfig job;
    job.input_sns = {QStringLiteral("SN0001"), QStringLiteral("SN0002"), QStringLiteral("SN0003"),
                     QStringLiteral("SN0004")};
    job.tasks = three_tasks();
    // SN0001/T1, SN0002/T2, SN0004/T0 and SN0004/T2; SN0003 is skipped entirely.
    job.only_flat_indices = {1, 5, 9, 11};
    runner.start(job);
    QVERIFY(finished.count() > 0 || finished.wait(kRunTimeoutMs));

    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 4);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 3);
    QCOMPARE(QSet<int>(filled.keyBegin(), filled.keyEnd()), (QSet<int>{1, 5, 9, 11}));
    for (auto it = filled.cbegin(); it != filled.cend(); ++it) {
        const int task_index = it.key() % 3;
        QCOMPARE(it.value().task_index, task_index);
        QCOMPARE(it.value().task.test_item, QStringLiteral("T%1").arg(task_index));
        QCOMPARE(it.value().input_sn, job.input_sns.at(it.key() / 3));
        QCOMPARE(it.value().status, CrossStationRowStatus::Succeeded);
    }
    QCOMPARE(finished.first().first().value<CrossStationJobStats>().total, 4);
}

static void load_plain_items(BatchQueryPage& page, int count) {
    auto* selector = page.findChild<QComboBox*>();
    selector->setCurrentIndex(selector->findData("TestValueQuery"));
    page.findChild<QTextEdit*>()->setPlainText("SN0001");
    page.findChild<QLineEdit*>("batchWipGroup")->setText("G1");
    QTemporaryDir dir;
    const auto path = dir.filePath("item.xlsx");
    QXlsx::Document file;
    for (int i = 0; i < count; ++i) {
        file.write(i + 1, 1, QStringLiteral("T%1").arg(i));
        file.write(i + 1, 2, QStringLiteral("S%1").arg(i));
    }
    QVERIFY(file.saveAs(path));
    QTimer choose;
    QObject::connect(&choose, &QTimer::timeout, &choose, [path] {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dialog || !dialog->isVisible())
            return;
        const QFileInfo file(path);
        if (dialog->directory().absolutePath() != file.absolutePath())
            dialog->setDirectory(file.absolutePath());
        if (auto* entry = dialog->findChild<QLineEdit*>("fileNameEdit"))
            entry->setText(file.fileName());
        else
            dialog->selectFile(path);
        if (dialog->selectedFiles().value(0) != path)
            return;
        static_cast<QDialog*>(dialog)->accept();
    });
    choose.start(40);
    QTimer::singleShot(10000, &choose, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            dialog->reject();
            QFAIL("Could not load the test-item workbook");
        }
    });
    find_button(page, QStringLiteral("选择 TestItem"))->click();
}

void UiPagesTest::plain_retry_finishes_interrupted_route_once() {
    MesApiService service(config_);
    PresetRepository repository;
    BatchQueryPage page(&service, &repository);
    load_plain_items(page, 1);
    auto* start = find_button(page, QStringLiteral("开始查询"));
    auto* stop = find_button(page, QStringLiteral("停止"));
    auto* retry = find_button(page, QStringLiteral("重试失败项"));
    QVERIFY(start && stop && retry);
    server_.behavior = [](const QString&, const QString&) {
        return MockMesReply{200, {}, MockMesReply::Mode::NeverRespond};
    };
    start->click();
    QTRY_COMPARE_WITH_TIMEOUT(server_.count("GET_SN_ROUTE_INFO"), 1, 5000);
    stop->click();
    QTRY_VERIFY_WITH_TIMEOUT(retry->isEnabled(), 5000);
    server_.reset();
    server_.behavior = mock_mes_behavior([](const QString&, const QString&) { return true; });
    retry->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 1);
    QCOMPARE(page.result_rows().value(0).value(1), QStringLiteral("2026/09/01 10:00:00"));
    QVERIFY(retry->isEnabled());
    server_.reset();
    server_.behavior = mock_mes_behavior();
    retry->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 0);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 1);
    QCOMPARE(page.result_rows().value(0).value(1), QStringLiteral("2026/09/01 10:00:00"));
    QVERIFY(!retry->isEnabled());
}

void UiPagesTest::plain_retry_synchronizes_the_whole_sn_in_long_and_wide_results() {
    MesApiService service(config_);
    PresetRepository repository;
    BatchQueryPage page(&service, &repository);
    load_plain_items(page, 2);
    auto* start = find_button(page, QStringLiteral("开始查询"));
    auto* retry = find_button(page, QStringLiteral("重试失败项"));
    server_.behavior = [](const QString& type, const QString& key) {
        if (type == "GET_SN_ROUTE_INFO")
            return MockMesReply{200, mock_mes_fail("FAIL:route unavailable")};
        return MockMesReply{200, key.section('}', 2, 2) == "T0"
            ? mock_mes_fail("FAIL:no data") : mock_mes_ok("1.8}2}1")};
    };
    start->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 10000);
    QCOMPARE(page.result_rows().size(), 2);
    QCOMPARE(page.result_rows().at(1).value(3), QStringLiteral("1.8"));
    QVERIFY(retry->isEnabled());
    server_.reset();
    server_.behavior = mock_mes_behavior();
    retry->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 1);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 1);
    const auto time = QStringLiteral("2026/09/01 10:00:00");
    const auto rows = page.result_rows();
    QCOMPARE(rows.at(0).value(1), time);
    QCOMPARE(rows.at(1).value(1), time);
    QCOMPARE(rows.at(1).value(3), QStringLiteral("1.8"));
    for (auto* box : page.findChildren<QCheckBox*>())
        if (box->text().startsWith(QStringLiteral("宽表输出")))
            box->setChecked(true);
    const auto wide = page.capture_result_rows()();
    QCOMPARE(wide.size(), 1);
    QCOMPARE(wide.first().value(1), time);
    QCOMPARE(wide.first().value(2), QStringLiteral("1.5"));
    QCOMPARE(wide.first().value(6), QStringLiteral("1.8"));
}

void UiPagesTest::merging_does_not_redirect_profile_saves() {
    MesApiService service(config_);
    PresetRepository repository;
    QTemporaryDir dir;
    const auto a = dir.filePath("a.mesxq");
    const auto b = dir.filePath("b.mesxq");
    const auto verify = [&](auto& page) {
        CrossStationProfile profile;
        QString error;
        profile.tasks = {three_tasks().first()};
        QVERIFY(save_cross_station_profile(a, profile, &error));
        profile.tasks = {three_tasks().last()};
        QVERIFY(save_cross_station_profile(b, profile, &error));
        QVERIFY(page.open_profile_file(b, true, &error));
        QVERIFY(page.current_profile_path().isEmpty());
        QVERIFY(page.open_profile_file(a, false, &error));
        QVERIFY(page.open_profile_file(b, true, &error));
        QCOMPARE(page.current_profile_path(), QFileInfo(a).absoluteFilePath());
        page.save_profile();
        QVERIFY(load_cross_station_profile(a, &profile, &error));
        QCOMPARE(profile.tasks.size(), 2);
        QVERIFY(load_cross_station_profile(b, &profile, &error));
        QCOMPARE(profile.tasks.size(), 1);
        QCOMPARE(profile.tasks.first().test_item, three_tasks().last().test_item);
    };
    CrossStationPage single(&service, &repository);
    BatchCrossStationPage batch(&service, &repository);
    verify(single);
    verify(batch);
}

void UiPagesTest::three_pages_can_query_and_stop_independently() {
    MesApiService service(config_);
    PresetRepository repository;
    BatchQueryPage ordinary(&service, &repository);
    CrossStationPage single(&service, &repository);
    BatchCrossStationPage cross(&service, &repository);
    QTemporaryDir dir;
    QVERIFY(load_tasks(&cross, dir));
    QVERIFY(single.open_profile_file(dir.filePath("tasks.mesxq"), false));
    single.findChild<QLineEdit*>()->setText("SINGLE");
    cross.findChild<QSpinBox*>()->setValue(10);
    ordinary.findChild<QLineEdit*>("batchConcurrency")->setText("10");
    QStringList sns;
    for (int i = 0; i < 40; ++i)
        sns.append(QStringLiteral("B%1").arg(i));
    ordinary.findChild<QTextEdit*>()->setPlainText(sns.join('\n'));
    cross.findChild<QTextEdit*>()->setPlainText(sns.join('\n'));
    server_.latency_ms = 80;
    for (QWidget* page : QList<QWidget*>{&ordinary, &single, &cross})
        find_button(*page, QStringLiteral("开始查询"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(server_.count("GET_SN_INFO") > 0 && server_.count("TEST_VALUE_QUERY") > 0, 5000);
    find_button(ordinary, QStringLiteral("停止"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(!ordinary.is_running() && !single.is_running() && !cross.is_running(), 15000);
    QVERIFY(any_label_contains(ordinary, QStringLiteral("查询已停止")));
    QVERIFY(any_label_contains(single, QStringLiteral("查询完成：成功 3")));
    QCOMPARE(count_status(cross.result_rows(), kStatusColumn, QStringLiteral("成功")), 120);
    QVERIFY(server_.peak <= 24);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 41);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 123);
}

void UiPagesTest::time_range_retry_skips_the_route_filter() {
    MesApiService service(config_);
    MesBatchRunner runner(&service);
    QVector<BatchRow> rows;
    connect(&runner, &MesBatchRunner::taskCompleted, this,
            [&rows](int, const BatchRow& row) { rows.append(row); });
    QSignalSpy finished(&runner, &MesBatchRunner::finished);
    BatchJobConfig job;
    job.api_name = QStringLiteral("TimeRangeTestValueQuery");
    job.wip_group = QStringLiteral("G1");
    job.tasks = expand_test_value_batch_tasks(
        {QStringLiteral("SN0001")}, {{QStringLiteral("T0"), QStringLiteral("S0")}});
    job.tasks[0].route_pass_time = QStringLiteral("2026/09/01 10:00:00");
    runner.start(job);
    QVERIFY(finished.count() > 0 || finished.wait(kRunTimeoutMs));

    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 0);
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 1);
    QCOMPARE(rows.size(), 1);
    QVERIFY(!is_failed_batch_row(rows.first()));
    QVERIFY(rows.first().values.contains(QStringLiteral("2026/09/01 10:00:00")));
}

void UiPagesTest::batch_cross_page_dedupes_reports_and_retries() {
    const auto failing = std::make_shared<bool>(true);
    server_.behavior = mock_mes_behavior([failing](const QString&, const QString& item) {
        return *failing && item == QLatin1String("T1");
    });
    MesApiService service(config_);
    PresetRepository repository;
    BatchCrossStationPage page(&service, &repository);
    QTemporaryDir dir;
    QVERIFY(load_tasks(&page, dir));

    QTextEdit* input = page.findChild<QTextEdit*>();
    QVERIFY(input != nullptr);
    input->setPlainText(QStringLiteral("SN0001\nSN0002\nSN0001\nSN0003\n"));
    QVERIFY(any_label_contains(page, QStringLiteral("共 3 个 SN")));
    QVERIFY(any_label_contains(page, QStringLiteral("1 个重复")));

    QPushButton* start = find_button(page, QStringLiteral("开始查询"));
    QPushButton* retry = find_button(page, QStringLiteral("重试失败/未完成项"));
    const QProgressBar* progress = page.findChild<QProgressBar*>();
    QVERIFY(start != nullptr && retry != nullptr && progress != nullptr);
    QVERIFY(!retry->isEnabled());
    QVERIFY(progress->isHidden());

    start->click();
    QVERIFY(!start->isEnabled());
    QVERIFY(!progress->isHidden());
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), kRunTimeoutMs);

    QVector<QStringList> rows = page.result_rows();
    QCOMPARE(rows.size(), 9);
    QCOMPARE(count_status(rows, kStatusColumn, QStringLiteral("成功")), 6);
    QCOMPARE(count_status(rows, kStatusColumn, QStringLiteral("失败")), 3);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO") > 0, true);
    QVERIFY(progress->isHidden());
    QCOMPARE(progress->value(), progress->maximum());
    QVERIFY(any_label_contains(page, QStringLiteral("成功 6，失败 3，共 9 项")));
    QVERIFY(retry->isEnabled());
    QCOMPARE(retry->text(), QStringLiteral("重试失败/未完成项（3）"));

    *failing = false;
    server_.reset();
    retry->click();
    QVERIFY(!start->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), kRunTimeoutMs);

    // Only the three failed rows were asked again.
    QCOMPARE(server_.count("TEST_VALUE_QUERY"), 3);
    QCOMPARE(server_.count("GET_SN_ROUTE_INFO"), 3);
    rows = page.result_rows();
    QCOMPARE(rows.size(), 9);
    QCOMPARE(count_status(rows, kStatusColumn, QStringLiteral("成功")), 9);
    QVERIFY(!retry->isEnabled());
    QVERIFY(any_label_contains(page, QStringLiteral("成功 9，失败 0，共 9 项")));
}

void UiPagesTest::unsuccessful_retry_marks_the_last_reading_and_success_replaces_it() {
    MesApiService service(config_);
    PresetRepository repository;
    BatchCrossStationPage page(&service, &repository);
    QTemporaryDir dir;
    QVERIFY(load_tasks(&page, dir));
    page.findChild<QTextEdit*>()->setPlainText("MEASURED");
    auto* start = find_button(page, QStringLiteral("开始查询"));
    auto* retry = find_button(page, QStringLiteral("重试失败/未完成项"));
    server_.behavior = [](const QString& type, const QString&) {
        return MockMesReply{200, type == "TEST_VALUE_QUERY"
            ? mock_mes_ok("12.3}10}1") : mock_mes_fail("FAIL:route unavailable")};
    };
    start->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 10000);
    QCOMPARE(page.previous_measurement_count(), 0);
    QCOMPARE(page.result_rows().value(0).value(6), QStringLiteral("12.3"));
    QVERIFY(retry->isEnabled());
    server_.reset();
    server_.behavior = [](const QString&, const QString&) {
        return MockMesReply{200, {}, MockMesReply::Mode::NeverRespond};
    };
    retry->click();
    QTRY_VERIFY_WITH_TIMEOUT(server_.count("TEST_VALUE_QUERY") > 0, 5000);
    find_button(page, QStringLiteral("停止"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
    QCOMPARE(page.previous_measurement_count(), 3);
    QCOMPARE(page.result_rows().value(0).value(6), QStringLiteral("12.3"));
    QVERIFY(page.result_rows().value(0).value(kErrorColumn).contains(QStringLiteral("上次读数")));
    server_.reset();
    server_.behavior = mock_mes_behavior([](const QString&, const QString&) { return true; });
    for (int pass = 0; pass < 2; ++pass) {
        retry->click();
        QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
        QCOMPARE(page.previous_measurement_count(), 3);
        const auto rows = page.result_rows();
        QCOMPARE(count_status(rows, kStatusColumn, QStringLiteral("失败")), 3);
        for (const auto& row : rows) {
            QCOMPARE(row.at(6), QStringLiteral("12.3"));
            QCOMPARE(row.at(7), QStringLiteral("10"));
            QCOMPARE(row.at(10), QStringLiteral("MEASURED"));
            QCOMPARE(row.at(kErrorColumn).count(QStringLiteral("上次读数")), 1);
            QVERIFY(row.at(kErrorColumn).contains("no data"));
        }
    }
    server_.behavior = mock_mes_behavior();
    retry->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
    QCOMPARE(page.previous_measurement_count(), 0);
    QCOMPARE(page.result_rows().value(0).value(6), QStringLiteral("1.5"));
    QCOMPARE(count_status(page.result_rows(), kStatusColumn, QStringLiteral("成功")), 3);
}

void UiPagesTest::slashes_in_item_and_spec_do_not_conflate_values() {
    QVector<TestValueInput> items{{"A/B", "C"}, {"A", "B/C"}, {"X", "Y"}, {"A/B/C", "A/B/C"}};
    const auto tasks = expand_test_value_batch_tasks({"SN1", "SN2"}, items);
    const auto headers = batch_headers_test_value_wide(items, true);
    QSet<QString> labels;
    for (int i = 0; i < items.size(); ++i) {
        const auto label = build_test_value_failure_row(tasks.at(i), "missing").values.at(2);
        labels.insert(label);
        QCOMPARE(headers.at(2 + i * 4), label);
        QCOMPARE(tasks.at(items.size() + i).item_label, label);
    }
    QCOMPARE(labels.size(), 4);
    QVERIFY(labels.contains("X/Y"));
    QVERIFY(tasks.at(0).item_label.contains(QStringLiteral("TestItem「A/B」")));
    QVERIFY(tasks.at(1).item_label.contains(QStringLiteral("TestSpec「B/C」")));
    const auto ordinary = batch_headers_test_value_wide({
        {"电压", "电压"}, {"电压_上限", "电压_上限"}, {"过站时间", "过站时间"},
        {"序号", "序号"}, {"输入SN", "输入SN"}}, true);
    QCOMPARE(QSet<QString>(ordinary.cbegin(), ordinary.cend()).size(), ordinary.size());
    QCOMPARE(ordinary[3], QStringLiteral("电压_上限"));
    QVERIFY(ordinary[6].contains(QStringLiteral("TestItem「电压_上限」")));
    const auto cross = cross_station_headers_wide({
        {"L", "G", "A", "A"}, {"L", "G", "A_状态", "A_状态"},
        {"L", "G", "X/Y", "Z"}, {"L", "G", "X", "Y/Z"}});
    QCOMPARE(QSet<QString>(cross.cbegin(), cross.cend()).size(), cross.size());
    QCOMPARE(cross[2], QStringLiteral("L/G/A"));

    const QVector<TestValueInput> repeats{{"A/B", "C"}, {"A", "B/C"}, {"A", "B/C"},
        {"X", "X"}, {"X", "X"}, {"X_2_状态", "X_2_状态"}, {"X", "X"}};
    const auto rows = test_value_item_labels(repeats);
    QVERIFY(rows[0] != rows[1]);
    QCOMPARE(rows[1], rows[2]);
    QCOMPARE(rows[3], rows[4]);
    const auto wide = batch_headers_test_value_wide(repeats, true);
    QCOMPARE(QSet<QString>(wide.cbegin(), wide.cend()).size(), wide.size());
    QCOMPARE(wide[2 + 4 * 4], QStringLiteral("X_3"));
    QCOMPARE(wide[2 + 4 * 6], QStringLiteral("X_4"));
}

void UiPagesTest::duplicate_profile_tasks_keep_distinct_wide_columns() {
    QTemporaryDir dir;
    CrossStationProfile profile;
    const auto task = three_tasks().first();
    profile.tasks = {task, task};
    const auto path = dir.filePath("repeated.mesxq");
    QString error;
    QVERIFY2(save_cross_station_profile(path, profile, &error), qPrintable(error));
    MesApiService service(config_);
    PresetRepository repository;
    BatchCrossStationPage page(&service, &repository);
    QVERIFY2(page.open_profile_file(path, false, &error), qPrintable(error));
    page.findChild<QTextEdit*>()->setPlainText("SN0001");
    QVERIFY(QMetaObject::invokeMethod(&page, "start_query"));
    QTRY_VERIFY_WITH_TIMEOUT(!page.is_running(), 10000);
    QCOMPARE(page.result_rows().size(), 2);
    for (auto* box : page.findChildren<QCheckBox*>()) {
        if (box->text().startsWith(QStringLiteral("宽表输出")))
            box->setChecked(true);
    }
    const auto headers = page.result_headers();
    QCOMPARE(headers.size(), 11);
    QCOMPARE(QSet<QString>(headers.cbegin(), headers.cend()).size(), headers.size());
    QCOMPARE(headers[2], QStringLiteral("L1/G1/T0/S0"));
    QCOMPARE(headers[7], headers[2] + "_2");
    const auto imported = page.capture_result_rows()();
    QCOMPARE(imported.size(), 1);
    QCOMPARE(imported.first().size(), headers.size());
    QCOMPARE(imported.first()[2], QStringLiteral("1.5"));
    QCOMPARE(imported.first()[7], imported.first()[2]);
}

void UiPagesTest::retry_stop_keeps_new_measurements_awaiting_route() {
    server_.behavior = mock_mes_behavior([](const QString&, const QString&) { return true; });
    MesApiService service(config_);
    PresetRepository repository;
    BatchCrossStationPage page(&service, &repository);
    QTemporaryDir dir;
    QVERIFY(load_tasks(&page, dir));
    page.findChild<QTextEdit*>()->setPlainText("SN0001");
    auto* start = find_button(page, QStringLiteral("开始查询"));
    auto* stop = find_button(page, QStringLiteral("停止"));
    auto* retry = find_button(page, QStringLiteral("重试失败/未完成项"));
    QVERIFY(start && stop && retry);
    start->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), kRunTimeoutMs);
    QCOMPARE(count_status(page.result_rows(), kStatusColumn, QStringLiteral("失败")), 3);
    QVERIFY(retry->isEnabled());
    server_.reset();
    server_.behavior = [](const QString& type, const QString&) {
        if (type == "GET_SN_ROUTE_INFO")
            return MockMesReply{200, {}, MockMesReply::Mode::NeverRespond};
        return MockMesReply{200, mock_mes_ok("12.3}20}1")};
    };
    retry->click();
    QTRY_VERIFY_WITH_TIMEOUT(server_.count("GET_SN_ROUTE_INFO") > 0, 5000);
    stop->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 5000);
    int retained = 0;
    const auto rows = page.result_rows();
    QCOMPARE(rows.size(), 3);
    for (const auto& row : rows) {
        if (row.value(6) != "12.3")
            continue;
        ++retained;
        QVERIFY(row.value(1).isEmpty());
        QVERIFY(row.value(kErrorColumn).contains(QStringLiteral("已保留测量值")));
    }
    QVERIFY(retained > 0);
    QVERIFY(retry->isEnabled());
}

void UiPagesTest::batch_cross_page_keeps_failures_when_retry_is_stopped() {
    server_.behavior = mock_mes_behavior([](const QString&, const QString& item) {
        return item == QLatin1String("T1");
    });
    MesApiService service(config_);
    PresetRepository repository;
    BatchCrossStationPage page(&service, &repository);
    QTemporaryDir dir;
    QVERIFY(load_tasks(&page, dir));
    page.findChild<QTextEdit*>()->setPlainText(QStringLiteral("SN0001\nSN0002\nSN0003"));

    QPushButton* start = find_button(page, QStringLiteral("开始查询"));
    QPushButton* stop = find_button(page, QStringLiteral("停止"));
    QPushButton* retry = find_button(page, QStringLiteral("重试失败/未完成项"));
    start->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), kRunTimeoutMs);
    const QVector<QStringList> before = page.result_rows();
    QCOMPARE(before.size(), 9);
    // Row 7 is SN0003/T1, which a retry stopped during SN0001 never reaches.
    const QString last_error = before.at(7).value(kErrorColumn);
    QVERIFY(!last_error.isEmpty());

    server_.latency_ms = 400;
    retry->click();
    QTest::qWait(60);
    stop->click();
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), kRunTimeoutMs);

    const QVector<QStringList> after = page.result_rows();
    QCOMPARE(after.size(), 9);
    QCOMPARE(after.at(7).value(kStatusColumn), QStringLiteral("失败"));
    QCOMPARE(after.at(7).value(kErrorColumn), last_error);
    QCOMPARE(count_status(after, kStatusColumn, QStringLiteral("成功")), 6);
    QCOMPARE(retry->text(), QStringLiteral("重试失败/未完成项（3）"));
    QVERIFY(retry->isEnabled());
}

void UiPagesTest::batch_query_page_dedupes_and_retries_failed_rows() {
    const auto failing = std::make_shared<bool>(true);
    const MockMesServer::Behavior normal = mock_mes_behavior();
    server_.behavior = [failing, normal](const QString& type, const QString& routing) {
        if (*failing && type == QLatin1String("GET_SN_INFO")
            && routing.startsWith(QLatin1String("SN0002"))) {
            MockMesReply reply;
            reply.body = mock_mes_fail(QStringLiteral("FAIL:no such sn"));
            return reply;
        }
        return normal(type, routing);
    };
    MesApiService service(config_);
    PresetRepository repository;
    BatchQueryPage page(&service, &repository);

    QTextEdit* input = page.findChild<QTextEdit*>();
    QVERIFY(input != nullptr);
    input->setPlainText(QStringLiteral("SN0001\nSN0002\nSN0002\nSN0003"));
    QVERIFY(any_label_contains(page, QStringLiteral("共 3 条")));
    QVERIFY(any_label_contains(page, QStringLiteral("1 条重复")));

    QPushButton* start = find_button(page, QStringLiteral("开始查询"));
    QPushButton* retry = find_button(page, QStringLiteral("重试失败项"));
    QVERIFY(start != nullptr && retry != nullptr);
    QVERIFY(!retry->isEnabled());

    start->click();
    QVERIFY(!start->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), kRunTimeoutMs);

    QCOMPARE(server_.count("GET_SN_INFO"), 3);
    QVector<QStringList> rows = page.result_rows();
    QCOMPARE(rows.size(), 3);
    const int status_column = rows.first().size() - 2;
    QCOMPARE(count_status(rows, status_column, QStringLiteral("成功")), 2);
    QCOMPARE(retry->text(), QStringLiteral("重试失败项（1）"));
    QVERIFY(retry->isEnabled());
    QVERIFY(any_label_contains(page, QStringLiteral("共 3 条，成功 2 条，失败 1 条")));

    *failing = false;
    server_.reset();
    retry->click();
    QVERIFY(!start->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), kRunTimeoutMs);

    QCOMPARE(server_.count("GET_SN_INFO"), 1);
    rows = page.result_rows();
    QCOMPARE(rows.size(), 3);
    QCOMPARE(count_status(rows, rows.first().size() - 2, QStringLiteral("成功")), 3);
    QVERIFY(!retry->isEnabled());
    QVERIFY(page.has_importable_results());
}

void UiPagesTest::stopping_shows_the_final_status_not_stopping() {
    server_.latency_ms = 400;
    MesApiService service(config_);
    PresetRepository repository;
    const QString stopping = QStringLiteral("正在停止查询");

    BatchCrossStationPage cross_page(&service, &repository);
    QTemporaryDir dir;
    QVERIFY(load_tasks(&cross_page, dir));
    cross_page.findChild<QTextEdit*>()->setPlainText(QStringLiteral("SN0001\nSN0002\nSN0003"));
    QPushButton* cross_start = find_button(cross_page, QStringLiteral("开始查询"));
    QPushButton* cross_stop = find_button(cross_page, QStringLiteral("停止"));
    QVERIFY(cross_start != nullptr && cross_stop != nullptr);
    cross_start->click();
    QTest::qWait(60);
    cross_stop->click();
    QTRY_VERIFY_WITH_TIMEOUT(cross_start->isEnabled(), kRunTimeoutMs);
    QVERIFY(!any_label_contains(cross_page, stopping));
    QVERIFY(any_label_contains(cross_page, QStringLiteral("查询已停止")));

    BatchQueryPage batch_page(&service, &repository);
    batch_page.findChild<QTextEdit*>()->setPlainText(QStringLiteral("SN0001\nSN0002\nSN0003"));
    QPushButton* batch_start = find_button(batch_page, QStringLiteral("开始查询"));
    QPushButton* batch_stop = find_button(batch_page, QStringLiteral("停止"));
    QVERIFY(batch_start != nullptr && batch_stop != nullptr);
    batch_start->click();
    QTest::qWait(60);
    batch_stop->click();
    QTRY_VERIFY_WITH_TIMEOUT(batch_start->isEnabled(), kRunTimeoutMs);
    QVERIFY(!any_label_contains(batch_page, stopping));
    QVERIFY(any_label_contains(batch_page, QStringLiteral("查询已停止")));
}

void UiPagesTest::flexible_columns_stay_aligned_when_growing_and_shrinking() {
    MesBatchTableModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model.reset_task_view("QueryFlexibleLink", flexible_link_headers(0), 3);
    const BatchRow failure{{"A", "failed", "why"}, false, true};
    const BatchRow short_row{{"B", "SN-B", "MB", "GB", "SB", "yes", ""}, false, true};
    const BatchRow long_row{{"C", "SN-C", "MC", "GC", "SC", "C2", "M2", "G2", "S2", "ok", ""}, false, true};
    model.update_task_row(0, failure);
    model.update_task_row(1, short_row);
    model.sync_flexible_headers();
    model.flush_dirty_rows();
    QCOMPARE(model.columnCount(), 7);
    QPersistentModelIndex status(model.index(0, 5));
    model.update_task_row(2, long_row);
    model.sync_flexible_headers();
    model.flush_dirty_rows();
    QCOMPARE(status.column(), 9);
    QCOMPARE(status.data().toString(), QStringLiteral("failed"));
    QCOMPARE(model.index(0, 10).data().toString(), QStringLiteral("why"));
    QVERIFY(model.index(1, 5).data().toString().isEmpty());
    QCOMPARE(model.export_rows().at(1).at(9), QStringLiteral("yes"));
    model.update_task_row(2, short_row);
    model.sync_flexible_headers();
    model.flush_dirty_rows();
    QCOMPARE(status.column(), 5);
    QCOMPARE(status.data().toString(), QStringLiteral("failed"));
    QCOMPARE(model.export_rows().at(0).at(6), QStringLiteral("why"));
}

void UiPagesTest::flexible_import_keeps_original_schema_when_input_changes() {
    server_.behavior = [normal = mock_mes_behavior()](const QString& type, const QString& key) {
        if (type == "QUERY_FLEXIBLE_LINK" && key.startsWith("INT-NONE"))
            return MockMesReply{200, mock_mes_fail("missing")};
        return normal(type, key);
    };
    MesApiService service(config_);
    PresetRepository repository;
    BatchQueryPage page(&service, &repository);
    auto* selector = page.findChild<QComboBox*>();
    QVERIFY(selector);
    selector->setCurrentIndex(selector->findData("QueryFlexibleLink"));
    auto* input = page.findChild<QTextEdit*>();
    QVERIFY(input);
    input->setPlainText("NONE\nTWO");
    QVERIFY(QMetaObject::invokeMethod(&page, "start_batch_query"));
    QVERIFY(!selector->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(!page.is_running(), 10000);
    const auto snapshot = page.capture_result_rows();
    selector->setCurrentIndex(selector->findData("GetSnInfo"));
    QCOMPARE(page.current_api_name(), QStringLiteral("QueryFlexibleLink"));
    const auto headers = page.result_headers();
    QCOMPARE(headers.size(), 11);
    const auto rows = page.result_rows();
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.at(0).size(), headers.size());
    QCOMPARE(rows.at(0).at(9), QStringLiteral("失败"));
    QCOMPARE(rows.at(0).at(10), QStringLiteral("missing"));
    QCOMPARE(rows.at(1).at(9), QStringLiteral("成功"));
    QVERIFY(QMetaObject::invokeMethod(&page, "clear_batch"));
    QCOMPARE(snapshot(), rows);
}

void UiPagesTest::one_sided_limits_and_size_boundaries() {
    QVERIFY(is_test_value_out_of_range({"3.01", "3", ""}, 0));
    QVERIFY(is_test_value_out_of_range({"-1", "", "0"}, 0));
    QVERIFY(!is_test_value_out_of_range({"0.0", "1", "0"}, 0));
    QVERIFY(!is_test_value_out_of_range({"1.0", "1", "0"}, 0));
    QVERIFY(!is_test_value_out_of_range({"NaN", "1", "0"}, 0));
    QVERIFY(!is_test_value_out_of_range({"Infinity", "1", "0"}, 0));
    QVERIFY(!is_test_value_out_of_range({"2", "1", "0"}, std::numeric_limits<int>::max()));
    QVERIFY(mes_batch_fits(125000, 8));
    QVERIFY(!mes_batch_fits(125001, 8));
    QVERIFY(!mes_batch_fits(1, 0));
    QVERIFY(!mes_batch_fits(std::numeric_limits<qsizetype>::max(), 2));
    QVERIFY(mes_wide_fits(4095, false));
    QVERIFY(!mes_wide_fits(4096, false));
    QVERIFY(mes_wide_fits(3276, true));
    QVERIFY(!mes_wide_fits(3277, true));
    QVERIFY(!mes_wide_fits(std::numeric_limits<qsizetype>::max(), true));
    QVERIFY(expand_test_value_batch_tasks(QStringList(1001, "S"), QVector<TestValueInput>(1000)).isEmpty());
}

void UiPagesTest::stopped_cross_export_skips_unstarted_sns_in_both_views() {
    QTemporaryDir dir;
    auto tasks = three_tasks();
    tasks[1] = tasks[0];
    const QStringList sns{"FIRST", "NOT_STARTED", "LAST"};
    QVector<CrossStationResultRow> rows(sns.size() * tasks.size());
    for (int sn : {0, 2}) {
        const int task = sn == 0 ? 1 : 2;
        auto& row = rows[batch_cross_station_flat_index(sn, tasks.size(), task)];
        row = make_cross_station_final_failure(tasks.at(task), sns.at(sn), task,
                                               QStringLiteral("查询已停止"), 0);
        row.cancelled = true;
        row.test_value = QString::number(11 + sn);
    }
    QVERIFY(!has_filled_cross_station_task(rows, 1, tasks.size()));
    QVERIFY(!has_filled_cross_station_task(rows, 3, tasks.size()));
    for (bool wide : {false, true}) {
        const auto file = dir.filePath(wide ? "wide.xlsx" : "long.xlsx");
        const auto headers = wide ? cross_station_headers_wide(tasks) : cross_station_result_headers();
        auto pending = export_cross_station_table(file, headers, rows, wide, sns, tasks);
        const auto error = pending.result();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QXlsx::Document book(file);
        QVERIFY(book.load());
        QCOMPARE(book.dimension().rowCount(), 3);
        if (wide) {
            QCOMPARE(book.read(1, 3).toString(), QStringLiteral("L1/G1/T0/S0"));
            QCOMPARE(book.read(1, 8).toString(), QStringLiteral("L1/G1/T0/S0_2"));
        }
        QCOMPARE(book.read(2, 1).toString(), QStringLiteral("FIRST"));
        QCOMPARE(book.read(3, 1).toString(), QStringLiteral("LAST"));
        QCOMPARE(book.read(2, wide ? 8 : 7).toString(), QStringLiteral("11"));
        QCOMPARE(book.read(3, wide ? 13 : 7).toString(), QStringLiteral("13"));
    }
}

void UiPagesTest::xlsx_keeps_text_alignment_and_snapshot_after_reset() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MesBatchTableModel model;
    model.reset_task_view("QueryFlexibleLink", flexible_link_headers(0), 2);
    const QString sn = QStringLiteral("00012345678901234567890123456");
    const QString literal = QStringLiteral("=A1+1");
    const QString special = QStringLiteral("  中文<&>\n'双引号\"  ");
    model.update_task_row(0, {{sn, "失败", special}, false, true});
    model.update_task_row(1, {{literal, "关联", "M", "G", "S", "成功", ""}, false, true});
    model.sync_flexible_headers();
    const auto source = model.capture_xlsx_rows();
    const auto headers = model.headers();
    model.clear_table();
    QString error;
    const auto path = dir.filePath(QStringLiteral("批量导出.xlsx"));
    QVERIFY2(XlsxExporter::write_rows(path, headers, 2, source, &error), qPrintable(error));
    QXlsx::Document book(path);
    QVERIFY(book.load());
    QCOMPARE(book.read(1, 6).toString(), QStringLiteral("查询状态"));
    QCOMPARE(book.read(2, 1).toString(), sn);
    QCOMPARE(book.read(2, 6).toString(), QStringLiteral("失败"));
    QCOMPARE(book.read(2, 7).toString(), special);
    QCOMPARE(book.read(3, 1).toString(), literal);
    QCOMPARE(book.read(3, 2).toString(), QStringLiteral("关联"));
}

void UiPagesTest::xlsx_rejects_invalid_output_without_replacing_existing_file() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath("preserve.xlsx"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("original"), 8);
    file.close();
    QString error;
    for (const QString& text : {QString(32768, QLatin1Char('A')), QString(QChar(1))}) {
        QVERIFY(!XlsxExporter::write(file.fileName(), {"A"}, {{{text}}}, &error));
        QVERIFY(!error.isEmpty());
    }
    QVERIFY(!XlsxExporter::write_rows(file.fileName(), {"A"}, 10, [](qsizetype) -> XlsxRow {
        throw std::bad_alloc();
    }, &error));
    QVERIFY(!XlsxExporter::write(file.fileName(), {"A"}, {{{"one", "two"}}}, &error));
    QVERIFY(!XlsxExporter::write_rows(file.fileName(), {"A"}, 1048576,
                                    [](qsizetype) { return XlsxRow{}; }, &error));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("original"));
}

void UiPagesTest::xlsx_stream_preserves_all_rows_and_cell_flags() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("stream.xlsx"));
    const QString large(32767, QChar(0x6d4b));
    QString error;
    constexpr int count = 3000;
    QVERIFY2(XlsxExporter::write_rows(path, {"SN", "读数", "备注"}, count, [&](qsizetype i) {
        return XlsxRow{{QString::number(i), QStringLiteral("1.5"), i == 1 ? large : "ok"},
                       false, {false, true, false}};
    }, &error), qPrintable(error));
    QXlsx::Document book(path);
    QVERIFY(book.load());
    for (int i = 0; i < count; ++i)
        QCOMPARE(book.read(i + 2, 1).toString(), QString::number(i));
    QCOMPARE(book.read(3, 3).toString(), large);
    const auto red = book.cellAt(2, 2);
    QVERIFY(red);
    QCOMPARE(red->format().patternBackgroundColor(), QColor("#FFD6D6"));
}

void UiPagesTest::large_clipboard_ranges_are_bounded_before_reading_cells() {
    class SparseTable final : public QAbstractTableModel {
    public:
        int rowCount(const QModelIndex& = {}) const override { return 100000; }
        int columnCount(const QModelIndex& = {}) const override { return 4099; }
        QVariant data(const QModelIndex& index, int) const override {
            ++reads;
            return QStringLiteral("%1\t%2").arg(index.row()).arg(index.column());
        }
        mutable int reads = 0;
    } model;
    QString error;
    const QItemSelection all(model.index(0, 0), model.index(99999, 4098));
    QVERIFY(table_ranges_to_text(model, all, false, &error).isEmpty());
    QVERIFY(!error.isEmpty());
    QCOMPARE(model.reads, 0);

    QItemSelection sparse(model.index(0, 1), model.index(999, 1));
    sparse.select(model.index(1000, 0), model.index(1000, 999));
    QVERIFY(table_ranges_to_text(model, sparse, true, &error).isEmpty());
    QVERIFY(!error.isEmpty());
    QCOMPARE(model.reads, 0);

    QItemSelection valid(model.index(3, 2), model.index(3, 3));
    valid.select(model.index(4, 2), model.index(4, 2));
    QCOMPARE(table_ranges_to_text(model, valid, false, &error),
             QStringLiteral("3 2\t3 3\n4 2\t"));
    QVERIFY(error.isEmpty());
    QCOMPARE(model.reads, 3);
}

void UiPagesTest::simultaneous_exports_lock_only_the_same_file() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath("同一份报告.xlsx");
    QSemaphore entered;
    QSemaphore proceed;
    auto first = QtConcurrent::run([&] {
        QString error;
        const auto ok = XlsxExporter::write_rows(path, {"SN"}, 1, [&](qsizetype) {
            entered.release();
            proceed.tryAcquire(1, 10000);
            return XlsxRow{{"FIRST"}};
        }, &error);
        return ok && error.isEmpty();
    });
    const bool waiting = entered.tryAcquire(1, 5000);
    QString reason;
    const bool collision = XlsxExporter::write_rows(path, {"SN"}, 1,
        [](qsizetype) { return XlsxRow{{"CONFLICT"}}; }, &reason);
    QString other_error;
    const bool independent = XlsxExporter::write_rows(dir.filePath("独立.xlsx"), {"SN"}, 1,
        [](qsizetype) { return XlsxRow{{"OTHER"}}; }, &other_error);
    proceed.release();
    const bool saved = first.result();
    QVERIFY(waiting && saved);
    QVERIFY(!collision && reason.contains(QStringLiteral("正在导出")));
    QVERIFY2(independent, qPrintable(other_error));
    QVERIFY(!QFile::exists(path + ".datalab.lock"));
    QXlsx::Document book(path);
    QVERIFY(book.load());
    QCOMPARE(book.read(2, 1).toString(), QStringLiteral("FIRST"));
}

void UiPagesTest::long_and_wide_views_preserve_all_measurement_positions() {
    constexpr int width = 10;
    const int requested = qEnvironmentVariableIntValue("DATALAB_MES_STRESS_ROWS");
    const int total = requested > 0 ? requested : 1000;
    QVERIFY(total <= kMesMaxBatchRows && total % width == 0);
    QVector<TestValueInput> items;
    for (int i = 0; i < width; ++i)
        items.append({QStringLiteral("T%1").arg(i), QStringLiteral("S")});
    QStringList sns;
    for (int i = 0; i < total / width; ++i)
        sns.append(QStringLiteral("SN%1").arg(i));
    const auto tasks = expand_test_value_batch_tasks(sns, items);
    QCOMPARE(tasks.size(), total);
    QVector<BatchRow> rows(total);
    MesBatchTableModel model;
    model.reset_task_view("TestValueQuery", batch_headers_for_api("TestValueQuery", {}), total);
    QElapsedTimer clock;
    clock.start();
    ApiResult reply;
    reply.result = true;
    for (int i = total - 1; i >= 0; --i) {
        reply.raw_json["description"] = QString::number(i) + QStringLiteral("}999999}0");
        rows[i] = build_test_value_row(tasks.at(i), reply);
        model.update_task_row(i, rows.at(i));
    }
    model.flush_dirty_rows();
    QCOMPARE(model.rowCount(), total);
    for (int i = 0; i < total; ++i) {
        if (model.index(i, 3).data().toString() != QString::number(i)
            || model.index(i, 0).data().toString() != sns.at(i / width))
            QFAIL(qPrintable(QStringLiteral("Long view row %1 is misaligned").arg(i)));
    }
    const qint64 long_ms = clock.restart();
    model.reset_wide_view(sns, items, true);
    for (int i = total - 1; i >= 0; --i)
        model.update_task_row(i, rows.at(i));
    model.flush_dirty_rows();
    QCOMPARE(model.rowCount(), total / width);
    QCOMPARE(model.columnCount(), 2 + 4 * width);
    for (int i = 0; i < total; ++i) {
        if (model.index(i / width, 2 + 4 * (i % width)).data().toString() != QString::number(i))
            QFAIL(qPrintable(QStringLiteral("Wide view task %1 is misaligned").arg(i)));
    }
    const auto snapshot = model.capture_xlsx_rows();
    model.clear_table();
    QCOMPARE(snapshot(sns.size() - 1).values.at(2 + 4 * (width - 1)), QString::number(total - 1));
    qInfo() << "Verified tasks" << total << "long ms" << long_ms << "wide ms" << clock.elapsed();
}

void UiPagesTest::long_diagnostics_and_labels_share_storage() {
    const int count = qEnvironmentVariableIntValue("DATALAB_MES_STRESS_ROWS") == 1000000 ? 1000 : 50;
    QStringList sns;
    QVector<TestValueInput> items;
    for (int i = 0; i < count; ++i) {
        sns.append(QString::number(i));
        items.append({QStringLiteral("V%1").arg(i), QString(512, QLatin1Char('S'))});
    }
    const auto tasks = expand_test_value_batch_tasks(sns, items);
    MesBatchTableModel model;
    model.reset_wide_view(sns, items, true);
    QVector<BatchRow> rows(tasks.size());
    for (int i = 0; i < count; ++i) {
        const auto diagnostic = QString(2048, QLatin1Char('!')) + sns.at(i);
        for (int j = 0; j < count; ++j) {
            const int flat = i * count + j;
            rows[flat] = build_test_value_failure_row(tasks.at(flat), diagnostic);
            model.update_task_row(flat, rows.at(flat));
            if (rows.at(flat).values.at(2).constData() != rows.at(j).values.at(2).constData())
                QFAIL("Repeated test names were allocated per result");
        }
        const auto first = model.index(i, 5).data().toString();
        const auto last = model.index(i, 5 + 4 * (count - 1)).data().toString();
        QCOMPARE(first, QStringLiteral("失败: ") + diagnostic);
        QVERIFY(first.constData() == last.constData());
    }
    model.flush_dirty_rows();
    qInfo() << "Shared labels and diagnostics across" << rows.size() << "failed rows";
}

void UiPagesTest::virtual_task_table_preserves_identity_order_and_removal() {
    QVector<CrossStationTask> tasks = three_tasks();
    const auto original = tasks;
    auto incoming = original;
    incoming[0].line_name = "l1";
    incoming[1].wip_group = "g2";
    incoming[2].test_item = "t2";
    incoming[2].test_spec = "s2";
    incoming.append({"A/B", "C", "D", "E"});
    incoming.append({"A", "B/C", "D", "E"});
    QCOMPARE(append_unique_cross_station_tasks(tasks, incoming), 2);
    QCOMPARE(tasks.at(0).line_name, QStringLiteral("L1"));
    QCOMPARE(tasks.at(3).line_name, QStringLiteral("A/B"));
    QCOMPARE(tasks.at(4).line_name, QStringLiteral("A"));

    CrossStationTaskTable table(nullptr);
    QAbstractItemModelTester tester(table.model(), QAbstractItemModelTester::FailureReportingMode::QtTest);
    table.set_tasks(tasks);
    table.resize(850, 400);
    table.show();
    QVERIFY(QTest::qWaitForWindowExposed(&table));
    QSignalSpy removed(&table, &CrossStationTaskTable::removeRequested);
    table.setCurrentIndex(table.model()->index(2, 4));
    QTest::keyClick(&table, Qt::Key_Space);
    const auto fourth = table.model()->index(3, 4);
    QTest::mouseClick(table.viewport(), Qt::LeftButton, {}, table.visualRect(fourth).center());
    QCOMPARE(removed.size(), 2);
    QCOMPARE(removed.at(0).first().toInt(), 2);
    QCOMPARE(removed.at(1).first().toInt(), 3);
    QCOMPARE(table.model()->index(1, 2).data().toString(), QStringLiteral("T1"));
    QCOMPARE(table.findChildren<QPushButton*>().size(), 0);
}

void UiPagesTest::profile_roundtrip_and_merge_are_linear_in_task_count() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const int count = qEnvironmentVariableIntValue("DATALAB_MES_STRESS_ROWS") == 1000000 ? 100000 : 500;
    CrossStationProfile input;
    for (int i = 0; i < count; ++i)
        input.tasks.append({"Line", "G1", QStringLiteral("测量%1").arg(i), "1"});
    QString error;
    const auto path = dir.filePath("测试模板.mesxq");
    QVERIFY2(save_cross_station_profile(path, input, &error), qPrintable(error));
    CrossStationProfile reloaded;
    QVERIFY2(load_cross_station_profile(path, &reloaded, &error), qPrintable(error));
    QCOMPARE(input.tasks, reloaded.tasks);
    QElapsedTimer elapsed;
    elapsed.start();
    QCOMPARE(append_unique_cross_station_tasks(reloaded.tasks, input.tasks), 0);
    qInfo() << "Merged" << count << "existing tasks in" << elapsed.elapsed() << "ms";
    MesApiService service(config_);
    PresetRepository repository;
    CrossStationPage single(&service, &repository);
    BatchCrossStationPage batch(&service, &repository);
    QVERIFY2(single.open_profile_file(path, false, &error), qPrintable(error));
    QVERIFY2(batch.open_profile_file(path, false, &error), qPrintable(error));
    for (auto* page : QList<QWidget*>{&single, &batch}) {
        auto* table = page->findChild<CrossStationTaskTable*>();
        QVERIFY(table);
        QCOMPARE(table->model()->rowCount(), count);
        QCOMPARE(table->model()->index(count - 1, 2).data().toString(), input.tasks.last().test_item);
        QCOMPARE(table->findChildren<QPushButton*>().size(), 0);
        emit table->removeRequested(count / 2);
        QCOMPARE(table->model()->rowCount(), count - 1);
        QCOMPARE(table->model()->index(count / 2, 2).data().toString(), input.tasks.at(count / 2 + 1).test_item);
    }
}
