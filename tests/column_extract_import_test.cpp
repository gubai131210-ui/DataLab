#include "domain/column_extract.h"
#include "domain/graph_assembly.h"
#include "infrastructure/csv_importer.h"
#include "infrastructure/data_import_service.h"

#include <QTemporaryFile>
#include <QtTest/QtTest>

class ColumnExtractImportTest final : public QObject {
    Q_OBJECT

private slots:
    void rejectsTrailingCharactersInNumericCells();
    void preservesRowsForQuotedCsvFields();
    void importsCsvThroughService();
    void reportsMissingFileThroughService();
    void distinguishesMissingAndInvalidCells();
    void populatesImportContract();
    void preservesMultilineQuotedCsvFields();
    void validatesImportedTableContract();
    void rejectsDuplicateRowIds();
    void parseTimeCellAcceptsMesDatetimeFormats();
    void assembleTimeSeriesColumnsParsesTextTimeColumn();
};

void ColumnExtractImportTest::rejectsTrailingCharactersInNumericCells()
{
    datalab::domain::DataTable table;
    table.columns = {"Value"};
    table.rows = {{"12abc"}, {" 13.5 "}, {"NA"}};

    const auto result = datalab::domain::extract_numeric_column(table, 0, {});

    QCOMPARE(result.values.size(), std::size_t{1});
    QCOMPARE(result.source_rows.front(), std::size_t{1});
    QCOMPARE(result.missing_count, std::size_t{1});
    QCOMPARE(result.invalid_count, std::size_t{1});
    QVERIFY(result.column_valid);
}

void ColumnExtractImportTest::distinguishesMissingAndInvalidCells()
{
    datalab::domain::DataTable table;
    table.columns = {"Value"};
    // 数值占有效单元格的 9/10，达到数值列的判定比例；唯一的文本单元格标为无效。
    table.rows = {{"1"}, {"NA"}, {"not-a-number"}, {""},
                  {"2"}, {"3"}, {"4"}, {"5"}, {"6"}, {"7"}, {"8"}, {"9"}};

    datalab::domain::populate_data_table_contract(table);
    QCOMPARE(table.column_types[0], datalab::domain::ColumnType::numeric);
    QCOMPARE(table.cell_states[0][0], datalab::domain::CellState::valid);
    QCOMPARE(table.cell_states[1][0], datalab::domain::CellState::missing);
    QCOMPARE(table.cell_states[2][0], datalab::domain::CellState::invalid);
    QCOMPARE(table.cell_states[3][0], datalab::domain::CellState::missing);

    const auto result = datalab::domain::extract_numeric_column(table, 0, {});
    QCOMPARE(result.missing_count, std::size_t{2});
    QCOMPARE(result.invalid_count, std::size_t{1});

    // Below the 90% threshold text is a category. Explicit numeric
    // extraction must still flag non-numeric cells, preserving missing counts.
    table.rows.resize(4);
    datalab::domain::populate_data_table_contract(table);
    QCOMPARE(table.column_types[0], datalab::domain::ColumnType::categorical);
    QCOMPARE(table.cell_states[2][0], datalab::domain::CellState::valid);
    const auto mixed = datalab::domain::extract_numeric_column(table, 0, {});
    QCOMPARE(mixed.missing_count, std::size_t{2});
    QCOMPARE(mixed.invalid_count, std::size_t{1});

    datalab::domain::DataTable categorical;
    categorical.columns = {"Group"};
    categorical.rows = {{"A"}, {"B"}};
    datalab::domain::populate_data_table_contract(categorical);
    QCOMPARE(categorical.column_types[0], datalab::domain::ColumnType::categorical);
    QCOMPARE(categorical.cell_states[0][0], datalab::domain::CellState::valid);
}

void ColumnExtractImportTest::populatesImportContract()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    const QByteArray content("Date,Value,Group\n"
                             "2026-01-01,1.5,A\n"
                             "2026-01-02,NA,B\n");
    QCOMPARE(file.write(content), content.size());
    QVERIFY(file.flush());

    QString error;
    const auto table = datalab::infrastructure::CsvImporter::import_file(
        file.fileName(), &error);
    QVERIFY2(table.has_value(), qPrintable(error));
    QCOMPARE(table->row_ids, std::vector<datalab::domain::RowId>({0, 1}));
    QCOMPARE(table->column_types[0], datalab::domain::ColumnType::time);
    QCOMPARE(table->column_types[1], datalab::domain::ColumnType::numeric);
    QCOMPARE(table->column_types[2], datalab::domain::ColumnType::categorical);
    QCOMPARE(table->import_metadata.original_row_count, std::size_t{2});
    QCOMPARE(table->import_metadata.column_count, std::size_t{3});
    QVERIFY(!table->import_metadata.dataset_id.empty());
}

void ColumnExtractImportTest::preservesMultilineQuotedCsvFields()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    const QByteArray content("Name,Note\n"
                             "A,\"first line\n"
                             "second line\"\n"
                             "B,\"plain\"\n");
    QCOMPARE(file.write(content), content.size());
    QVERIFY(file.flush());

    QString error;
    const auto table = datalab::infrastructure::CsvImporter::import_file(
        file.fileName(), &error);
    QVERIFY2(table.has_value(), qPrintable(error));
    QCOMPARE(table->rows.size(), std::size_t{2});
    QCOMPARE(table->rows[0][1], std::string("first line\nsecond line"));
}

void ColumnExtractImportTest::preservesRowsForQuotedCsvFields()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    const QByteArray content("\xEF\xBB\xBFName,Value,Note\n"
                             "A,1,\"contains,comma\"\n"
                             "B,2,\"quoted \"\"text\"\"\"\n"
                             "C,3\n");
    QCOMPARE(file.write(content), content.size());
    QVERIFY(file.flush());

    QString error;
    const auto table = datalab::infrastructure::CsvImporter::import_file(
        file.fileName(), &error);

    QVERIFY2(table.has_value(), qPrintable(error));
    QCOMPARE(table->columns.size(), std::size_t{3});
    QCOMPARE(table->columns.front(), std::string("Name"));
    QCOMPARE(table->rows.size(), std::size_t{3});
    QCOMPARE(table->rows[0][2], std::string("contains,comma"));
    QCOMPARE(table->rows[1][2], std::string("quoted \"text\""));
    QCOMPARE(table->rows[2].size(), std::size_t{3});
    QVERIFY(!table->import_warnings.empty());
}

void ColumnExtractImportTest::importsCsvThroughService()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    const QByteArray content("Part,Length\n"
                             "A,1.5\n"
                             "B,2.5\n");
    QCOMPARE(file.write(content), content.size());
    QVERIFY(file.flush());

    QString error;
    const auto table = datalab::infrastructure::DataImportService::import_file(
        file.fileName(), &error);

    QVERIFY2(table.has_value(), qPrintable(error));
    QCOMPARE(table->columns.size(), std::size_t{2});
    QCOMPARE(table->rows.size(), std::size_t{2});
    QCOMPARE(table->rows[1][1], std::string("2.5"));
}

void ColumnExtractImportTest::reportsMissingFileThroughService()
{
    QString error;
    const auto table = datalab::infrastructure::DataImportService::import_file(
        QStringLiteral("nonexistent_data_file.csv"), &error);

    QVERIFY(!table.has_value());
    QVERIFY(!error.isEmpty());
}

void ColumnExtractImportTest::validatesImportedTableContract()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    const QByteArray content("Value\n1\n2\n");
    QCOMPARE(file.write(content), content.size());
    QVERIFY(file.flush());

    QString error;
    const auto table = datalab::infrastructure::DataImportService::import_file(
        file.fileName(), &error);
    QVERIFY2(table.has_value(), qPrintable(error));
    QVERIFY(!table->import_metadata.dataset_id.empty());
    QVERIFY(!table->source_path.empty());
    QVERIFY(datalab::domain::validate_data_table_contract(*table).empty());
}

void ColumnExtractImportTest::rejectsDuplicateRowIds()
{
    datalab::domain::DataTable table;
    table.columns = {"Value"};
    table.rows = {{"1"}, {"2"}};
    datalab::domain::populate_data_table_contract(table);
    table.row_ids = {0, 0};
    QVERIFY(!datalab::domain::validate_data_table_contract(table).empty());
}

void ColumnExtractImportTest::parseTimeCellAcceptsMesDatetimeFormats()
{
    double epoch = 0.0;
    std::string original;
    QVERIFY(datalab::domain::parse_time_cell_to_epoch(
        "2024/01/02 12:30:00", epoch, original));
    QCOMPARE(original, std::string("2024/01/02 12:30:00"));
    QVERIFY(epoch > 1.0e9);

    QVERIFY(datalab::domain::parse_time_cell_to_epoch(
        "2024-01-02 12:30:00", epoch, original));
    QVERIFY(!datalab::domain::parse_time_cell_to_epoch("not-a-date", epoch, original));
}

void ColumnExtractImportTest::assembleTimeSeriesColumnsParsesTextTimeColumn()
{
    datalab::domain::DataTable table;
    table.columns = {"过站时间", "测试参数值"};
    table.rows = {
        {"2024/01/01 08:00:00", "1.5"},
        {"2024/01/02 12:30:00", "2.5"},
    };
    datalab::domain::populate_data_table_contract(table);

    const auto assembled = datalab::domain::assemble_time_series_columns(
        table, 0, 1, std::nullopt, std::nullopt, {});
    QCOMPARE(assembled.first.size(), std::size_t{2});
    QCOMPARE(assembled.second.size(), std::size_t{2});
    QCOMPARE(assembled.categories.size(), std::size_t{2});
    QVERIFY(assembled.first[0] < assembled.first[1]);
    QCOMPARE(assembled.second[0], 1.5);
    QCOMPARE(assembled.second[1], 2.5);
}

QTEST_APPLESS_MAIN(ColumnExtractImportTest)

#include "column_extract_import_test.moc"
