#include "domain/column_extract.h"
#include "infrastructure/data_import_service.h"
#include "reference_check.h"
#include "workload.h"

#include <stdexcept>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest/QtTest>

class AcceptanceWorkflowTest final : public QObject {
    Q_OBJECT

private slots:
    void readsLogicalRecordsAndRejectsTruncation();
    void checksNonSequentialRowIds();
    void rejectsIncompleteOrUnrelatedReferences();
    void comparesFoldAssignmentsAndConfusion();
    void exercisesProjectInTemporaryDirectory();
};

void AcceptanceWorkflowTest::readsLogicalRecordsAndRejectsTruncation()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile input(dir.filePath(QStringLiteral("中文记录.csv")));
    const QByteArray records = "id,note\r\n1,\"a\r\nb\"\"c\"\r2,ok\n3,last";
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(records), records.size());
    input.close();
    QString error;
    auto table = datalab::infrastructure::DataImportService::import_file(input.fileName(), &error);
    QVERIFY2(table.has_value(), qPrintable(error));
    QCOMPARE(table->rows.size(), std::size_t{3});
    QCOMPARE(table->rows[0][1], std::string("a\r\nb\"c"));
    QCOMPARE(table->rows[2][1], std::string("last"));
    QVERIFY(input.open(QIODevice::Append));
    QVERIFY(input.write("\r\n4,\"missing end\r\n5,merged") > 0);
    input.close();
    QVERIFY(!datalab::infrastructure::DataImportService::import_file(input.fileName(), &error));
    QVERIFY(error.contains(QStringLiteral("引号")));
}

void AcceptanceWorkflowTest::checksNonSequentialRowIds()
{
    datalab::domain::DataTable table;
    table.columns = {"A"};
    table.rows = {{"1"}, {"2"}, {"3"}};
    datalab::domain::populate_data_table_contract(table);
    QVERIFY(datalab::domain::validate_data_table_contract(table).empty());
    table.row_ids = {0, 2, 1};
    QVERIFY(datalab::domain::validate_data_table_contract(table).empty());
    table.row_ids = {0, 1, 0};
    QVERIFY(!datalab::domain::validate_data_table_contract(table).empty());
    table.row_ids = {9, 9, 1};
    QVERIFY(!datalab::domain::validate_data_table_contract(table).empty());
}

void AcceptanceWorkflowTest::rejectsIncompleteOrUnrelatedReferences()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile input(dir.filePath(QStringLiteral("回归样本.csv")));
    const QByteArray data("value,predictor\n2,1\n4,2\n4,3\n6,4\n");
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(data), data.size());
    input.close();
    QFile reference(dir.filePath(QStringLiteral("参考值.json")));
    const auto hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
    QJsonObject expected{{"intercept", 1.0}, {"slope", 1.2}, {"r_squared", 0.9}, {"sse", 0.8}};
    QJsonObject spec{{"method", "regression"}, {"unit", "mm"}, {"source", "synthetic"},
                     {"version", "hand-calculated"}, {"rows", 4}, {"parameters", QJsonObject{}},
                     {"sha256", QString::fromLatin1(hash)}};
    const auto compare = [&]() {
        spec.insert("expected", expected);
        if (!reference.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            throw std::runtime_error("reference open");
        }
        const auto bytes = QJsonDocument(spec).toJson();
        if (reference.write(bytes) != bytes.size()) {
            throw std::runtime_error("reference write");
        }
        reference.close();
        return datalab::acceptance::compare_reference(input.fileName(), reference.fileName());
    };
    QVERIFY(compare().value("passed").toBool());
    expected.insert("slope", 1.25);
    const auto mismatch = compare();
    QVERIFY(!mismatch.value("passed").toBool());
    QVERIFY(!mismatch.value("metrics").toObject().value("slope").toObject().value("passed").toBool());
    expected.remove("slope");
    QVERIFY_THROWS_EXCEPTION(std::runtime_error, compare());
    expected.insert("slope", 1.2);
    spec.insert("rows", 5);
    QVERIFY_THROWS_EXCEPTION(std::runtime_error, compare());
    spec.insert("rows", 4);
    spec.insert("sha256", "another file");
    QVERIFY_THROWS_EXCEPTION(std::runtime_error, compare());
    QByteArray invalid = data;
    invalid.append('\xff');
    QVERIFY(input.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(input.write(invalid), invalid.size());
    input.close();
    spec.insert("sha256", QString::fromLatin1(
        QCryptographicHash::hash(invalid, QCryptographicHash::Sha256).toHex()));
    QVERIFY_THROWS_EXCEPTION(std::runtime_error, compare());
}

void AcceptanceWorkflowTest::comparesFoldAssignmentsAndConfusion()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray data("value,actual,batch\n0,0,A\n20,1,A\n1,0,B\n21,1,B\n2,0,C\n22,1,C\n");
    QFile input(dir.filePath("groups.csv"));
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(data), data.size());
    input.close();
    const auto hash = [](const QByteArray& bytes) {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    };
    QJsonObject expected{{"accuracy", 1.0}, {"macro_f1", 1.0}, {"tn", 3}, {"tp", 3},
                         {"fp", 0}, {"fn", 0}, {"fold_sha256", hash("0\n0\n1\n1\n2\n2\n")}};
    QJsonObject params{{"folds", 3}, {"neighbors", 1}};
    QJsonObject spec{{"method", "knn"}, {"unit", "mm"}, {"source", "synthetic"},
                     {"version", "hand-calculated"}, {"rows", 6}, {"parameters", params},
                     {"sha256", hash(data)}};
    QFile reference(dir.filePath("groups.json"));
    for (const bool matching : {true, false}) {
        if (!matching) {
            expected.insert("fold_sha256", hash("0\n1\n1\n0\n2\n2\n"));
        }
        spec.insert("expected", expected);
        const auto bytes = QJsonDocument(spec).toJson();
        QVERIFY(reference.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(reference.write(bytes), bytes.size());
        reference.close();
        const auto result = datalab::acceptance::compare_reference(input.fileName(), reference.fileName());
        QCOMPARE(result.value("passed").toBool(), matching);
    }
}

void AcceptanceWorkflowTest::exercisesProjectInTemporaryDirectory()
{
    QStringList stages;
    int completed = 0;
    datalab::acceptance::exercise_project(100, [&](const QJsonObject& event) {
        if (event.value("event") == "finish") {
            stages.push_back(event.value("stage").toString());
        }
        if (event.value("event") == "cycle_complete") {
            ++completed;
        }
    });
    const QStringList expected{"generate", "import", "check_import", "analyze", "save",
                               "reload", "check_reload", "export_pdf"};
    QCOMPARE(stages, expected);
    QCOMPARE(completed, 1);
}

QTEST_MAIN(AcceptanceWorkflowTest)
#include "acceptance_workflow_test.moc"
