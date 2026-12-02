#include "../mes/md5_signer.h"
#include "../mes/route_filter.h"
#include "../mes/mes_batch_result_builder.h"
#include "../mes/mes_batch_types.h"
#include "../mes/mes_types.h"
#include "../mes/mes_api_service.h"
#include "../mes/result_table_builder.h"
#include "../mes/test_value_input.h"
#include "../mes/preset_text_parser.h"
#include "../mes/preset_repository.h"
#include "../mes/cross_station_result_builder.h"
#include "../mes/cross_station_profile.h"
#include "../mes/xlsx_exporter.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <xlsxdocument.h>

class MesApiTest final : public QObject {
    Q_OBJECT

private slots:
    void md5_matches_csharp_known_vector() {
        QCOMPARE(Md5Signer::sign(QStringLiteral("abc")),
                 QStringLiteral("900150983CD24FB0D6963F7D28E17F72"));
    }

    void test_result_has_twelve_columns() {
        const QVector<QString> row = MesApiService::test_result(
            QStringLiteral("Item"), QStringLiteral("2024-01-01 10:00:00"), true,
            QStringLiteral("Value"), QStringLiteral("V"), QStringLiteral("10"),
            QStringLiteral("0"), true, QStringLiteral("5"),
            QStringLiteral("2024-01-01 10:01:00"), true);
        QCOMPARE(row.size(), 12);
        QCOMPARE(row.at(2), QStringLiteral("I"));
        QCOMPARE(row.at(7), QStringLiteral("0"));
        QCOMPARE(row.at(11), QStringLiteral("0"));
    }

    void test_result_json_escapes_text() {
        const QString json = MesApiService::test_results_json(
            QStringLiteral("Item\"A"), QStringLiteral("start"), false,
            QStringLiteral("Value"), QStringLiteral("V"), QStringLiteral("10"),
            QStringLiteral("0"), false, QStringLiteral("1"),
            QStringLiteral("end"), false, QStringLiteral("bad, value"));
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8(), &error);
        QVERIFY2(document.isArray(), qPrintable(error.errorString()));
        QCOMPARE(document.array().size(), 12);
        QCOMPARE(document.array().at(0).toString(), QStringLiteral("Item\"A"));
        QCOMPARE(document.array().at(9).toString(), QStringLiteral("bad, value"));
    }

    void test_value_query_keeps_empty_spec_position() {
        SnInfo info;
        info.sn = QStringLiteral("SN001");
        info.wip_group = QStringLiteral("GROUP_A");
        QCOMPARE(MesApiService::test_value_routing(
                     info, QStringLiteral("Voltage"), QString{}),
                 QStringLiteral("SN001}GROUP_A}Voltage}}"));
    }

    void test_value_query_uses_returned_sn_and_user_group() {
        SnInfo info;
        info.sn = QStringLiteral("INNER_A");
        info.wip_group = QStringLiteral("M13_RNS");
        QCOMPARE(MesApiService::test_value_routing(
                     info, QStringLiteral("Voltage"), QStringLiteral("Voltage")),
                 QStringLiteral("INNER_A}M13_RNS}Voltage}Voltage}"));
    }

    void direct_test_value_info_uses_input_sn_and_wip_group() {
        const SnInfo info = make_direct_test_value_info(
            QStringLiteral("INNER_SN_01"), QStringLiteral("M13_RNS"));
        QCOMPARE(info.sn, QStringLiteral("INNER_SN_01"));
        QCOMPARE(info.wip_group, QStringLiteral("M13_RNS"));
        QCOMPARE(MesApiService::test_value_routing(
                     info, QStringLiteral("Voltage"), QStringLiteral("Voltage_High")),
                 QStringLiteral("INNER_SN_01}M13_RNS}Voltage}Voltage_High}"));
    }

    void post_body_adds_csharp_return_fix_info() {
        const QJsonObject body{
            {QStringLiteral("factory"), QStringLiteral("WJ7")},
            {QStringLiteral("testType"), QStringLiteral("TEST_VALUE_QUERY")},
            {QStringLiteral("routingData"),
             QStringLiteral("INNER_A}M13_RNS}Voltage}Voltage}")},
            {QStringLiteral("testData"), QJsonArray{}}
        };
        const QJsonObject normalized = MesApiService::post_body_with_defaults(body);
        QCOMPARE(normalized.value(QStringLiteral("ReturnFixInfo")).toString(),
                 QStringLiteral("1"));
        QCOMPARE(normalized.size(), 5);
    }

    void xlsx_export_writes_one_row_per_input() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("batch.xlsx"));
        QVector<XlsxRow> rows;
        rows.append({QStringList{QStringLiteral("SN001"), QStringLiteral("成功")}, true});
        rows.append({QStringList{QStringLiteral("SN002"), QStringLiteral("失败"),
                                 QStringLiteral("network error")}, false});
        QString error;
        QVERIFY2(XlsxExporter::write(path,
                                     {QStringLiteral("输入内容"), QStringLiteral("查询状态"),
                                      QStringLiteral("错误信息")},
                                     rows, &error),
                 qPrintable(error));
        QVERIFY(QFileInfo::exists(path));
        QVERIFY(QFileInfo(path).size() > 0);
    }

    void get_sn_info_builds_key_value_table() {
        ApiResult result;
        result.result = true;
        result.raw_json = QJsonObject{
            {QStringLiteral("result"), QStringLiteral("OK")},
            {QStringLiteral("description"), QJsonObject{
                {QStringLiteral("SN"), QStringLiteral("SN001")},
                {QStringLiteral("MO"), QStringLiteral("MO001")},
                {QStringLiteral("Model"), QStringLiteral("MODEL_A")},
                {QStringLiteral("Wip Line"), QStringLiteral("L01")}
            }}
        };
        const ResultTableModel model = build_result_table(QStringLiteral("GetSnInfo"), result);
        QCOMPARE(model.columns.size(), 2);
        QCOMPARE(model.columns.at(0), QStringLiteral("字段"));
        QVERIFY(model.rows.size() >= 4);
        QCOMPARE(model.rows.at(0).at(0), QStringLiteral("SN"));
        QCOMPARE(model.rows.at(0).at(1), QStringLiteral("SN001"));
    }

    void query_mo_list_builds_message_table() {
        ApiResult result;
        result.result = true;
        result.raw_json = QJsonObject{
            {QStringLiteral("Result"), QStringLiteral("OK")},
            {QStringLiteral("Message"), QJsonArray{
                QJsonObject{{QStringLiteral("MO_NUMBER"), QStringLiteral("1")},
                            {QStringLiteral("MODEL_NAME"), QStringLiteral("A")}},
                QJsonObject{{QStringLiteral("MO_NUMBER"), QStringLiteral("2")},
                            {QStringLiteral("MODEL_NAME"), QStringLiteral("B")}}
            }}
        };
        const ResultTableModel model = build_result_table(QStringLiteral("QueryMOList"), result);
        QCOMPARE(model.rows.size(), 2);
        QVERIFY(model.columns.contains(QStringLiteral("MO_NUMBER")));
        QVERIFY(model.columns.contains(QStringLiteral("MODEL_NAME")));
    }

    void get_sn_route_info_splits_groups() {
        ApiResult result;
        result.result = true;
        result.raw_json = QJsonObject{
            {QStringLiteral("result"), QStringLiteral("OK")},
            {QStringLiteral("description"),
             QStringLiteral("ICT;2024-01-01 10:00:00;}FCT;2024-01-01 11:00:00;}")}
        };
        const ResultTableModel model =
            build_result_table(QStringLiteral("GetSnRouteInfo"), result);
        QCOMPARE(model.columns.size(), 2);
        QCOMPARE(model.rows.size(), 2);
        QCOMPARE(model.rows.at(0).at(0), QStringLiteral("ICT"));
        QCOMPARE(model.rows.at(1).at(0), QStringLiteral("FCT"));
    }

    void test_value_input_reads_dual_column_row() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("single_column.xlsx"));
        QXlsx::Document document;
        document.write(1, 1, QStringLiteral("Voltage"));
        document.write(1, 2, QStringLiteral("Voltage_High"));
        QVERIFY(document.saveAs(path));

        QString error;
        const QVector<TestValueInput> inputs = read_test_value_inputs(path, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(inputs.size(), 1);
        QCOMPARE(inputs.at(0).test_spec, QStringLiteral("Voltage_High"));
    }

    void test_value_input_pair_mode_keeps_rows_paired() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("paired.xlsx"));
        QXlsx::Document document;
        document.write(1, 1, QStringLiteral("Voltage"));
        document.write(1, 2, QStringLiteral("Voltage_High"));
        document.write(2, 1, QStringLiteral("Voltage"));
        document.write(2, 2, QStringLiteral("Voltage_Low"));
        QVERIFY(document.saveAs(path));

        QString error;
        const QVector<TestValueInput> inputs = read_test_value_inputs(path, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(inputs.size(), 2);
        QCOMPARE(inputs.at(0).test_spec, QStringLiteral("Voltage_High"));
        QCOMPARE(inputs.at(1).test_spec, QStringLiteral("Voltage_Low"));
    }

    void test_value_input_pair_mode_rejects_empty_spec() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("invalid.xlsx"));
        QXlsx::Document document;
        document.write(1, 1, QStringLiteral("Voltage"));
        document.write(1, 2, QString{});
        QVERIFY(document.saveAs(path));

        QString error;
        QVERIFY(read_test_value_inputs(path, &error).isEmpty());
        QVERIFY(error.contains(QStringLiteral("TestSpec")));
    }

    void test_value_input_pair_mode_rejects_single_column_file() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("single_column.xlsx"));
        QXlsx::Document document;
        document.write(1, 1, QStringLiteral("Voltage"));
        QVERIFY(document.saveAs(path));

        QString error;
        QVERIFY(read_test_value_inputs(path, &error).isEmpty());
        QVERIFY(error.contains(QStringLiteral("两列模式")));
    }

    void query_flexible_link_builds_flex_table() {
        ApiResult result;
        result.result = true;
        result.raw_json = QJsonObject{
            {QStringLiteral("result"), QStringLiteral("OK")},
            {QStringLiteral("description"), QJsonObject{
                {QStringLiteral("FlexSNinfo"), QJsonArray{
                    QJsonObject{{QStringLiteral("SN"), QStringLiteral("A")},
                                {QStringLiteral("Model"), QStringLiteral("M1")}}
                }}
            }}
        };
        const ResultTableModel model =
            build_result_table(QStringLiteral("QueryFlexibleLink"), result);
        QCOMPARE(model.rows.size(), 1);
        QVERIFY(model.columns.contains(QStringLiteral("SN")));
    }

    void batch_test_value_row_uses_merged_test_item_column() {
        BatchTask task;
        task.input_sn = QStringLiteral("SN001");
        task.test_item = {QStringLiteral("Voltage"), QStringLiteral("Voltage")};
        ApiResult result;
        result.result = true;
        result.raw_json = QJsonObject{
            {QStringLiteral("description"), QStringLiteral("3.3}5}0}")}
        };
        const BatchRow row = build_test_value_row(task, result);
        QCOMPARE(row.values.size(), 8);
        QCOMPARE(row.values.at(1), QString());
        QCOMPARE(row.values.at(2), QStringLiteral("Voltage"));
        QCOMPARE(row.values.at(3), QStringLiteral("3.3"));
        QVERIFY(!row.out_of_range);
    }

    void batch_test_value_row_dual_spec_has_eight_columns() {
        BatchTask task;
        task.input_sn = QStringLiteral("SN001");
        task.test_item = {QStringLiteral("Voltage"), QStringLiteral("Voltage_High")};
        ApiResult result;
        result.result = true;
        result.raw_json = QJsonObject{
            {QStringLiteral("description"), QStringLiteral("6}5}0}")}
        };
        const BatchRow row = build_test_value_row(task, result);
        QCOMPARE(row.values.size(), 8);
        QCOMPARE(row.values.at(2), QStringLiteral("Voltage/Voltage_High"));
        QCOMPARE(row.values.at(3), QStringLiteral("6"));
        QVERIFY(row.out_of_range);
    }

    void batch_test_value_out_of_range_uses_merged_column_layout() {
        QStringList row{
            QStringLiteral("SN001"), QString(),
            QStringLiteral("Voltage/Voltage_High"),
            QStringLiteral("6"), QStringLiteral("5"), QStringLiteral("0"),
            QStringLiteral("成功"), QString{}};
        QVERIFY(is_test_value_out_of_range(row, 3));
        row[3] = QStringLiteral("3.3");
        QVERIFY(!is_test_value_out_of_range(row, 3));
    }

    void expand_test_value_batch_tasks_assigns_sequential_indices() {
        const QStringList sns{QStringLiteral("A"), QStringLiteral("B")};
        const QVector<TestValueInput> items{
            {QStringLiteral("T1"), QStringLiteral("S1")},
            {QStringLiteral("T2"), QStringLiteral("S2")},
        };
        const QVector<BatchTask> tasks = expand_test_value_batch_tasks(sns, items);
        QCOMPARE(tasks.size(), 4);
        QCOMPARE(tasks.at(0).index, 0);
        QCOMPARE(tasks.at(1).index, 1);
        QCOMPARE(tasks.at(2).index, 2);
        QCOMPARE(tasks.at(3).index, 3);
        QCOMPARE(tasks.at(2).input_sn, QStringLiteral("B"));
        QCOMPARE(tasks.at(3).test_item.test_item, QStringLiteral("T2"));
    }

    void expand_sn_batch_tasks_assigns_sequential_indices() {
        const QStringList sns{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")};
        const QVector<BatchTask> tasks = expand_sn_batch_tasks(sns);
        QCOMPARE(tasks.size(), 3);
        QCOMPARE(tasks.at(1).index, 1);
        QCOMPARE(tasks.at(1).input_sn, QStringLiteral("B"));
    }

    void batch_headers_test_value_wide_uses_item_prefix() {
        const QVector<TestValueInput> items{
            {QStringLiteral("Voltage"), QStringLiteral("Voltage")},
            {QStringLiteral("Current"), QStringLiteral("Current")},
        };
        const QStringList headers = batch_headers_test_value_wide(items);
        QCOMPARE(headers.size(), 9);
        QCOMPARE(headers.at(0), QStringLiteral("输入SN"));
        QCOMPARE(headers.at(1), QStringLiteral("Voltage"));
        QCOMPARE(headers.at(4), QStringLiteral("Voltage_状态"));
        QCOMPARE(headers.at(5), QStringLiteral("Current"));
    }

    void batch_headers_test_value_wide_shows_dual_spec_prefix() {
        const QVector<TestValueInput> items{
            {QStringLiteral("Voltage"), QStringLiteral("Voltage_High")},
        };
        const QStringList headers = batch_headers_test_value_wide(items);
        QCOMPARE(headers.at(1), QStringLiteral("Voltage/Voltage_High"));
    }

    void pivot_test_value_wide_maps_task_index_to_columns() {
        const QStringList sns{QStringLiteral("SN001"), QStringLiteral("SN002")};
        const QVector<TestValueInput> items{
            {QStringLiteral("Voltage"), QStringLiteral("Voltage")},
            {QStringLiteral("Current"), QStringLiteral("Current")},
        };
        QVector<BatchRow> task_rows(4);
        task_rows[0].filled = true;
        task_rows[0].values = {QStringLiteral("SN001"), QStringLiteral("Voltage"),
                               QStringLiteral("3.3"), QStringLiteral("5"),
                               QStringLiteral("0"), QStringLiteral("成功"), QString{}};
        task_rows[1].filled = true;
        task_rows[1].values = {QStringLiteral("SN001"), QStringLiteral("Current"),
                               QStringLiteral("1.2"), QStringLiteral("2"),
                               QStringLiteral("0"), QStringLiteral("成功"), QString{}};
        task_rows[2].filled = true;
        task_rows[2].values = {QStringLiteral("SN002"), QStringLiteral("Voltage"),
                               QStringLiteral("6.0"), QStringLiteral("5"),
                               QStringLiteral("0"), QStringLiteral("成功"), QString{}};
        task_rows[2].out_of_range = true;
        task_rows[3].filled = true;
        task_rows[3].values = {QStringLiteral("SN002"), QStringLiteral("Current"),
                               QStringLiteral("0.9"), QStringLiteral("2"),
                               QStringLiteral("0"), QStringLiteral("失败"),
                               QStringLiteral("timeout")};

        const TestValueWideView view = pivot_test_value_wide(sns, items, task_rows);
        QCOMPARE(view.rows.size(), 2);
        QCOMPARE(view.rows.at(0).size(), 9);
        QCOMPARE(view.rows.at(0).at(1), QStringLiteral("3.3"));
        QCOMPARE(view.rows.at(1).at(1), QStringLiteral("6.0"));
        QCOMPARE(view.rows.at(1).at(8), QStringLiteral("失败: timeout"));
        QVERIFY(view.cell_out_of_range.at(1).at(1));
        QVERIFY(!view.cell_out_of_range.at(0).at(1));
    }

    void route_filter_picks_latest_pass_within_range() {
        const QString description =
            QStringLiteral("S4_SLO_TEST;2024/01/01 08:00:00;}S4_SLO_TEST;2024/01/02 12:30:00;}"
                           "OTHER;2024/01/02 15:00:00;}");
        const QDateTime start =
            QDateTime::fromString(QStringLiteral("2024-01-01 00:00:00"),
                                  QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const QDateTime end =
            QDateTime::fromString(QStringLiteral("2024-01-02 23:59:59"),
                                  QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const RouteFilterResult filtered =
            filter_route_for_wip_group(description, QStringLiteral("S4_SLO_TEST"), start, end);
        QVERIFY(filtered.matched);
        QCOMPARE(filtered.pass_time_text, QStringLiteral("2024/01/02 12:30:00"));
    }

    void route_filter_rejects_out_of_range_and_group_mismatch() {
        const QString description =
            QStringLiteral("S4_SLO_TEST;2024/01/01 08:00:00;}OTHER;2024/01/02 12:00:00;}");
        const QDateTime start =
            QDateTime::fromString(QStringLiteral("2024-01-02 00:00:00"),
                                  QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const QDateTime end =
            QDateTime::fromString(QStringLiteral("2024-01-02 23:59:59"),
                                  QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        RouteFilterResult filtered =
            filter_route_for_wip_group(description, QStringLiteral("S4_SLO_TEST"), start, end);
        QVERIFY(!filtered.matched);
        filtered = filter_route_for_wip_group(description, QStringLiteral("OTHER"), start, end);
        QVERIFY(filtered.matched);
        QCOMPARE(filtered.pass_time_text, QStringLiteral("2024/01/02 12:00:00"));
    }

    void lookup_latest_pass_time_picks_latest_without_range() {
        const QString description =
            QStringLiteral("S4_SLO_TEST;2024/01/01 08:00:00;}S4_SLO_TEST;2024/01/02 12:30:00;}");
        const RouteFilterResult looked_up =
            lookup_latest_pass_time_for_wip_group(description, QStringLiteral("S4_SLO_TEST"));
        QVERIFY(looked_up.matched);
        QCOMPARE(looked_up.pass_time_text, QStringLiteral("2024/01/02 12:30:00"));
    }

    void lookup_latest_pass_time_returns_empty_when_group_missing() {
        const QString description =
            QStringLiteral("OTHER;2024/01/02 12:00:00;}");
        const RouteFilterResult looked_up =
            lookup_latest_pass_time_for_wip_group(description, QStringLiteral("S4_SLO_TEST"));
        QVERIFY(!looked_up.matched);
    }

    void batch_headers_time_range_test_value_includes_route_time() {
        const QStringList headers = batch_headers_for_api(
            QStringLiteral("TimeRangeTestValueQuery"), {});
        QCOMPARE(headers.at(1), QStringLiteral("过站时间"));
        QCOMPARE(headers.at(2), QStringLiteral("TestItem/TestSpec"));
    }

    void build_time_range_test_value_row_writes_route_pass_time() {
        BatchTask task;
        task.input_sn = QStringLiteral("SN001");
        task.route_pass_time = QStringLiteral("2024/01/02 12:30:00");
        task.test_item = {QStringLiteral("Voltage"), QStringLiteral("Voltage")};
        ApiResult result;
        result.result = true;
        result.raw_json = QJsonObject{
            {QStringLiteral("description"), QStringLiteral("3.3}5}0}")}
        };
        const BatchRow row = build_time_range_test_value_row(task, result);
        QCOMPARE(row.values.size(), 8);
        QCOMPARE(row.values.at(1), task.route_pass_time);
        QCOMPARE(row.values.at(2), QStringLiteral("Voltage"));
        QCOMPARE(row.values.at(3), QStringLiteral("3.3"));
        QVERIFY(!row.out_of_range);
    }

    void batch_headers_test_value_wide_with_route_time() {
        const QVector<TestValueInput> items{
            {QStringLiteral("Voltage"), QStringLiteral("Voltage")},
        };
        const QStringList headers = batch_headers_test_value_wide(items, true);
        QCOMPARE(headers.size(), 6);
        QCOMPARE(headers.at(0), QStringLiteral("输入SN"));
        QCOMPARE(headers.at(1), QStringLiteral("过站时间"));
        QCOMPARE(headers.at(2), QStringLiteral("Voltage"));
    }

    void routing_update_shows_status_table() {
        ApiResult result;
        result.result = false;
        result.http_status = 200;
        result.fail_description = QStringLiteral("途程检查失败");
        result.raw_json = QJsonObject{
            {QStringLiteral("result"), QStringLiteral("FAIL")},
            {QStringLiteral("description"), QStringLiteral("途程检查失败")}
        };
        const ResultTableModel model =
            build_result_table(QStringLiteral("RoutingUpdate"), result);
        QCOMPARE(model.columns.at(0), QStringLiteral("字段"));
        QVERIFY(model.rows.size() >= 2);
    }

    void preset_text_parser_paired_lines_match_by_index() {
        QString error;
        const PresetTextParseResult paired = parse_test_value_paired_lines(
            QStringLiteral("Load Setup\nLoad Setup"),
            QStringLiteral("Shaft Entry Temp\nAxis 5 Current Position"),
            &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(paired.items.size(), 2);
        QCOMPARE(paired.items.at(0).test_item, QStringLiteral("Load Setup"));
        QCOMPARE(paired.items.at(0).test_spec, QStringLiteral("Shaft Entry Temp"));
        QCOMPARE(paired.items.at(1).test_spec, QStringLiteral("Axis 5 Current Position"));

        const PresetTextParseResult mismatch = parse_test_value_paired_lines(
            QStringLiteral("A\nB"), QStringLiteral("A_spec"), &error);
        QVERIFY(mismatch.items.isEmpty());
        QVERIFY(error.contains(QStringLiteral("行数不一致")));
    }

    void preset_text_parser_requires_dual_columns() {
        QString error;
        const PresetTextParseResult invalid = parse_test_value_text(
            QStringLiteral("Voltage\nCurrent"), &error);
        QVERIFY(invalid.items.isEmpty());
        QVERIFY(error.contains(QStringLiteral("一列")));

        const PresetTextParseResult dual = parse_test_value_text(
            QStringLiteral("TestItem\tTestSpec\nVoltage\tVoltage_High"), &error);
        QCOMPARE(dual.items.size(), 1);
        QCOMPARE(dual.items.first().test_spec, QStringLiteral("Voltage_High"));
    }

    void preset_text_parser_splits_excel_two_column_paste() {
        QString error;
        const PresetTextParseResult gap_column = parse_test_value_text(
            QStringLiteral("Load Setup\t\tShaft Entry Temp"), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(gap_column.items.size(), 1);
        QCOMPARE(gap_column.items.first().test_item, QStringLiteral("Load Setup"));
        QCOMPARE(gap_column.items.first().test_spec, QStringLiteral("Shaft Entry Temp"));

        const PresetTextParseResult quoted = parse_test_value_text(
            QStringLiteral("\"Load Setup\",\"Shaft Entry Temp\""), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(quoted.items.size(), 1);
        QCOMPARE(quoted.items.first().test_spec, QStringLiteral("Shaft Entry Temp"));

        const PresetTextParseResult multiline = parse_test_value_text(
            QStringLiteral("Load Setup\tShaft Entry Temp\n"
                           "Load Setup\tAxis 5 Current Position"),
            &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(multiline.items.size(), 2);
    }

    void parse_name_list_text_supports_multiline_and_headers() {
        QString error;
        const NameListParseResult parsed = parse_name_list_text(
            QStringLiteral("WipGroup\nM13_RNS\nM13_FINAL\nM13_RNS"), &error);
        QCOMPARE(parsed.names.size(), 2);
        QCOMPARE(parsed.skipped_duplicates, 1);
        QCOMPARE(parsed.names.at(0), QStringLiteral("M13_RNS"));
    }

    void preset_repository_append_groups_skips_duplicates() {
        QTemporaryDir temp_dir;
        QVERIFY(temp_dir.isValid());

        PresetRepository test_repo;
        const QString db_path = temp_dir.path() + QStringLiteral("/test_groups.db");
        QString error;
        QVERIFY(test_repo.open_at(db_path, &error));

        qint64 line_id = 0;
        QVERIFY(test_repo.insert_line(QStringLiteral("M13"), &line_id, &error));

        int skipped = 0;
        QVERIFY(test_repo.append_groups(
            line_id,
            {QStringLiteral("M13_RNS"), QStringLiteral("M13_FINAL"), QStringLiteral("M13_RNS")},
            &skipped, &error));
        QCOMPARE(test_repo.list_groups(line_id).size(), 2);
        QCOMPARE(skipped, 1);
    }

    void preset_repository_crud_and_unique_constraints() {
        QTemporaryDir temp_dir;
        QVERIFY(temp_dir.isValid());

        PresetRepository test_repo;
        const QString db_path = temp_dir.path() + QStringLiteral("/test.db");
        QString error;
        QVERIFY(test_repo.open_at(db_path, &error));

        qint64 line_id = 0;
        QVERIFY(test_repo.insert_line(QStringLiteral("M13"), &line_id, &error));

        qint64 group_id = 0;
        QVERIFY(test_repo.insert_group(line_id, QStringLiteral("M13_RNS"), &group_id, &error));

        QVector<PresetTestItem> items;
        PresetTestItem item;
        item.test_item = QStringLiteral("Voltage");
        item.test_spec = QStringLiteral("Voltage");
        items.append(item);
        int skipped = 0;
        QVERIFY(test_repo.append_items(group_id, items, &skipped, &error));
        QCOMPARE(test_repo.list_items(group_id).size(), 1);
        QVERIFY(test_repo.append_items(group_id, items, &skipped, &error));
        QCOMPARE(skipped, 1);

        QVERIFY(test_repo.delete_group(group_id, &error));
        QCOMPARE(test_repo.list_groups(line_id).size(), 0);
    }

    void cross_station_result_headers_has_thirteen_columns() {
        const QStringList headers = cross_station_result_headers();
        QCOMPARE(headers.size(), 13);
        QCOMPARE(headers.at(0), QStringLiteral("输入SN"));
        QCOMPARE(headers.at(1), QStringLiteral("过站时间"));
        QCOMPARE(headers.at(11), QStringLiteral("查询路径"));
    }

    void extract_flex_sn_list_deduplicates_case_insensitively() {
        const QVariantList links{
            QVariantMap{
                {QStringLiteral("SN"), QStringLiteral("SN_A")},
                {QStringLiteral("Model"), QStringLiteral("M1")},
            },
            QVariantMap{
                {QStringLiteral("SN"), QStringLiteral("sn_a")},
                {QStringLiteral("Model"), QStringLiteral("M2")},
            },
            QVariantMap{
                {QStringLiteral("SN"), QStringLiteral("SN_B")},
                {QStringLiteral("Model"), QStringLiteral("M3")},
            },
        };
        const QStringList sns = extract_flex_sn_list(links);
        QCOMPARE(sns.size(), 2);
        QCOMPARE(sns.at(0), QStringLiteral("SN_A"));
        QCOMPARE(sns.at(1), QStringLiteral("SN_B"));
    }

    void cross_station_final_failure_waits_for_flex_attempts() {
        CrossStationTask task{
            QStringLiteral("M13"),
            QStringLiteral("M13_RNS"),
            QStringLiteral("Voltage"),
            QStringLiteral("Voltage"),
        };
        const CrossStationResultRow row = make_cross_station_final_failure(
            task, QStringLiteral("INPUT_SN"), 0, QStringLiteral("无测试数据"), 3);
        QCOMPARE(row.status, CrossStationRowStatus::Failed);
        QVERIFY(row.error_message.contains(QStringLiteral("已尝试 3 个关联 SN")));
        const QStringList values = cross_station_row_values(row);
        QCOMPARE(values.at(9), QStringLiteral("失败"));
    }

    void normalized_test_spec_returns_trimmed_spec_only() {
        QCOMPARE(normalized_test_spec(QStringLiteral("Voltage"), QString{}), QString{});
        QCOMPARE(normalized_test_spec(QStringLiteral("Voltage"), QStringLiteral("  Voltage_High  ")),
                 QStringLiteral("Voltage_High"));
    }

    void cross_station_task_deduplication_is_case_insensitive() {
        const CrossStationTask first{
            QStringLiteral("M13"),
            QStringLiteral("M13_RNS"),
            QStringLiteral("Voltage"),
            QStringLiteral("Voltage"),
        };
        const CrossStationTask second{
            QStringLiteral("m13"),
            QStringLiteral("m13_rns"),
            QStringLiteral("voltage"),
            QStringLiteral("voltage"),
        };
        QVERIFY(cross_station_task_key_equal(first, second));
    }

    void cross_station_profile_roundtrip() {
        QTemporaryDir temp_dir;
        QVERIFY(temp_dir.isValid());
        const QString path = temp_dir.path() + QStringLiteral("/test.mesxq");
        CrossStationProfile profile;
        profile.tasks.append(
            {QStringLiteral("M13"), QStringLiteral("M13_RNS"), QStringLiteral("Voltage"),
             QStringLiteral("Voltage")});
        QString error;
        QVERIFY(save_cross_station_profile(path, profile, &error));
        CrossStationProfile loaded;
        QVERIFY(load_cross_station_profile(path, &loaded, &error));
        QCOMPARE(loaded.tasks.size(), 1);
        QCOMPARE(loaded.tasks.first().test_item, QStringLiteral("Voltage"));
    }

    void cross_station_profile_rejects_invalid_format() {
        QTemporaryDir temp_dir;
        QVERIFY(temp_dir.isValid());
        const QString path = temp_dir.path() + QStringLiteral("/bad.mesxq");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"format\":\"Other\",\"version\":1,\"tasks\":[]}");
        file.close();
        CrossStationProfile loaded;
        QString error;
        QVERIFY(!load_cross_station_profile(path, &loaded, &error));
    }

    void cross_station_profile_supports_chinese_task_names() {
        QTemporaryDir temp_dir;
        QVERIFY(temp_dir.isValid());
        const QString path = temp_dir.path() + QStringLiteral("/中文方案.mesxq");
        CrossStationProfile profile;
        profile.tasks.append(
            {QStringLiteral("十三线"), QStringLiteral("终检组"), QStringLiteral("电压"),
             QStringLiteral("电压")});
        QString error;
        QVERIFY(save_cross_station_profile(path, profile, &error));
        CrossStationProfile loaded;
        QVERIFY(load_cross_station_profile(path, &loaded, &error));
        QCOMPARE(loaded.tasks.first().line_name, QStringLiteral("十三线"));
    }
};

#include "test_mes_api.moc"
