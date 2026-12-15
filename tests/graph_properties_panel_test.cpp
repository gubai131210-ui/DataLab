#include "ui/graph_properties_panel.h"

#include <QAbstractScrollArea>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTest>

class GraphPropertiesPanelTest final : public QObject {
    Q_OBJECT

private slots:
    void invalidBoundsRetainLastValidRange();
    void formatBrushPreservesResults();
    void seriesEditsStayOnSelectedObject();
    void controlPanelShowsReferenceObjects();
    void scatterPanelHidesReferenceObjects();
    void panelHasScrollableContentAndFixedActions();
    void selectsSeriesFromPath();
    void writesSelectedSeriesColorAndWidth();
    void writesSelectedSeriesLineAndPointStyle();
    void writesAutoScaleAndFontSizes();
};

ChartModel make_model(const ChartKind kind)
{
    ChartModel model;
    model.kind = kind;
    model.values = {1.0, 2.0, 3.0};
    model.x_values = {1.0, 2.0, 3.0};
    if (kind == ChartKind::Control) {
        model.center = {2.0, 2.0, 2.0};
        model.lower = {1.0, 1.0, 1.0};
        model.upper = {3.0, 3.0, 3.0};
    }
    return model;
}

void GraphPropertiesPanelTest::controlPanelShowsReferenceObjects()
{
    GraphPropertiesPanel panel(make_model(ChartKind::Control));
    const auto* objects = panel.findChild<QListWidget*>(
        QStringLiteral("graph_object_list"));
    QVERIFY(objects != nullptr);
    QVERIFY(objects->findItems(QStringLiteral("控制线 / CL"), Qt::MatchExactly).size() == 1);
    QVERIFY(objects->findItems(QStringLiteral("控制线 / LCL"), Qt::MatchExactly).size() == 1);
    QVERIFY(objects->findItems(QStringLiteral("控制线 / UCL"), Qt::MatchExactly).size() == 1);
}

void GraphPropertiesPanelTest::scatterPanelHidesReferenceObjects()
{
    GraphPropertiesPanel panel(make_model(ChartKind::Scatter));
    const auto* objects = panel.findChild<QListWidget*>(
        QStringLiteral("graph_object_list"));
    QVERIFY(objects != nullptr);
    QVERIFY(objects->findItems(QStringLiteral("控制线 / CL"), Qt::MatchExactly).empty());
}

void GraphPropertiesPanelTest::panelHasScrollableContentAndFixedActions()
{
    GraphPropertiesPanel panel(make_model(ChartKind::Scatter));
    const auto* scroll = panel.findChild<QScrollArea*>(
        QStringLiteral("graph_properties_scroll"));
    QVERIFY(scroll != nullptr);
    QVERIFY(scroll->widgetResizable());
    QVERIFY(panel.findChild<QPushButton*>(QStringLiteral("close_panel")) != nullptr);
    QVERIFY(panel.findChild<QPushButton*>(QStringLiteral("restore_defaults")) != nullptr);
    QVERIFY(panel.findChild<QPushButton*>(QStringLiteral("apply_changes")) != nullptr);
}

void GraphPropertiesPanelTest::selectsSeriesFromPath()
{
    ChartModel model = make_model(ChartKind::Scatter);
    ChartSeries fitted;
    fitted.label = QStringLiteral("拟合");
    ChartSeries unlabeled;
    model.series.push_back(fitted);
    model.series.push_back(unlabeled);
    GraphPropertiesPanel panel(model);
    const auto* objects = panel.findChild<QListWidget*>(
        QStringLiteral("graph_object_list"));
    QVERIFY(objects != nullptr);
    QVERIFY(objects->findItems(QStringLiteral("数据系列 / 拟合"), Qt::MatchExactly).size() == 1);
    QVERIFY(objects->findItems(QStringLiteral("数据系列 / 系列 2"), Qt::MatchExactly).size() == 1);
    panel.set_selected_path(QStringLiteral("图形 > 数据系列 > 拟合"));
    QVERIFY(objects->currentItem() != nullptr);
    QVERIFY(objects->currentItem()->text().contains(QStringLiteral("拟合")));
    const auto* path = panel.findChild<QLabel*>(QStringLiteral("selection_path"));
    QVERIFY(path != nullptr);
    QCOMPARE(path->text(), QStringLiteral("图形 > 数据系列 > 拟合"));
}

void GraphPropertiesPanelTest::writesSelectedSeriesColorAndWidth()
{
    ChartModel model = make_model(ChartKind::Scatter);
    ChartSeries fitted;
    fitted.label = QStringLiteral("拟合");
    fitted.style.color = QStringLiteral("#455a64");
    fitted.style.line_width = 1.8;
    fitted.line_width = 1.8;
    ChartSeries actual;
    actual.label = QStringLiteral("观测");
    actual.style.color = QStringLiteral("#1b6b93");
    actual.style.line_width = 2.0;
    actual.line_width = 2.0;
    model.series.push_back(fitted);
    model.series.push_back(actual);
    GraphPropertiesPanel panel(model);
    panel.set_selected_path(QStringLiteral("图形 > 数据系列 > 拟合"));
    auto* width = panel.findChild<QDoubleSpinBox*>(QStringLiteral("series_line_width"));
    QVERIFY(width != nullptr);
    QVERIFY(width->isVisibleTo(&panel));
    width->setValue(4.5);
    QCOMPARE(panel.model().series[0].style.line_width, 4.5);
    QCOMPARE(panel.model().series[0].line_width, 4.5);
    QCOMPARE(panel.model().series[1].style.line_width, 2.0);
    QCOMPARE(panel.model().series[1].line_width, 2.0);

    auto* color = panel.findChild<QPushButton*>(QStringLiteral("series_color"));
    QVERIFY(color != nullptr);
    color->setProperty("chartColor", QStringLiteral("#ff0000"));
    auto* apply = panel.findChild<QPushButton*>(QStringLiteral("apply_changes"));
    QVERIFY(apply != nullptr);
    QTest::mouseClick(apply, Qt::LeftButton);
    QCOMPARE(panel.model().series[0].style.color, QStringLiteral("#ff0000"));
    QCOMPARE(panel.model().series[1].style.color, QStringLiteral("#1b6b93"));

    panel.set_selected_path(QStringLiteral("图形"));
    QVERIFY(!width->isVisibleTo(&panel));
}

void GraphPropertiesPanelTest::writesSelectedSeriesLineAndPointStyle()
{
    ChartModel model = make_model(ChartKind::Scatter);
    ChartSeries fitted;
    fitted.label = QStringLiteral("拟合");
    fitted.style.line_style = ChartLineStyle::Solid;
    fitted.style.point_style = ChartPointStyle::None;
    fitted.show_points = false;
    ChartSeries actual;
    actual.label = QStringLiteral("观测");
    actual.style.line_style = ChartLineStyle::Dash;
    actual.style.point_style = ChartPointStyle::Circle;
    actual.show_points = true;
    model.series.push_back(fitted);
    model.series.push_back(actual);
    GraphPropertiesPanel panel(model);
    panel.set_selected_path(QStringLiteral("图形 > 数据系列 > 拟合"));
    auto* line_style = panel.findChild<QComboBox*>(QStringLiteral("series_line_style"));
    auto* point_style = panel.findChild<QComboBox*>(QStringLiteral("series_point_style"));
    QVERIFY(line_style != nullptr);
    QVERIFY(point_style != nullptr);
    QVERIFY(line_style->isVisibleTo(&panel));
    line_style->setCurrentIndex(2);
    point_style->setCurrentIndex(2);
    QCOMPARE(panel.model().series[0].style.line_style, ChartLineStyle::Dot);
    QCOMPARE(panel.model().series[0].style.point_style, ChartPointStyle::Square);
    QVERIFY(panel.model().series[0].show_points);
    QCOMPARE(panel.model().series[1].style.line_style, ChartLineStyle::Dash);
    QCOMPARE(panel.model().series[1].style.point_style, ChartPointStyle::Circle);

    panel.set_selected_path(QStringLiteral("图形"));
    auto* width = panel.findChild<QDoubleSpinBox*>(QStringLiteral("default_line_width"));
    QVERIFY(width != nullptr);
    width->setValue(3.0);
    QCOMPARE(panel.model().line_width, 3.0);
    QCOMPARE(panel.model().series[0].style.line_style, ChartLineStyle::Dot);
    QCOMPARE(panel.model().series[1].style.line_style, ChartLineStyle::Dash);
}

void GraphPropertiesPanelTest::writesAutoScaleAndFontSizes()
{
    ChartModel model = make_model(ChartKind::Scatter);
    model.x_min = 1.0;
    model.y_max = 9.0;
    model.title_font_size = 11;
    model.axis_font_size = 9;
    model.legend_font_size = 8;
    GraphPropertiesPanel panel(model);
    auto* x_min_auto = panel.findChild<QCheckBox*>(QStringLiteral("x_min_auto"));
    auto* y_max_auto = panel.findChild<QCheckBox*>(QStringLiteral("y_max_auto"));
    auto* title_font = panel.findChild<QSpinBox*>(QStringLiteral("title_font_size"));
    QVERIFY(x_min_auto != nullptr);
    QVERIFY(y_max_auto != nullptr);
    QVERIFY(title_font != nullptr);
    QVERIFY(!x_min_auto->isChecked());
    QVERIFY(!y_max_auto->isChecked());
    x_min_auto->setChecked(true);
    QVERIFY(!panel.model().x_min.has_value());
    auto* y_max = panel.findChild<QDoubleSpinBox*>(QStringLiteral("y_max"));
    QVERIFY(y_max != nullptr);
    y_max->setValue(12.5);
    QCOMPARE(panel.model().y_max.value_or(0.0), 12.5);
    title_font->setValue(16);
    QCOMPARE(panel.model().title_font_size, 16);
    QCOMPARE(panel.model().theme_preset, QStringLiteral("default"));
}

void GraphPropertiesPanelTest::invalidBoundsRetainLastValidRange()
{
    auto m = make_model(ChartKind::Scatter);
    m.x_min = 2;
    m.x_max = 4;
    GraphPropertiesPanel panel(m);
    panel.set_selected_path(QStringLiteral("坐标轴"));
    auto* low = panel.findChild<QDoubleSpinBox*>("x_min");
    auto* high = panel.findChild<QDoubleSpinBox*>("x_max");
    auto* feedback = panel.findChild<QLabel*>("chart_feedback");
    auto* clear = panel.findChild<QPushButton*>("automatic_axes");
    QVERIFY(low && high && feedback && clear);
    int writes = 0;
    connect(&panel, &GraphPropertiesPanel::model_changed, [&] { ++writes; });
    low->setValue(9);
    QVERIFY(!panel.flush_pending());
    QCOMPARE(writes, 0);
    QVERIFY(!feedback->isHidden());
    QCOMPARE(*panel.model().x_min, 2.0);
    QCOMPARE(high->value(), 4.0);
    high->setValue(12);
    QCOMPARE(*panel.model().x_min, 9.0);
    QCOMPARE(*panel.model().x_max, 12.0);
    clear->click();
    QVERIFY(!panel.model().x_min && !panel.model().x_max);
}

void GraphPropertiesPanelTest::formatBrushPreservesResults()
{
    auto a = make_model(ChartKind::Scatter);
    a.title_font_size = 19;
    a.value_style.color = QStringLiteral("#168493");
    a.show_grid = false;
    a.x_min = -45;
    auto b = make_model(ChartKind::Control);
    b.title = QStringLiteral("第二批");
    b.x_min = 0.25;
    b.values = {6, 7, 9};
    b.value_style.visible = false;
    b.upper_style.visible = false;
    GraphPropertiesPanel from(a), to(b);
    auto* copy = from.findChild<QPushButton*>("copy_chart_format");
    auto* paste = to.findChild<QPushButton*>("paste_chart_format");
    QVERIFY(copy && paste);
    copy->click();
    paste->click();
    const auto result = to.model();
    QCOMPARE(result.title_font_size, 19);
    QCOMPARE(result.value_style.color, a.value_style.color);
    QVERIFY(!result.show_grid && !result.value_style.visible && !result.upper_style.visible);
    QCOMPARE(result.title, b.title);
    QCOMPARE(result.values, b.values);
    QCOMPARE(result.upper, b.upper);
    QCOMPARE(*result.x_min, 0.25);

    b.value_style.point_style = ChartPointStyle::None;
    b.value_style.opacity = 0;
    to.set_model(b);
    to.findChild<QPushButton*>("copy_chart_format")->click();
    from.findChild<QPushButton*>("paste_chart_format")->click();
    QCOMPARE(from.model().value_style.point_style, a.value_style.point_style);
    QCOMPARE(from.model().value_style.opacity, a.value_style.opacity);
}

void GraphPropertiesPanelTest::seriesEditsStayOnSelectedObject()
{
    auto m = make_model(ChartKind::Control);
    m.series.resize(2);
    m.series[0].label = m.series[1].label = QStringLiteral("批次");
    m.series[1].style.point_style = ChartPointStyle::Square;
    m.series[1].show_points = false;
    GraphPropertiesPanel panel(m);
    panel.show();
    panel.set_selected_series(1);
    auto* width = panel.findChild<QDoubleSpinBox*>("series_line_width");
    auto* size = panel.findChild<QDoubleSpinBox*>("series_point_size");
    QVERIFY(width && size);
    width->setValue(4);
    size->setValue(7);
    panel.set_selected_series(0);
    QVERIFY(panel.flush_pending());
    QCOMPARE(panel.model().series[1].style.line_width, 4.0);
    QCOMPARE(panel.model().series[1].style.point_size, 7.0);
    QVERIFY(!panel.model().series[1].show_points);
    QCOMPARE(panel.model().series[1].style.point_style, ChartPointStyle::Square);
    QCOMPARE(panel.model().series[0].style.line_width, m.series[0].style.line_width);
    panel.set_selected_path(QStringLiteral("图形 > 数据点 1"));
    width->setValue(3);
    QCOMPARE(panel.model().value_style.line_width, 3.0);
    QCOMPARE(panel.model().series[1].style.line_width, 4.0);
}

QTEST_MAIN(GraphPropertiesPanelTest)
#include "graph_properties_panel_test.moc"
