#include "application/mes/mes_table_adapter.h"

#include <QtTest>
#include <limits>

using datalab::application::MesTableImportRequest;
using datalab::application::materialize_mes_batch_table;

class MesTableAdapterTest final : public QObject {
    Q_OBJECT

private slots:
    void materializesBatchRowsWithContract();
    void rejectsEmptyHeaders();
    void slimWideTestValueQueryKeepsValueColumnsOnly();
    void slimWideTimeRangeKeepsRouteTimeAndTwoValues();
    void slimLongFormatDropsStatusColumns();
    void slimLongTestValueQueryKeepsRouteTime();
    void getSnInfoImportNotSlimmed();
    void slimDisabledKeepsAllColumns();
    void preservesMeasurementNamesAndValidatesWideGroups();
    void disambiguatesMeasurementColumnsWithoutMovingValues();
    void projectsOnlyRequiredColumnsAndRenumbersCompletedRows();
    void rejectsOversizedShapesBeforeReadingRows();
    void boundsExpandedUtf8BeforePublishingRows();
    void cancellationDiscardsPartialResults();
};

void MesTableAdapterTest::materializesBatchRowsWithContract() {
    MesTableImportRequest request;
    request.headers = {"输入SN", "测试参数值"};
    request.rows = {{"SN001", "1.23"}};
    request.api_name = "TestValueQuery";

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.size(), 3U);
    QCOMPARE(result.table->columns[0], "序号");
    QCOMPARE(result.table->columns[1], "输入SN");
    QCOMPARE(result.table->columns[2], "测试参数值");
    QCOMPARE(result.table->rows.size(), 1U);
    QCOMPARE(result.table->rows[0][0], "1");
    QCOMPARE(result.table->import_metadata.provider_id, "mes_batch");
    QCOMPARE(result.table->import_metadata.source_object, "TestValueQuery");
    QCOMPARE(result.table->import_metadata.filter_summary,
             std::string("TestValueQuery; slim_test_value_v1"));
    QVERIFY(result.table->row_ids.size() == 1U);
    QVERIFY(result.table->column_types.size() == 3U);
}

void MesTableAdapterTest::rejectsEmptyHeaders() {
    MesTableImportRequest request;
    request.rows = {{"SN001"}};
    request.api_name = "GetSnInfo";

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(!result.table.has_value());
    QVERIFY(!result.error_message.empty());
}

void MesTableAdapterTest::slimWideTestValueQueryKeepsValueColumnsOnly() {
    MesTableImportRequest request;
    request.api_name = "TestValueQuery";
    request.headers = {
        "输入SN", "ItemA", "ItemA_上限", "ItemA_下限", "ItemA_状态"};
    request.rows = {{"SN001", "1.1", "2.0", "0.5", "成功"}};

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.size(), 3U);
    QCOMPARE(result.table->columns[0], "序号");
    QCOMPARE(result.table->columns[1], "输入SN");
    QCOMPARE(result.table->columns[2], "ItemA");
    QCOMPARE(result.table->rows[0][0], "1");
    QCOMPARE(result.table->rows[0][1], "SN001");
    QCOMPARE(result.table->rows[0][2], "1.1");
}

void MesTableAdapterTest::slimWideTimeRangeKeepsRouteTimeAndTwoValues() {
    MesTableImportRequest request;
    request.api_name = "TimeRangeTestValueQuery";
    request.headers = {
        "输入SN", "过站时间",
        "A/A", "A/A_上限", "A/A_下限", "A/A_状态",
        "B/B", "B/B_上限", "B/B_下限", "B/B_状态"};
    request.rows = {{
        "SN001", "2026-01-01 10:00:00",
        "1.0", "2.0", "0.0", "成功",
        "3.3", "4.0", "2.0", "成功"}};

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.size(), 5U);
    QCOMPARE(result.table->columns[0], "序号");
    QCOMPARE(result.table->columns[1], "输入SN");
    QCOMPARE(result.table->columns[2], "过站时间");
    QCOMPARE(result.table->columns[3], "A/A");
    QCOMPARE(result.table->columns[4], "B/B");
    QCOMPARE(result.table->rows[0][2], "2026-01-01 10:00:00");
    QCOMPARE(result.table->rows[0][3], "1.0");
    QCOMPARE(result.table->rows[0][4], "3.3");
}

void MesTableAdapterTest::slimLongFormatDropsStatusColumns() {
    MesTableImportRequest request;
    request.api_name = "TimeRangeTestValueQuery";
    request.headers = {
        "输入SN", "过站时间", "TestItem/TestSpec", "测试参数值",
        "上限", "下限", "查询状态", "错误信息"};
    request.rows = {{
        "SN001", "2026-01-01", "Voltage/High", "3.3",
        "5.0", "1.0", "成功", ""}};

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.size(), 5U);
    QCOMPARE(result.table->columns[0], "序号");
    QCOMPARE(result.table->columns[1], "输入SN");
    QCOMPARE(result.table->columns[2], "过站时间");
    QCOMPARE(result.table->columns[3], "TestItem/TestSpec");
    QCOMPARE(result.table->columns[4], "测试参数值");
    QCOMPARE(result.table->rows[0][4], "3.3");
}

void MesTableAdapterTest::slimLongTestValueQueryKeepsRouteTime() {
    MesTableImportRequest request;
    request.api_name = "TestValueQuery";
    request.headers = {
        "输入SN", "过站时间", "TestItem/TestSpec", "测试参数值",
        "上限", "下限", "查询状态", "错误信息"};
    request.rows = {{
        "SN001", "2026-01-01 10:00:00", "Voltage/High", "3.3",
        "5.0", "1.0", "成功", ""}};

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.size(), 5U);
    QCOMPARE(result.table->columns[2], "过站时间");
    QCOMPARE(result.table->rows[0][2], "2026-01-01 10:00:00");
    QCOMPARE(result.table->rows[0][4], "3.3");
}

void MesTableAdapterTest::getSnInfoImportNotSlimmed() {
    MesTableImportRequest request;
    request.api_name = "GetSnInfo";
    request.headers = {"输入内容", "SN", "查询状态", "错误信息"};
    request.rows = {{"IN001", "SN001", "成功", ""}};

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.size(), 4U);
    QCOMPARE(result.table->import_metadata.filter_summary, "GetSnInfo");
}

void MesTableAdapterTest::slimDisabledKeepsAllColumns() {
    MesTableImportRequest request;
    request.api_name = "TestValueQuery";
    request.slim_test_value_import = false;
    request.headers = {
        "输入SN", "ItemA", "ItemA_上限", "ItemA_下限", "ItemA_状态"};
    request.rows = {{"SN001", "1.1", "2.0", "0.5", "成功"}};

    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.size(), 5U);
    QCOMPARE(result.table->import_metadata.filter_summary, "TestValueQuery");
}

void MesTableAdapterTest::preservesMeasurementNamesAndValidatesWideGroups() {
    MesTableImportRequest request;
    request.api_name = "TestValueQuery";
    request.headers = {"输入SN", "过站时间", "功率_状态", "功率_状态_上限",
                       "功率_状态_下限", "功率_状态_状态"};
    request.rows = {{"SN", "T", "3.5", "10", "1", "成功"}};
    auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.back(), std::string("功率_状态"));
    QCOMPARE(result.table->rows.at(0).back(), std::string("3.5"));
    std::swap(request.headers[3], request.headers[4]);
    QVERIFY(!materialize_mes_batch_table(request).table);

    request.api_name = "BatchCrossStationQuery";
    request.headers = {"输入SN", "电压_上限_过站时间", "电压_上限", "电压_上限_上限",
                       "电压_上限_下限", "电压_上限_状态"};
    result = materialize_mes_batch_table(request);
    QVERIFY(result.table.has_value());
    QCOMPARE(result.table->columns.back(), std::string("电压_上限"));
    QCOMPARE(result.table->rows.at(0).back(), std::string("3.5"));
    request.headers[1] = "不匹配_过站时间";
    QVERIFY(!materialize_mes_batch_table(request).table);
}

void MesTableAdapterTest::disambiguatesMeasurementColumnsWithoutMovingValues() {
    MesTableImportRequest request;
    request.api_name = "TestValueQuery";
    request.headers = {"输入SN", "过站时间"};
    request.rows = {{"SN1", "T"}};
    for (std::string name : {"序号", "输入SN", "序号_2", "A/B/C", "a/b/c"}) {
        request.headers.insert(request.headers.end(), {name, name + "_上限", name + "_下限", name + "_状态"});
        request.rows.front().insert(request.rows.front().end(), {name, "10", "1", "成功"});
    }
    const auto result = materialize_mes_batch_table(request);
    QVERIFY(result.table);
    QCOMPARE(result.table->columns, (std::vector<std::string>{
        "序号", "输入SN", "过站时间", "序号_3", "输入SN_2", "序号_2", "A/B/C", "a/b/c_2"}));
    QCOMPARE(result.table->rows.front(), (std::vector<std::string>{
        "1", "SN1", "T", "序号", "输入SN", "序号_2", "A/B/C", "a/b/c"}));

    request.api_name = "BatchCrossStationQuery";
    request.headers = {"输入SN"};
    request.rows = {{"SN1"}};
    for (int i = 0; i < 2; ++i) {
        request.headers.insert(request.headers.end(), {"A_过站时间", "A", "A_上限", "A_下限", "A_状态"});
        request.rows.front().insert(request.rows.front().end(), {"T", std::to_string(i + 5), "10", "1", "成功"});
    }
    const auto cross = materialize_mes_batch_table(request);
    QVERIFY(cross.table);
    QCOMPARE(cross.table->columns, (std::vector<std::string>{
        "序号", "输入SN", "A_过站时间", "A", "A_过站时间_2", "A_2"}));
    QCOMPARE(cross.table->rows.front().back(), std::string("6"));
}

void MesTableAdapterTest::projectsOnlyRequiredColumnsAndRenumbersCompletedRows() {
    const std::vector<std::string> headers =
        {"输入SN", "过站时间", "TestItem/TestSpec", "测试参数值", "上限", "下限", "查询状态", "错误信息"};
    std::size_t reads = 0;
    const auto result = datalab::application::read_mes_batch_table(
        headers, "TimeRangeTestValueQuery", 5, [&reads](auto index, const auto& columns, auto& row) {
            if (index == 2)
                return false;
            for (auto column : columns) {
                ++reads;
                row.push_back(std::to_string(index * 10 + column));
            }
            return true;
        });
    QVERIFY(result.table.has_value());
    QCOMPARE(reads, 16U);
    QCOMPARE(result.table->rows.size(), 4U);
    QCOMPARE(result.table->rows.at(2), (std::vector<std::string>{"3", "30", "31", "32", "33"}));
    const auto missing = datalab::application::read_mes_batch_table(
        headers, "TimeRangeTestValueQuery", 1, [](auto, const auto&, auto&) { return true; });
    QVERIFY(!missing.table);
}

void MesTableAdapterTest::rejectsOversizedShapesBeforeReadingRows() {
    int reads = 0;
    const auto reader = [&reads](auto, const auto&, auto&) { ++reads; return false; };
    const auto result = datalab::application::read_mes_batch_table(
        std::vector<std::string>(1024, "H"), "QueryFlexibleLink", 1000000, reader);
    QVERIFY(!result.table);
    QVERIFY(!result.error_message.empty());
    const auto overflow = datalab::application::read_mes_batch_table(
        {"SN"}, "GetSnInfo", std::numeric_limits<std::size_t>::max(), reader);
    QVERIFY(!overflow.table);
    QCOMPARE(reads, 0);
}

void MesTableAdapterTest::boundsExpandedUtf8BeforePublishingRows() {
    const std::string label(16384, 'A');
    std::size_t reads = 0;
    const auto result = datalab::application::read_mes_batch_table(
        {"TestItem"}, "GetSnInfo", 100000, [&](auto, const auto&, auto& row) {
            ++reads;
            row.push_back(label);
            return true;
        }, false);
    QVERIFY(!result.table);
    QVERIFY(result.error_message.find("128 MiB") != std::string::npos);
    QCOMPARE(reads, 8192U);
}

void MesTableAdapterTest::cancellationDiscardsPartialResults() {
    std::atomic_bool stop{false};
    int reads = 0;
    const auto result = datalab::application::read_mes_batch_table(
        {"SN"}, "GetSnInfo", 100000, [&](std::size_t, const auto&, auto& cells) {
            cells.push_back("SN");
            stop.store(++reads == 17);
            return true;
        }, false, &stop);
    QCOMPARE(reads, 17);
    QVERIFY(!result.table);
    QCOMPARE(result.error_message, std::string("已取消导入。"));
}

QTEST_MAIN(MesTableAdapterTest)
#include "mes_table_adapter_test.moc"
