#include "ui/command_registry.h"
#include "ui/mainwindow.h"
#include "ui/worksheet_model.h"
#include "ui/worksheet_view.h"

#include <QAction>
#include <QClipboard>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMenu>
#include <QTimer>
#include <QUndoStack>
#include <QtTest/QtTest>

class MainWindowEditCommandsTest final : public QObject {
    Q_OBJECT

private slots:
    void clearCellsCreatesSingleUndoEntry();
    void sortingPreservesSelectionAndMapsEdits();
};

void MainWindowEditCommandsTest::clearCellsCreatesSingleUndoEntry()
{
    MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto* model = window.findChild<WorksheetModel*>();
    auto* view = window.findChild<WorksheetView*>();
    auto* commands = window.findChild<CommandRegistry*>();
    auto* undo_stack = window.findChild<QUndoStack*>();
    QVERIFY(model != nullptr);
    QVERIFY(view != nullptr);
    QVERIFY(commands != nullptr);
    QVERIFY(undo_stack != nullptr);

    datalab::domain::DataTable table;
    table.name = "worksheet";
    table.columns = {"A"};
    table.rows = {{"value"}};
    model->replace_table(table);

    const QModelIndex index = model->index(0, 0);
    QVERIFY(index.isValid());
    const QModelIndex view_index = view->model()->index(0, 0);
    QVERIFY(view_index.isValid());
    view->setCurrentIndex(view_index);
    view->selectionModel()->select(view_index, QItemSelectionModel::ClearAndSelect);

    QAction* clear_action = commands->get(QStringLiteral("clear_cells"));
    QVERIFY(clear_action != nullptr);
    clear_action->trigger();

    QCOMPARE(model->data(index, Qt::DisplayRole).toString(), QString());
    QCOMPARE(model->table().rows[0][0], std::string{});
    QCOMPARE(undo_stack->count(), 1);
    QVERIFY(undo_stack->canUndo());
    QCOMPARE(undo_stack->undoText(), QStringLiteral("清除单元格"));

    undo_stack->undo();
    QCOMPARE(model->data(index, Qt::DisplayRole).toString(), QStringLiteral("value"));
    QCOMPARE(model->table().rows[0][0], std::string{"value"});
}

void MainWindowEditCommandsTest::sortingPreservesSelectionAndMapsEdits()
{
    MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto* sheet = window.findChild<WorksheetView*>();
    auto* model = window.findChild<WorksheetModel*>();
    auto* commands = window.findChild<CommandRegistry*>();
    auto* undo = window.findChild<QUndoStack*>();
    QVERIFY(sheet && model && commands && undo);
    datalab::domain::DataTable input;
    input.columns = {"id", "note"};
    input.rows = {{"10", "B"}, {"3", "A"}, {"25", "C"}, {"7", "D"}};
    model->replace_table(input);
    sheet->selectionModel()->clearSelection();
    bool sorted = false;
    QTimer::singleShot(0, &window, [&] {
        auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if (!popup) return;
        for (auto* action : popup->actions()) {
            if (action->text() == QStringLiteral("按此列降序")) {
                action->trigger();
                sorted = true;
                break;
            }
        }
        popup->close();
    });
    emit sheet->horizontalHeader()->customContextMenuRequested(QPoint(5, 5));
    QVERIFY(sorted);
    QVERIFY(!sheet->selectionModel()->hasSelection());
    QCOMPARE(sheet->model()->index(0, 0).data().toString(), QStringLiteral("25"));
    sheet->setCurrentIndex(sheet->model()->index(0, 1));
    sheet->selectionModel()->select(sheet->currentIndex(), QItemSelectionModel::ClearAndSelect);
    commands->get(QStringLiteral("exclude"))->trigger();
    QVERIFY(model->index(2, 1).data(Qt::BackgroundRole).isValid());
    QVERIFY(!model->index(0, 1).data(Qt::BackgroundRole).isValid());
    undo->undo();
    sheet->model()->sort(0, Qt::DescendingOrder);
    sheet->setCurrentIndex(sheet->model()->index(0, 1));
    QApplication::clipboard()->setText(QStringLiteral("\"new\nC\"\r\nnew B"));
    commands->get(QStringLiteral("paste"))->trigger();
    QCOMPARE(model->table().rows.at(2).at(1), std::string("new\nC"));
    QCOMPARE(model->table().rows.at(0).at(1), std::string("new B"));
    QCOMPARE(model->table().rows.at(1).at(1), std::string("A"));
    undo->undo();
    QCOMPARE(model->table().rows, input.rows);
}

QTEST_MAIN(MainWindowEditCommandsTest)

#include "mainwindow_edit_commands_test.moc"
