#include "domain/statistics/analysis_cancellation.h"
#include "domain/statistics/regression.h"
#include "reporting/chart_coordinate_mapper.h"
#include "reporting/chart_downsampling.h"
#include "ui/clipboard_table_parser.h"
#include "ui/report_table_model.h"
#include "ui/worksheet_model.h"
#include "ui/worksheet_sort_filter_proxy.h"
#include "ui/worksheet_view.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <numeric>

#include <QElapsedTimer>
#include <QIdentityProxyModel>
#include <QMenu>
#include <QtTest/QtTest>

using datalab::ui::WorksheetSortFilterProxyModel;

class LargeDataInteractionTest final : public QObject {
    Q_OBJECT

private slots:
    void numbersAndBlanksStayOrderedAfterChanges();
    void reportSortKeepsNumbersAndTextSeparate();
    void filterAndSelectionFollowSourceRows();
    void editCanChangeTheWholeColumnOrder();
    void menuClipboardAndPasteFollowDisplayedOrder();
    void quotedCellsSurviveClipboardRoundTrip();
    void zoomKeepsSpikesGapsAndCrossings();
    void cancelledFitDoesNotCopyOrValidateInput();
    void measureInteractions();
};

void LargeDataInteractionTest::numbersAndBlanksStayOrderedAfterChanges()
{
    WorksheetModel worksheet;
    datalab::domain::DataTable data;
    data.columns = {"x"};
    data.rows = {{"10"}, {"2"}, {"*"}, {"-1"}, {"2"}, {"3"}, {""}};
    worksheet.set_table(data);
    WorksheetSortFilterProxyModel proxy;
    proxy.setSourceModel(&worksheet);
    const auto row = [&](int i) { return proxy.mapToSource(proxy.index(i, 0)).row(); };
    proxy.sort(0);
    QCOMPARE(row(0), 3);
    QCOMPARE(row(1), 1);
    QCOMPARE(row(2), 4);
    QCOMPARE(row(4), 0);
    proxy.sort(0, Qt::DescendingOrder);
    QCOMPARE(row(0), 0);
    QCOMPARE(row(4), 3);
    QVERIFY(worksheet.setData(worksheet.index(1, 0), QStringLiteral("200")));
    QCOMPARE(row(0), 1);
    data.rows = {{"4"}, {"9"}, {"30"}};
    worksheet.set_table(data);
    QCOMPARE(row(0), 2);
    proxy.clear_sort();
    QCOMPARE(row(0), 0);
}

void LargeDataInteractionTest::reportSortKeepsNumbersAndTextSeparate()
{
    datalab::ui::ReportTableModel report;
    datalab::domain::StatisticTable table;
    table.headers = {"Rate"};
    table.rows = {{"10%"}, {"2%"}, {"*"}, {"<0.01"}, {"N/A"}};
    report.set_table(table);
    WorksheetSortFilterProxyModel proxy;
    proxy.setSourceModel(&report);
    proxy.sort(0);
    QCOMPARE(proxy.index(0, 0).data().toString(), QStringLiteral("<0.01"));
    QCOMPARE(proxy.index(2, 0).data().toString(), QStringLiteral("10%"));
    proxy.sort(0, Qt::DescendingOrder);
    QCOMPARE(proxy.index(0, 0).data().toString(), QStringLiteral("10%"));
    QCOMPARE(proxy.index(2, 0).data().toString(), QStringLiteral("<0.01"));
    table.rows[1][0] = "50%";
    report.set_table(table);
    QCOMPARE(proxy.index(0, 0).data().toString(), QStringLiteral("50%"));
}

void LargeDataInteractionTest::filterAndSelectionFollowSourceRows()
{
    WorksheetModel sheet;
    datalab::domain::DataTable data;
    data.columns = {"id", "batch"};
    data.rows = {{"1", "甲-A"}, {"2", "乙"}, {"3", "甲-B"}, {"4", "*"}};
    sheet.set_table(data);
    WorksheetSortFilterProxyModel proxy;
    proxy.setSourceModel(&sheet);
    proxy.set_text_filter(QStringLiteral("甲"));
    proxy.sort(0, Qt::DescendingOrder);
    QCOMPARE(proxy.rowCount(), 2);
    QIdentityProxyModel top;
    top.setSourceModel(&proxy);
    const QModelIndexList selection{top.index(0, 1), top.index(0, 0), QModelIndex{},
                                    top.index(1, 0), top.index(0, 1)};
    QCOMPARE(datalab::ui::source_rows_of(selection), (std::vector<std::size_t>{2, 0}));
    QVERIFY(proxy.set_column_filter(1, QStringLiteral("a")));
    QCOMPARE(proxy.rowCount(), 1);
    QVERIFY(proxy.set_column_filter(1, {}));
    proxy.set_text_filter(QStringLiteral("*"));
    QCOMPARE(proxy.rowCount(), 1);
    proxy.set_text_filter({});
    QCOMPARE(proxy.rowCount(), sheet.rowCount());
}

void LargeDataInteractionTest::editCanChangeTheWholeColumnOrder()
{
    WorksheetModel sheet;
    datalab::domain::DataTable data;
    data.columns = {"x", "batch"};
    data.rows = {{"2", "B"}, {"10", "A"}, {"3", "C"}};
    sheet.set_table(data);
    WorksheetSortFilterProxyModel proxy;
    proxy.setSourceModel(&sheet);
    proxy.set_sortable_columns({0});
    proxy.sort(0);
    QCOMPARE(proxy.index(0, 0).data().toString(), QStringLiteral("2"));
    QVERIFY(sheet.setData(sheet.index(2, 0), "bad"));
    QCOMPARE(proxy.index(0, 0).data().toString(), QStringLiteral("10"));
    QCOMPARE(proxy.index(1, 0).data().toString(), QStringLiteral("2"));
    QVERIFY(sheet.clear_cells({sheet.index(2, 0)}));
    QCOMPARE(proxy.index(0, 0).data().toString(), QStringLiteral("2"));
    proxy.sort(1, Qt::DescendingOrder);
    QCOMPARE(proxy.sortColumn(), 0);
    proxy.set_sortable_columns({0, 1});
    proxy.sort(1, Qt::AscendingOrder);
    QCOMPARE(proxy.index(0, 1).data().toString(), QStringLiteral("A"));
    QCOMPARE(proxy.index(2, 1).data().toString(), QStringLiteral("C"));
}

void LargeDataInteractionTest::menuClipboardAndPasteFollowDisplayedOrder()
{
    WorksheetModel model;
    datalab::domain::DataTable data;
    data.columns = {"id", "label"};
    data.rows = {{"10", "B"}, {"3", "A"}, {"25", "C"}, {"7", "D"}};
    model.set_table(data);
    WorksheetSortFilterProxyModel proxy;
    proxy.setSourceModel(&model);
    WorksheetView view;
    view.setModel(&proxy);
    QMenu menu;
    view.add_sort_actions(menu, 0);
    QVERIFY(menu.actions().size() >= 3);
    menu.actions().at(1)->trigger();
    QCOMPARE(proxy.paste_source_row(0), 2);
    QCOMPARE(proxy.paste_source_row(1), 0);
    QCOMPARE(proxy.paste_source_row(2), 3);
    QCOMPARE(proxy.paste_source_row(4), 4);
    const QItemSelection block(proxy.index(0, 0), proxy.index(1, 1));
    QCOMPARE(datalab::ui::selected_worksheet_rows(block), (std::vector<std::size_t>{2, 0}));
    QCOMPARE(datalab::ui::worksheet_selection_tsv(block, false), QStringLiteral("25\tC\n10\tB"));
    QItemSelection sparse(proxy.index(2, 1), proxy.index(2, 1));
    sparse.select(proxy.index(0, 0), proxy.index(0, 0));
    QCOMPARE(datalab::ui::worksheet_selection_tsv(sparse, true),
             QStringLiteral("id\tlabel\n25\t\n\tD"));
    proxy.set_text_filter(QStringLiteral("D"));
    QCOMPARE(proxy.paste_source_row(0), 3);
    QCOMPARE(proxy.paste_source_row(1), -1);
    view.scroll_source_rows_into_view(&proxy, {99999, 1, 3, 2});
    QCOMPARE(proxy.mapToSource(view.currentIndex()).row(), 3);
    proxy.set_text_filter({});
    QMenu restore;
    view.add_sort_actions(restore, 0);
    QVERIFY(restore.actions().at(1)->isChecked());
    restore.actions().at(2)->trigger();
    QCOMPARE(proxy.paste_source_row(0), 0);
    QCOMPARE(proxy.paste_source_row(5), 5);
    QCOMPARE(proxy.paste_source_row(101), 101);
    QCOMPARE(model.table().rows, data.rows);
}

void LargeDataInteractionTest::quotedCellsSurviveClipboardRoundTrip()
{
    WorksheetModel model;
    datalab::domain::DataTable input;
    input.columns = {"Batch", "Comment"};
    input.rows = {{"A,B", "first\nsecond"}, {"B", "10\t\"mm\""}};
    model.set_table(input);
    const QItemSelection selection(model.index(0, 0), model.index(1, 1));
    const auto rows = datalab::ui::parse_clipboard_table(
        datalab::ui::worksheet_selection_tsv(selection, false));
    QCOMPARE(rows.size(), std::size_t{2});
    QCOMPARE(rows[0], (QStringList{"A,B", "first\nsecond"}));
    QCOMPARE(rows[1], (QStringList{"B", "10\t\"mm\""}));
    const QItemSelection cell(model.index(0, 0), model.index(0, 0));
    const auto single = datalab::ui::parse_clipboard_table(
        datalab::ui::worksheet_selection_tsv(cell, false));
    QCOMPARE(single[0], (QStringList{"A,B"}));
    input.rows[1][0].clear();
    model.set_table(input);
    const QItemSelection first_column(model.index(0, 0), model.index(1, 0));
    const auto column = datalab::ui::parse_clipboard_table(
        datalab::ui::worksheet_selection_tsv(first_column, false));
    QCOMPARE(column.size(), std::size_t{2});
    QCOMPARE(column[0], (QStringList{"A,B"}));
    QCOMPARE(column[1], (QStringList{""}));
    const QItemSelection blank(model.index(1, 0), model.index(1, 0));
    const auto empty = datalab::ui::parse_clipboard_table(
        datalab::ui::worksheet_selection_tsv(blank, false));
    QCOMPARE(empty.size(), std::size_t{1});
    QCOMPARE(empty[0], (QStringList{""}));
}

void LargeDataInteractionTest::zoomKeepsSpikesGapsAndCrossings()
{
    using namespace datalab::reporting;
    const QRectF area(0, 0, 640, 360);
    ChartCoordinateMapper mapper(area);
    std::vector<double> x(100000), y(x.size(), 0.0);
    std::iota(x.begin(), x.end(), 0.0);
    y[50001] = 100;
    y[50002] = -100;
    y[50005] = std::numeric_limits<double>::quiet_NaN();
    mapper.set_data_range(49500, 50500, -1, 1);
    const auto ids = chart_downsample_indices(x, y, area, mapper, 100);
    QVERIFY(ids.size() <= 100);
    QVERIFY(std::is_sorted(ids.begin(), ids.end()));
    for (const auto i : {49499, 50001, 50002, 50501}) {
        QVERIFY(std::binary_search(ids.begin(), ids.end(), i));
    }
    QVERIFY(!chart_samples_are_connected(x, y, 50004, 50006));
    mapper.set_data_range(50002.25, 50002.75, -1, 1);
    QCOMPARE(chart_downsample_indices(x, y, area, mapper, 4),
             (std::vector<std::size_t>{50002, 50003}));
    mapper.set_data_range(100001, 100010, -1, 1);
    QVERIFY(chart_downsample_indices(x, y, area, mapper, 4).empty());
}

void LargeDataInteractionTest::cancelledFitDoesNotCopyOrValidateInput()
{
    using namespace datalab::domain::statistics;
    const std::atomic<bool> cancelled{true};
    {
        AnalysisCancellationScope scope(cancelled);
        QVERIFY_THROWS_EXCEPTION(AnalysisCancelled, fit_linear_regression({}, {}));
    }
    const auto fit = fit_linear_regression({1, 2, 3}, {{1}, {2}, {3}});
    QCOMPARE(fit.observation_count, std::size_t{3});
}

void LargeDataInteractionTest::measureInteractions()
{
    if (!qEnvironmentVariableIsSet("DATALAB_UI_BENCHMARK")) return;
    constexpr int n = 20000;
    datalab::domain::DataTable data;
    data.columns = {"id", "reading"};
    for (int i = 0; i < n; ++i) {
        data.rows.push_back({std::to_string(i), std::to_string((i * 7919) % n)});
    }
    WorksheetModel sheet;
    sheet.set_table(data);
    WorksheetSortFilterProxyModel proxy;
    proxy.setSourceModel(&sheet);
    QElapsedTimer timer;
    timer.start();
    proxy.set_text_filter(QStringLiteral("no-match"));
    QCOMPARE(proxy.rowCount(), 0);
    const auto filter = timer.nsecsElapsed();
    proxy.set_text_filter({});
    timer.restart();
    proxy.sort(1);
    const auto sort = timer.nsecsElapsed();
    QModelIndexList selection;
    for (int i = 0; i < n; ++i) {
        selection << proxy.index(i, 0) << proxy.index(i, 1);
    }
    timer.restart();
    const auto rows = datalab::ui::source_rows_of(selection);
    const auto select = timer.nsecsElapsed();
    QCOMPARE(rows.size(), std::size_t{n});
    const QRectF area(0, 0, 800, 400);
    ChartCoordinateMapper mapper(area);
    mapper.set_data_range(5000, 490000, -3, 3);
    std::vector<double> x(500000), y(x.size());
    std::iota(x.begin(), x.end(), 0.0);
    for (std::size_t i = 0; i < y.size(); ++i) y[i] = static_cast<double>(i % 17);
    timer.restart();
    const auto points = datalab::reporting::chart_downsample_indices(x, y, area, mapper);
    const auto chart = timer.nsecsElapsed();
    QVERIFY(!points.empty() && points.size() <= 2400);
    qInfo() << "elapsed_us filter sort selection chart" << filter / 1000 << sort / 1000
            << select / 1000 << chart / 1000;
}

QTEST_MAIN(LargeDataInteractionTest)
#include "large_data_interaction_test.moc"
