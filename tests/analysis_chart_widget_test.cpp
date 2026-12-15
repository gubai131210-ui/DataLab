#include "ui/analysis_chart_widget.h"

#include "ui/graph_properties_panel.h"

#include <QApplication>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QPushButton>
#include <QContextMenuEvent>
#include <QClipboard>
#include <QMenu>
#include <QMimeData>
#include <QPointer>
#include <QTest>
#include <QTimer>

class AnalysisChartWidgetTest final : public QObject {
    Q_OBJECT

private slots:
    void editAndUndoWithoutChangingData();
    void resetAxesRestoresViewAndUndo();
    void scatterLabelsAreRendered();
    void controlCaptionAndLegend();
    void doubleClickDoesNotOpenGraphProperties();
    void contextMenuProvidesGraphPropertiesAction();
    void closingChartClosesItsContextMenu();
    void browseModeKeepsChartSurface();
    void copyToClipboardPublishesImageMime();
    void copyIncludesVisibilityFootnoteWhenHidden();
    void ctrlCOnSurfaceCopiesChart();
};

ChartModel make_chart_model()
{
    ChartModel model;
    model.kind = ChartKind::Scatter;
    model.values = {1.0, 2.0, 3.0};
    model.x_values = {1.0, 2.0, 3.0};
    return model;
}

void AnalysisChartWidgetTest::doubleClickDoesNotOpenGraphProperties()
{
    AnalysisChartWidget widget;
    widget.set_model(make_chart_model());
    widget.resize(640, 420);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));

    QTest::mouseDClick(&widget, Qt::LeftButton, Qt::NoModifier, QPoint(320, 210));
    QVERIFY(QApplication::activeModalWidget() == nullptr);
}

void AnalysisChartWidgetTest::contextMenuProvidesGraphPropertiesAction()
{
    AnalysisChartWidget widget;
    widget.set_model(make_chart_model());
    widget.resize(640, 420);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));

    bool has_edit_action = false;
    const QPoint local_position(320, 210);
    QContextMenuEvent event(
        QContextMenuEvent::Mouse,
        local_position,
        widget.mapToGlobal(local_position));
    QTimer::singleShot(0, [&has_edit_action]() {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if (menu != nullptr) {
            for (QAction* action : menu->actions()) {
                if (action->text().contains(QStringLiteral("编辑图形"))) {
                    has_edit_action = true;
                    menu->setActiveAction(action);
                    QTest::keyClick(menu, Qt::Key_Return);
                    break;
                }
            }
            menu->close();
        }
    });
    QApplication::sendEvent(&widget, &event);

    QVERIFY(event.isAccepted());
    QVERIFY(has_edit_action);
    auto* properties = widget.findChild<QWidget*>(QStringLiteral("graph_properties_panel"));
    QVERIFY(properties != nullptr);
    QVERIFY(properties->isVisible());
}

void AnalysisChartWidgetTest::closingChartClosesItsContextMenu()
{
    QPointer<AnalysisChartWidget> chart = new AnalysisChartWidget;
    chart->set_model(make_chart_model());
    chart->show();
    QVERIFY(QTest::qWaitForWindowExposed(chart));
    const QPoint position(80, 80);
    QContextMenuEvent event(QContextMenuEvent::Mouse, position, chart->mapToGlobal(position));
    bool timed_out = false;
    QTimer fallback;
    fallback.setSingleShot(true);
    connect(&fallback, &QTimer::timeout, this, [&timed_out] {
        timed_out = true;
        if (auto* popup = QApplication::activePopupWidget()) {
            popup->close();
        }
    });
    fallback.start(1000);
    QTimer::singleShot(0, this, [chart] { delete chart.data(); });
    QApplication::sendEvent(chart, &event);
    QVERIFY(chart.isNull());
    QVERIFY(!timed_out);
    QVERIFY(QApplication::activePopupWidget() == nullptr);
}

void AnalysisChartWidgetTest::browseModeKeepsChartSurface()
{
    AnalysisChartWidget widget;
    widget.set_model(make_chart_model());
    widget.resize(640, 420);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));
    const auto* surface = widget.findChild<QWidget*>(QStringLiteral("chart_surface"));
    QVERIFY(surface != nullptr);
    QVERIFY(surface->width() >= 600);
    QVERIFY(widget.findChild<QWidget*>(QStringLiteral("graph_properties_panel")) == nullptr);
}

void AnalysisChartWidgetTest::copyToClipboardPublishesImageMime()
{
    AnalysisChartWidget widget;
    widget.set_model(make_chart_model());
    widget.resize(640, 420);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));

    QVERIFY(widget.copy_to_clipboard());
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    QVERIFY(mime != nullptr);
    QVERIFY(mime->hasImage());
    QVERIFY(mime->hasFormat(QStringLiteral("image/png")));
    QVERIFY(mime->hasFormat(QStringLiteral("image/bmp")));
    QVERIFY(!QApplication::clipboard()->image().isNull());
}

void AnalysisChartWidgetTest::copyIncludesVisibilityFootnoteWhenHidden()
{
    AnalysisChartWidget widget;
    widget.set_model(make_chart_model());
    widget.resize(640, 420);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));
    QVERIFY(widget.copy_to_clipboard());
    const int base_height = QApplication::clipboard()->image().height();

    widget.set_row_visibility_summary(1, 2, 30, 35);
    QVERIFY(widget.copy_to_clipboard());
    const QImage with_footnote = QApplication::clipboard()->image();
    QVERIFY(!with_footnote.isNull());
    QVERIFY(with_footnote.height() > base_height);
}

void AnalysisChartWidgetTest::ctrlCOnSurfaceCopiesChart()
{
    AnalysisChartWidget widget;
    widget.set_model(make_chart_model());
    widget.resize(640, 420);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));

    QWidget* surface = widget.findChild<QWidget*>(QStringLiteral("chart_surface"));
    QVERIFY(surface != nullptr);

    QApplication::clipboard()->clear();
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier, QPoint(120, 120));
    QVERIFY(surface->hasFocus());
    QTest::keyClick(surface, Qt::Key_C, Qt::ControlModifier);

    const QMimeData* mime = QApplication::clipboard()->mimeData();
    QVERIFY(mime != nullptr);
    QVERIFY(mime->hasImage());
    QVERIFY(mime->hasFormat(QStringLiteral("image/png")));
}

void AnalysisChartWidgetTest::editAndUndoWithoutChangingData()
{
    auto model = make_chart_model();
    model.title = QStringLiteral("批次测量");
    model.subtitle = QStringLiteral("试验批 B-07  ·  36 个样本");
    model.values.clear();
    model.x_values.clear();
    for (int i = 0; i < 36; ++i) {
        const double temperature = 18 + 0.3 * i;
        model.x_values.push_back(temperature);
        model.values.push_back(30 + 1.2 * temperature + 0.55 * ((i * 7) % 13 - 6));
    }
    ChartSeries trend;
    trend.label = QStringLiteral("参考趋势");
    trend.x_values = {18.0, 28.5};
    trend.values = {51.6, 64.2};
    trend.style.color = QStringLiteral("#CE772C");
    trend.style.line_style = ChartLineStyle::Dash;
    model.series.push_back(trend);
    model.value_style.color = QStringLiteral("#087E86");
    model.value_style.point_size = 4.2;
    model.x_axis_title = QStringLiteral("温度 (℃)");
    model.y_axis_title = QStringLiteral("强度 (N)");
    AnalysisChartWidget widget;
    widget.set_model(model);
    widget.set_row_visibility_summary(0, 0, model.values.size(), model.values.size());
    widget.resize(1060, 570);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));
    auto* surface = widget.findChild<QWidget*>("chart_surface");
    QVERIFY(surface);
    QTest::mouseDClick(surface, Qt::LeftButton, Qt::NoModifier, QPoint(15, 8));
    auto* panel = widget.findChild<GraphPropertiesPanel*>();
    QVERIFY(panel && panel->isVisible());
    auto* title = panel->findChild<QLineEdit*>("chart_title");
    auto* undo = panel->findChild<QPushButton*>("undo_chart");
    auto* redo = panel->findChild<QPushButton*>("redo_chart");
    auto* done = panel->findChild<QPushButton*>("close_panel");
    QVERIFY(title && undo && redo && done);
    ChartModel current;
    connect(&widget, &AnalysisChartWidget::display_properties_changed,
            [&](const ChartModel& m) { current = m; });
    title->setText(QStringLiteral("新批次强度"));
    QVERIFY(panel->flush_pending());
    auto* apply = panel->findChild<QPushButton*>("apply_changes");
    QVERIFY(apply);
    apply->click();
    undo->click();
    QCOMPARE(current.title, model.title);
    apply->click();
    QVERIFY(redo->isEnabled());
    redo->click();
    QCOMPARE(current.title, QStringLiteral("新批次强度"));
    QCOMPARE(current.values, model.values);
    const auto capture = qEnvironmentVariable("DATALAB_CHART_CAPTURE");
    if (!capture.isEmpty()) {
        QApplication::processEvents();
        QVERIFY(widget.grab().save(capture + QStringLiteral("/editor.png")));
        panel->set_selected_path(QStringLiteral("坐标轴"));
        QApplication::processEvents();
        QVERIFY(widget.grab().save(capture + QStringLiteral("/axis.png")));
        panel->set_selected_path(QStringLiteral("图形 > 数据点 1"));
        QApplication::processEvents();
        QVERIFY(widget.grab().save(capture + QStringLiteral("/data.png")));
    }
    panel->set_selected_path(QStringLiteral("图形 > 数据点 1"));
    auto* width = panel->findChild<QDoubleSpinBox*>("series_line_width");
    QVERIFY(width && !width->isVisible());
    widget.resize(610, 680);
    QApplication::processEvents();
    QVERIFY(panel->y() >= surface->geometry().bottom());
    QVERIFY(panel->width() <= widget.width());
    panel->set_selected_path(QStringLiteral("图形"));
    title->setText(QStringLiteral("最后修改"));
    done->click();
    QVERIFY(panel->isHidden());
    QCOMPARE(current.title, QStringLiteral("最后修改"));
}

void AnalysisChartWidgetTest::resetAxesRestoresViewAndUndo()
{
    auto model = make_chart_model();
    model.view.zoom_factor = 2.5;
    model.view.pan_offset = QPointF(3, -8);
    AnalysisChartWidget widget;
    widget.set_model(model);
    widget.resize(900, 540);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));
    auto* surface = widget.findChild<QWidget*>("chart_surface");
    QVERIFY(surface);
    QTest::mouseDClick(surface, Qt::LeftButton, Qt::NoModifier, QPoint(15, 8));
    auto* panel = widget.findChild<GraphPropertiesPanel*>();
    QVERIFY(panel);
    ChartModel current;
    connect(&widget, &AnalysisChartWidget::display_properties_changed,
            [&](const ChartModel& m) { current = m; });
    panel->set_selected_path(QStringLiteral("坐标轴"));
    auto* fit = panel->findChild<QPushButton*>("automatic_axes");
    auto* undo = panel->findChild<QPushButton*>("undo_chart");
    QVERIFY(fit && undo);
    fit->click();
    QCOMPARE(current.view.zoom_factor, 1.0);
    QCOMPARE(current.view.pan_offset, QPointF());
    auto* high = panel->findChild<QDoubleSpinBox*>("x_max");
    QVERIFY(high && high->value() >= 3.0 && !current.x_max.has_value());
    undo->click();
    QCOMPARE(current.view.zoom_factor, 2.5);
    QCOMPARE(current.view.pan_offset, model.view.pan_offset);
    auto* automatic = panel->findChild<QCheckBox*>("x_max_auto");
    QVERIFY(automatic);
    automatic->setChecked(false);
    high->setValue(20.0);
    QVERIFY(panel->flush_pending());
    QCOMPARE(current.view.zoom_factor, 1.0);
    QCOMPARE(current.x_max.value_or(0), 20.0);
    automatic->setChecked(true);
    QVERIFY(panel->flush_pending());
    QVERIFY(!current.x_max && high->value() >= 3.0 && high->value() < 4.0);
    automatic->setChecked(false);
    high->setValue(0.0);
    QVERIFY(!panel->flush_pending());
    QVERIFY(!current.x_max);
    fit->click();
    auto* y_auto = panel->findChild<QCheckBox*>("y_min_auto");
    auto* low = panel->findChild<QDoubleSpinBox*>("y_min");
    QVERIFY(y_auto && low);
    y_auto->setChecked(false);
    low->setValue(10.0);
    QVERIFY(!panel->flush_pending());
    QVERIFY(!current.y_min);
}

void AnalysisChartWidgetTest::controlCaptionAndLegend()
{
    ChartModel m;
    m.kind = ChartKind::Control;
    m.title = QStringLiteral("轴径均值控制图");
    m.subtitle = QStringLiteral("试验批 B-07 · 子组大小 5");
    m.y_axis_title = QStringLiteral("轴径 (mm)");
    m.x_axis_title = QStringLiteral("子组序号");
    for (int i = 0; i < 24; ++i) {
        m.values.push_back(10 + .002 * (i * 7 % 13 - 6) + .001 * (i % 5));
        m.center.push_back(10);
        m.lower.push_back(9.98);
        m.upper.push_back(10.02);
    }
    AnalysisChartWidget widget;
    widget.set_model(m);
    widget.resize(940, 550);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));
    auto* surface = widget.findChild<QWidget*>("chart_surface");
    QVERIFY(surface);
    QTest::mouseDClick(surface, Qt::LeftButton, Qt::NoModifier, QPoint(18, 9));
    auto* panel = widget.findChild<GraphPropertiesPanel*>();
    QVERIFY(panel && panel->isVisible());
    panel->set_selected_path(QStringLiteral("图形 > 控制线 / CL"));
    QApplication::processEvents();
    const auto capture = qEnvironmentVariable("DATALAB_CHART_CAPTURE");
    if (!capture.isEmpty()) QVERIFY(widget.grab().save(capture + QStringLiteral("/control.png")));
    const auto with_caption = surface->grab().toImage();
    m.subtitle.clear();
    widget.set_model(m);
    QApplication::processEvents();
    QVERIFY(surface->grab().toImage() != with_caption);
}

void AnalysisChartWidgetTest::scatterLabelsAreRendered()
{
    auto m = make_chart_model();
    ChartSeries line;
    line.label = QStringLiteral("Reference");
    line.x_values = {1, 3};
    line.values = {2, 2};
    m.series.push_back(line);
    AnalysisChartWidget widget;
    widget.resize(760, 480);
    widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&widget));
    auto* surface = widget.findChild<QWidget*>("chart_surface");
    QVERIFY(surface);
    const auto grab = [&] {
        widget.set_model(m);
        QApplication::processEvents();
        return surface->grab().toImage();
    };
    const auto plain = grab();
    m.subtitle = QStringLiteral("Batch 12");
    const auto labeled = grab();
    QVERIFY(plain != labeled);
    m.show_legend = false;
    const auto hidden = grab();
    QVERIFY(hidden != labeled);
    m.axis_font_size = 13;
    QVERIFY(hidden != grab());
}

QTEST_MAIN(AnalysisChartWidgetTest)
#include "analysis_chart_widget_test.moc"
