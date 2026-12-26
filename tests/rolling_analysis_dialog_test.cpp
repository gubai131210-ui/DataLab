#include "domain/column_extract.h"
#include "ui/rolling_analysis_dialog.h"
#include "ui/worksheet_model.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QTest>
#include <QThreadPool>
#include <QUndoStack>

namespace {

using datalab::ui::RollingAnalysisDialog;
using datalab::domain::DataTable;

DataTable measurements()
{
    DataTable table;
    table.name = "Line";
    table.columns = {"产品", "电压", "电压_hampel"};
    table.rows = {{"A", "3", ""}, {"B", "3", ""}, {"C", "3", ""}, {"D", "9", ""},
                  {"E", "3", ""}, {"F", "3", ""}, {"G", "3", ""}};
    table.row_ids = {7, 8, 9, 12, 15, 16, 18};
    return table;
}

QPushButton* run_button(RollingAnalysisDialog& dialog)
{
    return dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
}

}  // namespace

class RollingAnalysisDialogTest : public QObject {
    Q_OBJECT
private slots:
    void appends_flags_without_overwriting_and_supports_undo();
    void moving_median_respects_exclusions_and_disables_threshold();
    void discards_results_after_reset_or_cancel();
    void empty_and_non_numeric_columns_cannot_be_applied();
};

void RollingAnalysisDialogTest::appends_flags_without_overwriting_and_supports_undo()
{
    WorksheetModel model;
    QUndoStack undo;
    const auto sample = measurements();
    model.set_table(sample);
    model.set_column_hidden_flags({true, false, false});
    RollingAnalysisDialog dialog(model, undo, {}, 1);
    dialog.show();
    QCOMPARE(dialog.findChild<QComboBox*>("rollingColumn")->currentIndex(), 1);
    run_button(dialog)->click();
    QTRY_COMPARE_WITH_TIMEOUT(dialog.result(), int(QDialog::Accepted), 5000);
    QCOMPARE(undo.count(), 1);
    const auto& table = model.table();
    QCOMPARE(table.columns.back(), std::string("电压_hampel_2"));
    QCOMPARE(table.rows[3].back(), std::string("1"));
    QCOMPARE(table.rows[1].back(), std::string("0"));
    QCOMPARE(table.rows[3][1], std::string("9"));
    QCOMPARE(table.row_ids, sample.row_ids);
    QVERIFY(model.column_hidden_flags()[0]);
    QVERIFY(datalab::domain::validate_data_table_contract(table).empty());
    undo.undo();
    QVERIFY(datalab::domain::validate_data_table_contract(table).empty());
    QCOMPARE(table.columns, sample.columns);
    QCOMPARE(table.rows, sample.rows);
    undo.redo();
    QVERIFY(datalab::domain::validate_data_table_contract(table).empty());
    QCOMPARE(table.rows[3].back(), std::string("1"));
    QCOMPARE(table.row_ids, sample.row_ids);
    QVERIFY(!dialog.summary().isEmpty());
}

void RollingAnalysisDialogTest::moving_median_respects_exclusions_and_disables_threshold()
{
    WorksheetModel model;
    QUndoStack undo;
    auto sample = measurements();
    for (std::size_t i = 0; i < sample.rows.size(); ++i)
        sample.rows[i][1] = std::to_string(i);
    model.set_table(sample);
    RollingAnalysisDialog dialog(model, undo, {0, 1, 2}, 1);
    dialog.show();
    auto* output = dialog.findChild<QComboBox*>("rollingOutput");
    output->setCurrentIndex(output->findData("movmedian"));
    QVERIFY(!dialog.findChild<QDoubleSpinBox*>()->isEnabled());
    run_button(dialog)->click();
    QTRY_COMPARE_WITH_TIMEOUT(dialog.result(), int(QDialog::Accepted), 5000);
    QCOMPARE(model.table().rows[3].back(), std::string("4.5"));
    QCOMPARE(model.table().rows[0].back(), std::string("3"));
}

void RollingAnalysisDialogTest::discards_results_after_reset_or_cancel()
{
    WorksheetModel model;
    QUndoStack undo;
    for (bool reset : {true, false}) {
        model.set_table(measurements());
        RollingAnalysisDialog dialog(model, undo, {}, 1);
        dialog.show();
        run_button(dialog)->click();
        if (reset) {
            model.set_table(measurements());
            QVERIFY(!run_button(dialog)->isEnabled());
        } else {
            dialog.reject();
        }
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QCoreApplication::processEvents();
        QCOMPARE(undo.count(), 0);
        QCOMPARE(model.table().columns.size(), 3U);
    }
}

void RollingAnalysisDialogTest::empty_and_non_numeric_columns_cannot_be_applied()
{
    WorksheetModel model;
    QUndoStack undo;
    RollingAnalysisDialog empty(model, undo, {}, 0);
    QVERIFY(!run_button(empty)->isEnabled());
    model.set_table(measurements());
    RollingAnalysisDialog text(model, undo, {}, 0);
    text.show();
    run_button(text)->click();
    QTRY_VERIFY_WITH_TIMEOUT(run_button(text)->isEnabled(), 5000);
    QCOMPARE(undo.count(), 0);
    QCOMPARE(model.table().columns.size(), 3U);
}

QTEST_MAIN(RollingAnalysisDialogTest)
#include "rolling_analysis_dialog_test.moc"
