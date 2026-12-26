#include "reporting/chart_plot_context.h"
#include "reporting/chart_renderer.h"

#include <QtTest/QtTest>

class ChartPlotContextTest final : public QObject {
    Q_OBJECT

private slots:
    void histogramMapperMatchesRendererYRange();
    void histogramLimitsRespectScaleAndOverrides();
    void histogramCurveFollowsSeriesAppearance();
    void histogramAutoRangeIncludesVisiblePeak();
    void histogramBinDataXMapsToCorrectIndex();
    void controlMapperIncludesLimitSeries();
    void controlMapperUsesRealDataRangeNotDefault();
    void correlationGridUsesRendererOrigin();
    void hitToleranceUsesScreenPixels();
    void boxPlotContextMatchesRendererRange();
};

void ChartPlotContextTest::histogramMapperMatchesRendererYRange()
{
    ChartModel model;
    model.kind = ChartKind::Histogram;
    model.histogram_edges = {0.0, 1.0, 2.0, 3.0};
    model.histogram_counts = {4.0, 10.0, 2.0};

    const QRectF area(0.0, 0.0, 640.0, 480.0);
    const ChartPlotContext context = build_histogram_plot_context(model, area);

    QVERIFY(context.valid);
    QCOMPARE(context.mapper.y_min(), 0.0);
    QCOMPARE(context.mapper.y_max(), 11.5);
}

void ChartPlotContextTest::histogramLimitsRespectScaleAndOverrides()
{
    ChartModel model;
    model.kind = ChartKind::Histogram;
    model.histogram_edges = {19.98, 20.0, 20.02};
    model.histogram_counts = {20, 30};
    model.lsl = 19.965;
    model.usl = 20.035;
    const QRectF area(0, 0, 640, 360);
    const auto full = build_histogram_plot_context(model, area);
    QVERIFY(full.valid && full.mapper.x_min() < *model.lsl && full.mapper.x_max() > *model.usl);
    QCOMPARE(full.mapper.to_data(full.mapper.to_pixel(20.01, 3)).x(), 20.01);
    model.target = 500.0;
    const auto distant = build_histogram_plot_context(model, area);
    QCOMPARE(distant.mapper.x_max(), full.mapper.x_max());
    model.x_min = 19.99;
    model.x_max = 20.01;
    const auto limited = build_histogram_plot_context(model, area);
    QCOMPARE(limited.mapper.x_min(), 19.99);
    QCOMPARE(limited.mapper.x_max(), 20.01);
}

void ChartPlotContextTest::histogramAutoRangeIncludesVisiblePeak()
{
    ChartModel model;
    model.kind = ChartKind::Histogram;
    model.histogram_edges = {0, 1, 2, 3, 4};
    model.histogram_counts = {25, 25, 25, 25};
    model.process_mean = 2.0;
    model.within_sigma = 0.5;
    model.series.resize(1);
    const auto upper = [&] {
        return build_histogram_plot_context(model, QRectF(0, 0, 640, 360)).mapper.y_max();
    };
    QCOMPARE(upper(), 79.78845608028654 * 1.15);
    model.lsl = -2.0;
    model.usl = 7.0;
    QCOMPARE(upper(), 79.78845608028654 * 1.15);
    model.series[0].style.visible = false;
    QCOMPARE(upper(), 25 * 1.15);
    model.series[0].style.visible = true;
    model.y_max = 50;
    QCOMPARE(upper(), 50.0);
}

void ChartPlotContextTest::histogramCurveFollowsSeriesAppearance()
{
    ChartModel model;
    model.kind = ChartKind::Histogram;
    model.histogram_edges = {0, 1, 2, 3};
    model.histogram_counts = {3, 7, 2};
    model.process_mean = 1.5;
    model.within_sigma = 0.8;
    model.show_legend = false;
    model.series.resize(1);
    model.series.front().style.color = "#ed11e9";
    model.series.front().style.line_width = 3;
    const auto has_curve = [&] {
        const auto image = ChartRenderer::render_to_pixmap(model, QSize(640, 400), 1.0).toImage();
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const auto pixel = image.pixelColor(x, y);
                if (pixel.red() > 190 && pixel.blue() > 190 && pixel.green() < 80) return true;
            }
        }
        return false;
    };
    QVERIFY(has_curve());
    model.series.front().style.visible = false;
    QVERIFY(!has_curve());
    model.series.front().style.visible = true;
    model.series.front().style.opacity = 0.0;
    QVERIFY(!has_curve());
}

void ChartPlotContextTest::histogramBinDataXMapsToCorrectIndex()
{
    ChartModel model;
    model.kind = ChartKind::Histogram;
    model.histogram_edges = {0.0, 1.0, 2.0, 3.0};
    model.histogram_counts = {4.0, 10.0, 2.0};

    const QRectF area(0.0, 0.0, 640.0, 480.0);
    const ChartPlotContext context = build_histogram_plot_context(model, area);
    QVERIFY(context.valid);

    const double x = context.mapper.to_data(context.mapper.to_pixel(1.5, 0.0)).x();
    QVERIFY(x >= 1.0 && x < 2.0);
}

void ChartPlotContextTest::controlMapperIncludesLimitSeries()
{
    ChartModel model;
    model.kind = ChartKind::Control;
    model.values = {1.0, 2.0, 3.0};
    model.lower = {0.5, 0.5, 0.5};
    model.upper = {4.0, 4.0, 4.0};

    const QRectF area(0.0, 0.0, 640.0, 480.0);
    const ChartPlotContext context = build_control_plot_context(model, area);

    QVERIFY(context.valid);
    QVERIFY(context.mapper.y_min() < 1.0);
    QVERIFY(context.mapper.y_max() > 3.0);
}

void ChartPlotContextTest::controlMapperUsesRealDataRangeNotDefault()
{
    ChartModel model;
    model.kind = ChartKind::Control;
    model.values = {20.1, 20.3, 20.4, 20.2};

    const QRectF area(0.0, 0.0, 640.0, 480.0);
    const ChartPlotContext context = build_control_plot_context(model, area);

    QVERIFY(context.valid);
    QVERIFY(context.mapper.y_min() < 20.1);
    QVERIFY(context.mapper.y_max() > 20.4);
    QVERIFY(context.mapper.y_max() != 1.0);
    QVERIFY(!(context.mapper.y_min() == 0.0 && context.mapper.y_max() == 1.0));
}

void ChartPlotContextTest::correlationGridUsesRendererOrigin()
{
    ChartModel model;
    model.kind = ChartKind::Correlation;
    model.matrix_labels = {QStringLiteral("A"), QStringLiteral("B")};
    model.matrix_values = {{1.0, 0.5}, {0.5, 1.0}};

    const QRectF area(0.0, 0.0, 640.0, 480.0);
    const ChartMatrixGridLayout layout = build_correlation_grid_layout(model, area);

    QVERIFY(layout.valid);
    QCOMPARE(layout.origin.x(), area.left() + 120.0);
    QCOMPARE(layout.origin.y(), area.top() + 52.0);
}

void ChartPlotContextTest::hitToleranceUsesScreenPixels()
{
    ChartModel model;
    model.view.zoom_factor = 2.0;
    QCOMPARE(chart_hit_tolerance_pixels(model, 28.0), 28.0);
}

void ChartPlotContextTest::boxPlotContextMatchesRendererRange()
{
    ChartModel model;
    model.kind = ChartKind::BoxPlot;
    model.box_min = {1.0, 2.0};
    model.box_q1 = {2.0, 3.0};
    model.box_median = {3.0, 4.0};
    model.box_q3 = {4.0, 5.0};
    model.box_max = {10.0, 6.0};

    const QRectF area(0.0, 0.0, 640.0, 480.0);
    const ChartPlotContext context = build_box_plot_context(model, area);

    QVERIFY(context.valid);
    QVERIFY(context.mapper.y_min() < 1.0);
    QVERIFY(context.mapper.y_max() > 10.0);
}

QTEST_MAIN(ChartPlotContextTest)
#include "chart_plot_context_test.moc"
