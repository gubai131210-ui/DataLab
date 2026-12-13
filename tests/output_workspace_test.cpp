#include "ui/output_workspace.h"
#include "ui/analysis_chart_widget.h"

#include "domain/quality_types.h"

#include <QApplication>
#include <QClipboard>
#include <QSignalSpy>
#include <QTableView>
#include <QTest>

class OutputWorkspaceTest final : public QObject {
    Q_OBJECT

private slots:
    void copyShortcutOnPageEmitsSignal();
    void copyShortcutOnResultsTableCopiesText();
    void lastFocusedChartPreferredForCopy();
};

void OutputWorkspaceTest::copyShortcutOnPageEmitsSignal()
{
    OutputWorkspace workspace;
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));

    datalab::domain::OutputPage page;
    page.id = "test_page";
    page.title = "Test";
    page.method_name = "Test method";
    page.parameter_summary = "n=3";
    datalab::domain::PlotSpec plot;
    plot.values = {1.0, 2.0, 3.0};
    page.plots.push_back(plot);

    QSignalSpy copy_spy(&workspace, &OutputWorkspace::copy_chart_requested);
    workspace.add_page(page);
    QVERIFY(workspace.count() > 0);

    QWidget* page_widget = workspace.currentWidget();
    QVERIFY(page_widget != nullptr);
    page_widget->setFocus(Qt::OtherFocusReason);
    QVERIFY(page_widget->hasFocus());
    QTest::keyClick(page_widget, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(copy_spy.count(), 1);
}

void OutputWorkspaceTest::copyShortcutOnResultsTableCopiesText()
{
    OutputWorkspace workspace;
    workspace.resize(640, 420);
    datalab::domain::OutputPage page;
    datalab::domain::StatisticTable table;
    table.title = "Summary";
    table.headers = {"Value"};
    table.rows = {{"10"}, {"2"}, {"5"}};
    page.tables.push_back(table);
    workspace.add_page(page);
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));

    auto* grid = workspace.findChild<QTableView*>();
    QVERIFY(grid != nullptr);
    QCOMPARE(grid->model()->index(0, 0).data().toString(), QStringLiteral("10"));
    QSignalSpy chart_copy(&workspace, &OutputWorkspace::copy_chart_requested);
    grid->sortByColumn(0, Qt::AscendingOrder);
    grid->clearSelection();
    grid->setFocus();
    QTest::keyClick(grid, Qt::Key_C, Qt::ControlModifier);
    QVERIFY(QApplication::clipboard()->text().startsWith(QStringLiteral("Value\n2\n5\n10")));
    const QRect first_row = grid->visualRect(grid->model()->index(0, 0));
    QVERIFY(first_row.isValid());
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier, first_row.center());
    QCOMPARE(grid->selectionModel()->selectedRows().size(), 1);
    QTest::keyClick(grid, Qt::Key_C, Qt::ControlModifier);
    QVERIFY(QApplication::clipboard()->text().startsWith(QStringLiteral("Value\n2")));
    QVERIFY(!QApplication::clipboard()->text().contains(QStringLiteral("\n10")));
    QCOMPARE(chart_copy.count(), 0);
    const QString copied = QApplication::clipboard()->text();
    QApplication::clipboard()->clear();
    auto* host = workspace.currentWidget();
    host->setFocus();
    QTest::keyClick(host, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(QApplication::clipboard()->text(), copied);
    QCOMPARE(chart_copy.count(), 0);
}

void OutputWorkspaceTest::lastFocusedChartPreferredForCopy()
{
    OutputWorkspace workspace;
    workspace.show();
    QVERIFY(QTest::qWaitForWindowExposed(&workspace));

    datalab::domain::OutputPage page;
    page.id = "sixpack_like";
    page.title = "Two plots";
    page.method_name = "Test";
    datalab::domain::PlotSpec plot_a;
    plot_a.title = "A";
    plot_a.kind = datalab::domain::PlotKind::scatter;
    plot_a.values = {1.0, 2.0, 3.0};
    plot_a.x_values = {1.0, 2.0, 3.0};
    datalab::domain::PlotSpec plot_b;
    plot_b.title = "B";
    plot_b.kind = datalab::domain::PlotKind::scatter;
    plot_b.values = {2.0, 3.0, 4.0};
    plot_b.x_values = {1.0, 2.0, 3.0};
    page.plots.push_back(plot_a);
    page.plots.push_back(plot_b);

    workspace.add_page(page);
    const auto charts = workspace.findChildren<AnalysisChartWidget*>();
    QCOMPARE(charts.size(), 2);

    QWidget* surface = charts[1]->findChild<QWidget*>(QStringLiteral("chart_surface"));
    QVERIFY(surface != nullptr);
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier, QPoint(80, 80));
    QCOMPARE(workspace.chart_for_copy(), charts[1]);
}

QTEST_MAIN(OutputWorkspaceTest)
#include "output_workspace_test.moc"
