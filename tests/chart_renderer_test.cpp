#include "reporting/chart_adapter.h"
#include "reporting/chart_renderer.h"
#include "reporting/chart_plot_context.h"

#include "domain/report_text_catalog.h"

#include <QColor>
#include <QGuiApplication>
#include <QImage>
#include <QtTest/QtTest>

class ChartRendererTest final : public QObject {
    Q_OBJECT

private slots:
    void renderToPixmapProducesNonEmptyImage();
    void scatterTicksRemainVisibleOnLargeOffsets();
    void themePresetChangesBackgroundColor();
    void printThemeKeepsLightBackground();
    void unknownPresetFallsBackToDefault();
    void emptyChartUsesReportLocaleForNoDataText();
    void customYRangeAndDataRegionFillRender();
    void histogramCurveLegendRoundTrips();
    void singleDifferenceIntervalShowsZeroReference();
};

ChartModel sample_control_model()
{
    ChartModel model;
    model.title = QStringLiteral("测试控制图");
    model.values = {1.0, 2.0, 3.0, 2.5};
    model.center = {2.0, 2.0, 2.0, 2.0};
    model.lower = {1.0, 1.0, 1.0, 1.0};
    model.upper = {3.0, 3.0, 3.0, 3.0};
    model.source_rows = {0, 1, 2, 3};
    return model;
}

QRgb corner_pixel(const ChartModel& model)
{
    const QPixmap pixmap = ChartRenderer::render_to_pixmap(model, QSize(320, 160), 1.0);
    const QImage image = pixmap.toImage();
    return image.pixel(0, 0);
}

void ChartRendererTest::renderToPixmapProducesNonEmptyImage()
{
    ChartModel model = sample_control_model();
    const QPixmap pixmap = ChartRenderer::render_to_pixmap(model, QSize(640, 320), 2.0);
    QVERIFY(!pixmap.isNull());
    QCOMPARE(pixmap.devicePixelRatio(), 2.0);
    QCOMPARE(pixmap.width(), 1280);
    QCOMPARE(pixmap.height(), 640);
}

void ChartRendererTest::scatterTicksRemainVisibleOnLargeOffsets()
{
    ChartModel model;
    model.kind = ChartKind::Scatter;
    model.x_values = {1e12, 1e12 + 0.001, 1e12 + 0.002};
    model.values = model.x_values;
    model.show_grid = false;
    const QSize size(860, 520);
    const auto image = ChartRenderer::render_to_pixmap(model, size).toImage();
    const auto plot = build_scatter_plot_context(model, QRectF(QPointF(), size)).plot;
    const auto ink = [&](QRect area) {
        for (int y = area.top(); y <= area.bottom(); ++y) {
            for (int x = area.left(); x <= area.right(); ++x) {
                if (qGray(image.pixel(x, y)) < 180) {
                    return true;
                }
            }
        }
        return false;
    };
    for (int i = 0; i <= 5; ++i) {
        const int x = qRound(plot.left() + plot.width() * i / 5);
        const int y = qRound(plot.bottom() - plot.height() * i / 5);
        QVERIFY(ink(QRect(x - 34, qRound(plot.bottom()) + 2, 68, 15)));
        QVERIFY(ink(QRect(qRound(plot.left()) - 34, y - 8, 30, 16)));
    }
}

void ChartRendererTest::themePresetChangesBackgroundColor()
{
    ChartModel light = sample_control_model();
    light.theme_preset = QStringLiteral("default");
    ChartModel dark = sample_control_model();
    dark.theme_preset = QStringLiteral("dark");
    const QRgb light_pixel = corner_pixel(light);
    const QRgb dark_pixel = corner_pixel(dark);
    QVERIFY(light_pixel != dark_pixel);
    QCOMPARE(QColor(dark_pixel).red(), 0x1e);
    QCOMPARE(QColor(dark_pixel).green(), 0x1e);
    QCOMPARE(QColor(dark_pixel).blue(), 0x1e);
}

void ChartRendererTest::printThemeKeepsLightBackground()
{
    ChartModel print_model = sample_control_model();
    print_model.theme_preset = QStringLiteral("print");
    const QColor print_color(corner_pixel(print_model));
    QVERIFY(print_color.red() >= 250);
    QVERIFY(print_color.green() >= 250);
    QVERIFY(print_color.blue() >= 250);
}

void ChartRendererTest::unknownPresetFallsBackToDefault()
{
    ChartModel fallback = sample_control_model();
    fallback.theme_preset = QStringLiteral("unknown-theme");
    ChartModel def = sample_control_model();
    def.theme_preset = QStringLiteral("default");
    QCOMPARE(corner_pixel(fallback), corner_pixel(def));
}

void ChartRendererTest::emptyChartUsesReportLocaleForNoDataText()
{
    QCOMPARE(
        QString::fromStdString(datalab::domain::resolve_report_text(
                                   "chart.no_displayable_data", "en-US")
                                   .text),
        QStringLiteral("No displayable data"));
    ChartModel model;
    model.language_tag = "en-US";
    const QPixmap pixmap = ChartRenderer::render_to_pixmap(model, QSize(240, 120), 1.0);
    QVERIFY(!pixmap.isNull());
}

void ChartRendererTest::customYRangeAndDataRegionFillRender()
{
    ChartModel model = sample_control_model();
    model.y_min = 0.0;
    model.y_max = 10.0;
    model.x_min = 0.0;
    model.x_max = 5.0;
    model.data_region_fill = QStringLiteral("#fff3e0");
    const QPixmap pixmap = ChartRenderer::render_to_pixmap(model, QSize(320, 160), 1.0);
    QVERIFY(!pixmap.isNull());
    ChartModel missing;
    missing.theme_preset = QStringLiteral("default");
    missing.values = {1.0, 2.0};
    const QPixmap auto_scale = ChartRenderer::render_to_pixmap(missing, QSize(320, 160), 1.0);
    QVERIFY(!auto_scale.isNull());
}

void ChartRendererTest::singleDifferenceIntervalShowsZeroReference()
{
    datalab::domain::PlotSpec plot;
    plot.kind = datalab::domain::PlotKind::interval;
    plot.values = {-4.0};
    plot.interval_lower = {-5.0};
    plot.interval_upper = {-3.0};
    plot.target = 0.0;
    auto model = chart_model_from_plot(plot);
    model.show_grid = false;
    const QSize size(480, 240);
    const auto context = build_interval_plot_context(model, QRectF(0, 0, size.width(), size.height()));
    QVERIFY(context.valid && context.mapper.y_min() < -5.0 && context.mapper.y_max() > 0.0);
    const auto with_line = ChartRenderer::render_to_pixmap(model, size, 1.0).toImage();
    model.y_min = context.mapper.y_min();
    model.y_max = context.mapper.y_max();
    model.target.reset();
    const auto without_line = ChartRenderer::render_to_pixmap(model, size, 1.0).toImage();
    const int y = qRound(context.mapper.to_pixel(0.0, 0.0).y());
    int changed = 0;
    for (int x = qRound(context.plot.left()) + 3; x < context.plot.right() - 3; ++x) {
        for (int row = y - 1; row <= y + 1; ++row) {
            if (with_line.pixel(x, row) != without_line.pixel(x, row)) {
                ++changed;
                break;
            }
        }
    }
    QVERIFY(changed > context.plot.width() / 3.0);
}

void ChartRendererTest::histogramCurveLegendRoundTrips()
{
    datalab::domain::PlotSpec plot;
    plot.kind = datalab::domain::PlotKind::histogram;
    plot.histogram_edges = {0.0, 1.0, 2.0};
    plot.histogram_counts = {1.0, 2.0};
    plot.process_mean = 1.0;
    plot.within_sigma = 0.5;
    plot.overall_sigma = 0.6;
    plot.lsl = 0.0;
    plot.usl = 2.0;
    plot.target = 1.0;
    datalab::domain::PlotSeries within;
    within.label = "Within";
    within.style.color = "#455a64";
    plot.series.push_back(within);
    datalab::domain::PlotSeries overall;
    overall.label = "Overall";
    overall.style.color = "#c62828";
    plot.series.push_back(overall);

    const ChartModel model = chart_model_from_plot(plot);
    QCOMPARE(model.series.size(), std::size_t{2});
    QCOMPARE(model.series[0].label, QStringLiteral("Within"));
    QCOMPARE(model.series[1].label, QStringLiteral("Overall"));
    QCOMPARE(model.lsl, plot.lsl);
    const datalab::domain::PlotSpec restored = plot_from_chart_model(model);
    QCOMPARE(restored.series.size(), std::size_t{2});
    QCOMPARE(restored.series[0].label, std::string{"Within"});
    QCOMPARE(restored.series[1].label, std::string{"Overall"});
    const QPixmap pixmap = ChartRenderer::render_to_pixmap(model, QSize(320, 200), 1.0);
    QVERIFY(!pixmap.isNull());
}

QTEST_MAIN(ChartRendererTest)

#include "chart_renderer_test.moc"
