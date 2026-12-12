#include "domain/quality_types.h"
#include "ui/worksheet_model.h"

#include <QtTest/QtTest>
#include <QUndoCommand>
#include <QUndoStack>

class WorksheetTableUndoCommand final : public QUndoCommand {
public:
    WorksheetTableUndoCommand(
        WorksheetModel* model,
        const datalab::domain::DataTable& before,
        const datalab::domain::DataTable& after,
        const QString& text)
        : QUndoCommand(text)
        , model_(model)
        , before_(before)
        , after_(after)
    {
    }

    void undo() override { model_->replace_table(before_); }
    void redo() override { model_->replace_table(after_); }

private:
    WorksheetModel* model_ = nullptr;
    datalab::domain::DataTable before_;
    datalab::domain::DataTable after_;
};

class WorksheetColumnOpsTest final : public QObject {
    Q_OBJECT

private slots:
    void clearColumnKeepsColumnName();
    void removeColumnShiftsRightColumnLeft();
    void removeColumnOnEmptyTableDoesNotCrash();
    void clearAndRemoveRespectHiddenFlags();
    void replaceTableRestoresAfterUndoStyleSnapshot();
    void removeColumnUndoRestoresColumnNamesAndCells();
    void undoStackRestoresRemovedColumn();
};

void WorksheetColumnOpsTest::clearColumnKeepsColumnName()
{
    WorksheetModel model;
    datalab::domain::DataTable table;
    table.name = "worksheet";
    table.columns = {"A", "B", "C"};
    table.rows = {{"1", "2", "3"}, {"4", "5", "6"}};
    model.set_table(table);

    QVERIFY(model.clear_columns({1}));
    QCOMPARE(model.table().columns.size(), 3);
    QCOMPARE(model.table().columns[1], std::string{"B"});
    QCOMPARE(model.data(model.index(0, 1), Qt::DisplayRole).toString(), QString());
    QCOMPARE(model.data(model.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("1"));
    QCOMPARE(model.data(model.index(0, 2), Qt::DisplayRole).toString(), QStringLiteral("3"));
}

void WorksheetColumnOpsTest::removeColumnShiftsRightColumnLeft()
{
    WorksheetModel model;
    datalab::domain::DataTable table;
    table.name = "worksheet";
    table.columns = {"A", "B", "C"};
    table.rows = {{"1", "2", "3"}};
    table.column_types = {
        datalab::domain::ColumnType::numeric,
        datalab::domain::ColumnType::numeric,
        datalab::domain::ColumnType::numeric};
    model.set_table(table);

    QVERIFY(model.remove_columns({1}));
    QCOMPARE(model.table().columns.size(), 2);
    QCOMPARE(model.table().columns[1], std::string{"C"});
    QCOMPARE(model.data(model.index(0, 1), Qt::DisplayRole).toString(), QStringLiteral("3"));
}

void WorksheetColumnOpsTest::removeColumnOnEmptyTableDoesNotCrash()
{
    WorksheetModel model;
    datalab::domain::DataTable table;
    table.name = "worksheet";
    table.columns = {"A"};
    model.set_table(table);

    QVERIFY(!model.remove_columns({5}));
    QVERIFY(!model.clear_columns({}));
}

void WorksheetColumnOpsTest::clearAndRemoveRespectHiddenFlags()
{
    WorksheetModel model;
    datalab::domain::DataTable table;
    table.name = "worksheet";
    table.columns = {"A", "B"};
    table.rows = {{"1", "2"}};
    model.set_table(table);
    model.set_column_hidden_flags({false, true});

    QVERIFY(model.remove_columns({0}));
    QCOMPARE(model.column_hidden_flags().size(), 1);
    QCOMPARE(model.column_hidden_flags()[0], true);
    QCOMPARE(model.table().columns[0], std::string{"B"});
}

void WorksheetColumnOpsTest::replaceTableRestoresAfterUndoStyleSnapshot()
{
    WorksheetModel model;
    datalab::domain::DataTable before;
    before.name = "worksheet";
    before.columns = {"A", "B"};
    before.rows = {{"1", "2"}};
    model.set_table(before);

    QVERIFY(model.clear_columns({0}));
    const datalab::domain::DataTable cleared = model.table();
    QVERIFY(cleared.rows[0][0].empty());

    model.replace_table(before);
    QCOMPARE(model.data(model.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("1"));
}

void WorksheetColumnOpsTest::removeColumnUndoRestoresColumnNamesAndCells()
{
    WorksheetModel model;
    datalab::domain::DataTable before;
    before.name = "worksheet";
    before.columns = {"A", "B", "C"};
    before.rows = {{"1", "2", "3"}};
    model.set_table(before);

    QVERIFY(model.remove_columns({1}));
    QCOMPARE(model.table().columns.size(), 2);
    QCOMPARE(model.table().columns[1], std::string{"C"});
    QCOMPARE(model.data(model.index(0, 1), Qt::DisplayRole).toString(), QStringLiteral("3"));
    QVERIFY(model.columnCount() >= WorksheetModel::kDefaultColumns);

    model.replace_table(before);
    QCOMPARE(model.table().columns.size(), 3);
    QCOMPARE(model.data(model.index(0, 1), Qt::DisplayRole).toString(), QStringLiteral("2"));
    QVERIFY(model.columnCount() >= WorksheetModel::kDefaultColumns);
}

void WorksheetColumnOpsTest::undoStackRestoresRemovedColumn()
{
    WorksheetModel model;
    datalab::domain::DataTable before;
    before.name = "worksheet";
    before.columns = {"A", "B", "C"};
    before.rows = {{"1", "2", "3"}};
    model.set_table(before);

    QVERIFY(model.remove_columns({1}));
    const datalab::domain::DataTable after = model.table();

    QUndoStack stack;
    stack.push(new WorksheetTableUndoCommand(
        &model, before, after, QStringLiteral("删除列")));
    QCOMPARE(model.table().columns.size(), 2);

    stack.undo();
    QCOMPARE(model.table().columns.size(), 3);
    QCOMPARE(model.data(model.index(0, 1), Qt::DisplayRole).toString(), QStringLiteral("2"));
}

QTEST_APPLESS_MAIN(WorksheetColumnOpsTest)

#include "worksheet_column_ops_test.moc"
