#include "reporting/chart_renderer.h"

#include "domain/report_text_catalog.h"
#include "domain/statistics/normal_distribution.h"
#include "domain/statistics/special_cause_rule_catalog.h"
#include "reporting/chart_coordinate_mapper.h"
#include "reporting/chart_geometry.h"
#include "reporting/chart_downsampling.h"
#include "reporting/chart_pixel_coverage.h"
#include "reporting/chart_interaction.h"
#include "reporting/chart_plot_context.h"
#include "reporting/chart_series_contract.h"

#include <QFontMetricsF>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QDateTime>
#include <QtCore/QHash>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>

namespace {

using datalab::reporting::chart_series_is_visible;
using datalab::reporting::worksheet_series;
using datalab::reporting::chart_series_opacity;

bool english_chart(const ChartModel& model)
{
    return model.language_tag == "en" || model.language_tag.rfind("en-", 0) == 0;
}

QString no_displayable_data_text(const ChartModel& model)
{
    const std::string language_tag =
        model.language_tag.empty() ? std::string("zh-CN") : model.language_tag;
    return QString::fromStdString(
        datalab::domain::resolve_report_text("chart.no_displayable_data", language_tag)
            .text);
}

QVector<double> finite_values(const std::vector<double>& values)
{
    QVector<double> result;
    for (const double value : values) {
        if (std::isfinite(value)) {
            result.append(value);
        }
    }
    return result;
}

Qt::PenStyle qt_line_style(const ChartLineStyle style)
{
    switch (style) {
    case ChartLineStyle::Dash: return Qt::DashLine;
    case ChartLineStyle::Dot: return Qt::DotLine;
    case ChartLineStyle::DashDot: return Qt::DashDotLine;
    case ChartLineStyle::Solid:
    default: return Qt::SolidLine;
    }
}

QColor series_color(const ChartSeries& series)
{
    QColor color(series.style.color);
    if (!color.isValid()) color = QColor("#455a64");
    color.setAlphaF(color.alphaF() * chart_series_opacity(series.style));
    return color;
}

QColor series_fill_color(const ChartSeries& series, QColor fallback)
{
    const QColor configured(series.style.fill_color);
    if (configured.isValid()) fallback = configured;
    fallback.setAlphaF(fallback.alphaF() * chart_series_opacity(series.style));
    return fallback;
}

double series_x(const ChartSeries& series, std::size_t index)
{
    return index < series.x_values.size() ? series.x_values[index] : static_cast<double>(index);
}

bool finite_band_point(const ChartSeries& series, std::size_t index)
{
    return std::isfinite(series_x(series, index))
        && std::isfinite(series.lower[index]) && std::isfinite(series.upper[index]);
}

void draw_confidence_band(QPainter& painter, const ChartSeries& series,
                          const ChartCoordinateMapper& mapper)
{
    const std::size_t count = std::min(series.lower.size(), series.upper.size());
    std::size_t begin = 0;
    while (begin < count) {
        while (begin < count && !finite_band_point(series, begin)) ++begin;
        std::size_t end = begin;
        while (end < count && finite_band_point(series, end)) ++end;
        if (end - begin >= 2) {
            QPainterPath band;
            band.moveTo(mapper.to_pixel(series_x(series, begin), series.lower[begin]));
            for (std::size_t index = begin + 1; index < end; ++index)
                band.lineTo(mapper.to_pixel(series_x(series, index), series.lower[index]));
            for (std::size_t index = end; index-- > begin;)
                band.lineTo(mapper.to_pixel(series_x(series, index), series.upper[index]));
            band.closeSubpath();
            painter.fillPath(band, series_fill_color(series, QColor(144, 202, 249, 75)));
        }
        begin = end;
    }
}

void draw_point(
    QPainter& painter, const QPointF& point, const ChartPointStyle style, const double size)
{
    const double safe_size = std::clamp(size, 1.0, 12.0);
    switch (style) {
    case ChartPointStyle::Square:
        painter.drawRect(QRectF(point.x() - safe_size, point.y() - safe_size,
                                safe_size * 2.0, safe_size * 2.0));
        break;
    case ChartPointStyle::Triangle: {
        QPolygonF triangle;
        triangle << QPointF(point.x(), point.y() - safe_size)
                 << QPointF(point.x() + safe_size, point.y() + safe_size)
                 << QPointF(point.x() - safe_size, point.y() + safe_size);
        painter.drawPolygon(triangle);
        break;
    }
    case ChartPointStyle::Cross:
        painter.save();
        if (painter.pen().style() == Qt::NoPen) painter.setPen(QPen(painter.brush().color(), 1.2));
        painter.drawLine(QPointF(point.x() - safe_size, point.y() - safe_size),
                         QPointF(point.x() + safe_size, point.y() + safe_size));
        painter.drawLine(QPointF(point.x() - safe_size, point.y() + safe_size),
                         QPointF(point.x() + safe_size, point.y() - safe_size));
        painter.restore();
        break;
    case ChartPointStyle::Circle:
        painter.drawEllipse(point, safe_size, safe_size);
        break;
    case ChartPointStyle::None:
    default:
        break;
    }
}

struct ChartThemeColors {
    QColor background;
    QColor text;
    QColor muted_text;
    QColor grid;
    QColor axis;
};

ChartThemeColors theme_colors(const ChartModel& model)
{
    ChartThemeColors colors;
    const QString preset = model.theme_preset.toLower();
    if (preset == QStringLiteral("dark")) {
        colors.background = QColor(QStringLiteral("#1e1e1e"));
        colors.text = QColor(QStringLiteral("#e0e0e0"));
        colors.muted_text = QColor(QStringLiteral("#9e9e9e"));
        colors.grid = QColor(QStringLiteral("#3a3a3a"));
        colors.axis = QColor(QStringLiteral("#bdbdbd"));
        return colors;
    }
    if (preset == QStringLiteral("print")) {
        colors.background = QColor(QStringLiteral("#ffffff"));
        colors.text = QColor(QStringLiteral("#000000"));
        colors.muted_text = QColor(QStringLiteral("#424242"));
        colors.grid = QColor(QStringLiteral("#d0d0d0"));
        colors.axis = QColor(QStringLiteral("#000000"));
        return colors;
    }
    colors.background = QColor(QStringLiteral("#ffffff"));
    colors.text = QColor(QStringLiteral("#263238"));
    colors.muted_text = QColor(QStringLiteral("#5d6872"));
    colors.grid = QColor(QStringLiteral("#e3e7eb"));
    colors.axis = QColor(QStringLiteral("#263238"));
    const QColor custom_grid(model.grid_color);
    if (custom_grid.isValid()
        && model.grid_color.compare(QStringLiteral("#e3e7eb"), Qt::CaseInsensitive) != 0) {
        colors.grid = custom_grid;
    }
    return colors;
}

QRectF plot_rect(const QRectF& area)
{
    return chart_geometry::plot_rect(area, ChartKind::Control);
}

QRectF pareto_plot_rect(const QRectF& area)
{
    return chart_geometry::plot_rect(area, ChartKind::Pareto);
}

void apply_custom_y_range(double& y_min, double& y_max, const ChartModel& model)
{
    const bool custom_min = model.y_min.has_value() && std::isfinite(*model.y_min);
    const bool custom_max = model.y_max.has_value() && std::isfinite(*model.y_max);
    if (custom_min) {
        y_min = *model.y_min;
    }
    if (custom_max) {
        y_max = *model.y_max;
    }
    if (custom_min && custom_max && !(y_min < y_max)) {
        const double mid = 0.5 * (y_min + y_max);
        y_min = mid - 1.0;
        y_max = mid + 1.0;
    }
}

void apply_custom_x_range(double& x_min, double& x_max, const ChartModel& model)
{
    const bool custom_min = model.x_min.has_value() && std::isfinite(*model.x_min);
    const bool custom_max = model.x_max.has_value() && std::isfinite(*model.x_max);
    if (custom_min) {
        x_min = *model.x_min;
    }
    if (custom_max) {
        x_max = *model.x_max;
    }
    if (custom_min && custom_max && !(x_min < x_max)) {
        const double mid = 0.5 * (x_min + x_max);
        x_min = mid - 1.0;
        x_max = mid + 1.0;
    }
}

void fill_data_region(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    if (model.data_region_fill.isEmpty()) {
        return;
    }
    const QColor fill(model.data_region_fill);
    if (!fill.isValid() || fill.alpha() == 0) {
        return;
    }
    const QRectF plot = model.kind == ChartKind::Pareto
        ? pareto_plot_rect(area) : plot_rect(area);
    painter.fillRect(plot, fill);
}

void draw_title_and_axes(
    QPainter& painter,
    const QRectF& area,
    const QRectF& plot,
    const ChartModel& model)
{
    painter.setPen(theme_colors(model).text);
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), model.title_font_size, QFont::Bold));
    painter.drawText(QRectF(area.left(), area.top(), area.width(), 26.0),
                     Qt::AlignCenter, model.title);
    if (!model.subtitle.isEmpty()) {
        painter.setFont(QFont(QStringLiteral("Microsoft YaHei"),
                               std::max(6, model.axis_font_size - 1)));
        const bool shared = model.kind == ChartKind::Control && model.show_legend;
        const double width = shared ? std::max(0.0, area.width() * 0.40 - 14.0) : area.width();
        const auto metrics = QFontMetricsF(painter.font(), painter.device());
        painter.drawText(QRectF(area.left() + (shared ? 8.0 : 0.0), area.top() + 24.0, width, 18.0),
                         Qt::AlignCenter, metrics.elidedText(model.subtitle, Qt::ElideRight, width));
    }
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), model.axis_font_size));
    painter.drawText(QRectF(plot.left(), area.bottom() - 34.0, plot.width(), 20.0),
                     Qt::AlignCenter, model.x_axis_title);
    painter.save();
    painter.translate(area.left() + 14.0, plot.center().y());
    painter.rotate(-90.0);
    painter.drawText(QRectF(-plot.height() / 2.0, -10.0, plot.height(), 20.0),
                     Qt::AlignCenter, model.y_axis_title);
    painter.restore();
}

std::vector<std::size_t> observation_ticks(const ChartPlotContext& context,
                                           const ChartModel& model, double spacing)
{
    const auto& mapper = context.mapper;
    const auto count = model.values.size();
    const double range = mapper.x_max() - mapper.x_min();
    if (!count || !(range > 0) || !std::isfinite(range)) return {};
    const auto slots_count = std::size_t(std::clamp(context.plot.width() / spacing, 1.0, double(count)));
    std::vector<std::size_t> ticks;
    if (model.x_values.empty()) {
        const double scale = range / slots_count;
        const double magnitude = std::pow(10.0, std::floor(std::log10(std::max(1.0, scale))));
        const double unit = scale / magnitude;
        const double step = (unit <= 1 ? 1 : unit <= 2 ? 2 : unit <= 5 ? 5 : 10) * magnitude;
        const auto stride = std::size_t(std::clamp(step, 1.0, double(count)));
        ticks.push_back(0);
        for (std::size_t n = std::max<std::size_t>(2, stride); n <= count; n += stride) {
            ticks.push_back(n - 1);
        }
        return ticks;
    }
    // Subgroup plots have multiple observations per x. Sample screen positions,
    // preserving real coordinates and left-to-right order even for unsorted rows.
    ticks.assign(slots_count + 1, count);
    for (std::size_t i = 0; i < std::min(count, model.x_values.size()); ++i) {
        const double x = model.x_values[i];
        if (!std::isfinite(x) || x < mapper.x_min() || x > mapper.x_max()) continue;
        const double scaled = (x - mapper.x_min()) / range * slots_count;
        const auto bucket = std::min(slots_count, std::size_t(std::round(scaled)));
        auto& selected = ticks[bucket];
        const double target = mapper.x_min() + range * (double(bucket) / slots_count);
        if (selected == count || std::abs(x - target) < std::abs(model.x_values[selected] - target)) {
            selected = i;
        }
    }
    ticks.erase(std::remove(ticks.begin(), ticks.end(), count), ticks.end());
    return ticks;
}

void draw_observation_ticks(QPainter& painter, const ChartPlotContext& context,
                            const ChartModel& model)
{
    if (model.values.empty()) return;
    const auto& plot = context.plot;
    const auto& mapper = context.mapper;
    painter.save();
    QFont font = painter.font();
    font.setPointSize(std::max(6, model.axis_font_size - 1));
    font.setBold(false);
    painter.setFont(font);
    const QFontMetricsF metrics(font, painter.device());
    const double spacing = std::max(36.0, metrics.horizontalAdvance(QString::number(model.values.size())) + 10);
    double last = plot.left() - 48;
    for (const auto i : observation_ticks(context, model, spacing)) {
        const double v = model.x_values.empty() ? static_cast<double>(i) : model.x_values[i];
        if (v < mapper.x_min() || v > mapper.x_max()) continue;
        const double x = mapper.to_pixel(v, mapper.y_min()).x();
        // Phase names are point annotations. Repeating them on this axis
        // would hide the observation number needed to trace an alarm.
        const auto text = model.x_values.empty() ? QString::number(i + 1)
                                                 : QString::number(v, 'g', 12);
        const double width = std::min(80.0, metrics.horizontalAdvance(text) + 4);
        if (x - width / 2 < last + 3) continue;
        painter.setPen(theme_colors(model).axis);
        painter.drawLine(QPointF(x, plot.bottom()), QPointF(x, plot.bottom() + 3));
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(QRectF(x - width / 2, plot.bottom() + 3, width, 14),
                         Qt::AlignCenter, metrics.elidedText(text, Qt::ElideRight, width));
        last = x + width / 2;
    }
    painter.restore();
}

struct FixedLimitView {
    bool active = false;
    QPolygonF line;
    std::vector<bool> markers;
};

FixedLimitView fixed_limit_view(const ChartModel& model, const ChartPlotContext& scene)
{
    const auto n = model.values.size();
    if (!datalab::reporting::chart_has_fixed_upper_limit(model)) return {};
    FixedLimitView view;
    view.active = true;
    if (n <= std::max(256.0, scene.plot.width() * 3.0)) return view;

    // Sample the trace by X, but retain every distinguishable alarm in two dimensions.
    const auto indices = datalab::reporting::chart_downsample_indices(
        model.x_values, model.values, scene.plot, scene.mapper);
    view.line.reserve(static_cast<int>(indices.size()));
    for (const auto i : indices)
        view.line.append(scene.mapper.to_pixel(model.x_values[i], model.values[i]));

    view.markers.resize(n, false);
    const bool dense = indices.size() > scene.plot.width() / 2 && model.value_style.line_width > 0;
    const double margin = std::clamp(model.value_style.point_size, 1.0, 12.0) + 1;
    datalab::reporting::ChartPixelCoverage alarms(scene.plot, margin);
    datalab::reporting::ChartPixelCoverage ordinary(dense ? QRectF() : scene.plot, margin);
    for (std::size_t i = 0; i < n; ++i) {
        const bool alarm = model.values[i] > model.upper[i];
        if (!alarm && dense) continue;
        auto& pixels = alarm ? alarms : ordinary;
        view.markers[i] = pixels.first(scene.mapper.to_pixel(model.x_values[i], model.values[i]));
    }
    return view;
}

void draw_fixed_limit_trace(QPainter& painter, const QPolygonF& line, const QPen& pen,
                            const ChartSeriesStyle& style)
{
    painter.setPen(pen);
    // Rasterizing a single, wide, self-overlapping stroke is expensive for repeated
    // narrow spikes. Retain continuous joins for vector output, dash phase and alpha.
    if (line.size() <= 256 || pen.style() != Qt::SolidLine || pen.color().alpha() != 255
        || datalab::reporting::chart_series_opacity(style) != 1.0 || painter.opacity() != 1.0
        || !painter.paintEngine() || painter.paintEngine()->type() != QPaintEngine::Raster) {
        painter.drawPolyline(line);
        return;
    }
    for (qsizetype i = 1; i < line.size(); ++i)
        painter.drawLine(line.at(i - 1), line.at(i));
}

void render_control(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const ChartSeries* first_series = nullptr;
    for (const ChartSeries& series : model.series) {
        if (!series.values.empty() || !series.lower.empty() || !series.upper.empty()) {
            first_series = &series;
            break;
        }
    }
    if (model.values.empty() && first_series == nullptr) {
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }

    const ChartPlotContext plot_context = build_control_plot_context(model, area);
    if (!plot_context.valid) {
        return;
    }
    const QRectF plot = plot_context.plot;
    const ChartCoordinateMapper& mapper = plot_context.mapper;
    const auto fixed = fixed_limit_view(model, plot_context);
    const double minimum = mapper.y_min();
    const double maximum = mapper.y_max();
    const double x_min = mapper.x_min();
    const double x_max = mapper.x_max();

    const auto x_at = [&](std::size_t index) {
        return index < model.x_values.size() ? model.x_values[index] : static_cast<double>(index);
    };
    const auto series_x_at = [](const ChartSeries& series, std::size_t index) {
        return index < series.x_values.size()
            ? series.x_values[index] : static_cast<double>(index);
    };

    painter.setPen(QPen(theme_colors(model).grid, 1.0));
    for (int tick = 0; tick <= 5; ++tick) {
        const double value = minimum + (maximum - minimum) * tick / 5.0;
        const QPointF point = mapper.to_pixel(x_min, value);
        if (model.show_grid) {
            painter.drawLine(QPointF(plot.left(), point.y()), QPointF(plot.right(), point.y()));
        }
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(QRectF(area.left(), point.y() - 10.0, 52.0, 20.0),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(value, 'g', 5));
        painter.setPen(QPen(theme_colors(model).grid, 1.0));
    }
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());

    draw_observation_ticks(painter, plot_context, model);

    const auto draw_right_label = [&](const std::vector<double>& line,
                                      const QString& prefix,
                                      const QColor& color,
                                      Qt::PenStyle style) {
        if (line.empty()) {
            return;
        }
        const double value = line.front();
        const QPointF point = mapper.to_pixel(x_min, value);
        painter.setPen(QPen(color, 1.0, style));
        painter.drawLine(QPointF(plot.right(), point.y()),
                         QPointF(plot.right() + 8.0, point.y()));
        painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
        painter.drawText(QRectF(plot.right() + 10.0, point.y() - 9.0, area.right() - plot.right() - 12.0, 18.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         prefix + QStringLiteral("=") + QString::number(value, 'g', 6));
    };

    const auto draw_series = [&](const std::vector<double>& series, const QPen& pen) {
        if (series.empty() || pen.widthF() <= 0.0) {
            return;
        }
        painter.setPen(pen);
        const std::size_t count = std::min(series.size(), model.values.size());
        for (std::size_t i = 1; i < count; ++i) {
            if (!std::isfinite(series[i - 1]) || !std::isfinite(series[i])) {
                continue;
            }
            painter.drawLine(mapper.to_pixel(x_at(i - 1), series[i - 1]),
                             mapper.to_pixel(x_at(i), series[i]));
        }
    };
    const auto draw_extra_series = [&](const ChartSeries& series) {
        if (!chart_series_is_visible(series.style)) {
            return;
        }
        const std::size_t count = std::max({
            series.values.size(), series.lower.size(), series.upper.size()});
        if (count == 0) {
            return;
        }
        const QColor color = series_color(series);
        if (series.role == ChartSeriesRole::ConfidenceBand
            && series.lower.size() == count && series.upper.size() == count) {
            draw_confidence_band(painter, series, mapper);
        }
        painter.setPen(QPen(color, series.style.line_width,
                            qt_line_style(series.style.line_style)));
        for (std::size_t i = 1; i < count; ++i) {
            if (series.style.line_width > 0.0 && i < series.values.size() && i - 1 < series.values.size()
                && std::isfinite(series.values[i - 1]) && std::isfinite(series.values[i])) {
                painter.drawLine(
                    mapper.to_pixel(series_x_at(series, i - 1), series.values[i - 1]),
                    mapper.to_pixel(series_x_at(series, i), series.values[i]));
            }
        }
        if (series.show_points) {
            painter.setBrush(color);
            painter.setPen(Qt::NoPen);
            for (std::size_t i = 0; i < series.values.size(); ++i) {
                if (std::isfinite(series.values[i])) {
                    const QPointF point = mapper.to_pixel(
                        series_x_at(series, i), series.values[i]);
                    draw_point(painter, point, series.style.point_style,
                               series.style.point_size);
                }
            }
        }
    };
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    if (model.lower_style.visible) {
        draw_series(model.lower, QPen(
            QColor(model.lower_style.color), model.lower_style.line_width,
            qt_line_style(model.lower_style.line_style)));
    }
    if (model.upper_style.visible && !fixed.active) {
        draw_series(model.upper, QPen(
            QColor(model.upper_style.color), model.upper_style.line_width,
            qt_line_style(model.upper_style.line_style)));
    }
    if (model.center_style.visible) {
        draw_series(model.center, QPen(
            QColor(model.center_style.color), model.center_style.line_width,
            qt_line_style(model.center_style.line_style)));
    }
    QColor value_color(model.value_style.color);
    if (fixed.active) value_color.setAlphaF(value_color.alphaF() * chart_series_opacity(model.value_style));
    if (chart_series_is_visible(model.value_style)) {
        const QPen pen(value_color, model.value_style.line_width,
                       qt_line_style(model.value_style.line_style));
        if (fixed.markers.empty()) {
            draw_series(model.values, pen);
        } else if (pen.widthF() > 0.0) {
            draw_fixed_limit_trace(painter, fixed.line, pen, model.value_style);
        }
    }
    if (fixed.active && model.upper_style.visible && model.upper_style.line_width > 0) {
        // A single dashed stroke also covers a batch with just one observation.
        painter.setPen(QPen(QColor(model.upper_style.color), model.upper_style.line_width,
                            qt_line_style(model.upper_style.line_style)));
        const auto y = mapper.to_pixel(x_min, model.upper.front()).y();
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }
    for (const ChartSeries& series : model.series) {
        draw_extra_series(series);
    }
    painter.restore();
    if (model.upper_style.visible) {
        draw_right_label(model.upper, model.upper_style.label,
                         QColor(model.upper_style.color),
                         qt_line_style(model.upper_style.line_style));
    }
    if (model.center_style.visible) {
        draw_right_label(model.center, model.center_style.label,
                         QColor(model.center_style.color),
                         qt_line_style(model.center_style.line_style));
    }
    if (model.lower_style.visible) {
        draw_right_label(model.lower, model.lower_style.label,
                         QColor(model.lower_style.color),
                         qt_line_style(model.lower_style.line_style));
    }

    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    painter.setPen(Qt::NoPen);
    std::vector<bool> selected_mask(model.values.size(), false);
    for (const auto i : model.view.selected_points) {
        if (i < selected_mask.size()) selected_mask[i] = true;
    }
    for (std::size_t i = 0; i < model.values.size(); ++i) {
        const bool selected = selected_mask[i] && (!fixed.active
            || model.view.selected_points.size() <= datalab::reporting::individual_marker_limit);
        if (!fixed.markers.empty() && !fixed.markers[i] && !selected
            && model.view.hovered_point != i) continue;
        const auto failed_test_number = [&]() -> int {
            for (std::size_t test = 0; test < model.special_cause_points.size(); ++test) {
                if (std::find(model.special_cause_points[test].cbegin(),
                              model.special_cause_points[test].cend(), i)
                    != model.special_cause_points[test].cend()) {
                    return static_cast<int>(test + 1);
                }
            }
            return 0;
        };
        const bool out_of_control =
            ((i < model.lower.size() && std::isfinite(model.lower[i]) && model.values[i] < model.lower[i])
                || (i < model.upper.size() && std::isfinite(model.upper[i]) && model.values[i] > model.upper[i]));
        const int special_cause_test = failed_test_number();
        const bool special_cause = out_of_control || special_cause_test > 0;
        painter.setBrush(selected ? QColor("#ff9800")
                                   : (special_cause ? QColor("#d32f2f") : value_color));
        if (!chart_series_is_visible(model.value_style) || !std::isfinite(x_at(i)) || !std::isfinite(model.values[i])) {
            continue;
        }
        const QPointF point = mapper.to_pixel(x_at(i), model.values[i]);
        if (model.view.hovered_point.has_value() && *model.view.hovered_point == i) {
            painter.save();
            painter.setPen(QPen(QColor("#0d47a1"), 2.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(point, 8.0, 8.0);
            painter.restore();
        }
        draw_point(painter, point, model.value_style.point_style,
                   model.value_style.point_size);
        if (special_cause && (!fixed.active || selected || model.view.hovered_point == i
                              || model.values.size() <= plot.width() / 18)) {
            painter.setPen(QColor("#d32f2f"));
            painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 7));
            const std::size_t row = i < model.source_rows.size() ? model.source_rows[i] + 1 : i + 1;
            const QString label = special_cause_test > 0
                ? QStringLiteral("%1 (%2)").arg(static_cast<qulonglong>(row))
                    .arg(english_chart(model) ? QStringLiteral("Test %1").arg(special_cause_test)
                        : QString::fromStdString(datalab::domain::statistics::special_cause_rule_display_name(
                            special_cause_test)))
                : QString::number(static_cast<qulonglong>(row));
            painter.drawText(point + QPointF(4.0, -4.0), label);
            painter.setPen(Qt::NoPen);
        }
    }

    painter.restore();
    draw_title_and_axes(painter, area, plot, model);
    if (!model.show_legend) {
        return;
    }
    const auto available = area.width() * (model.subtitle.isEmpty() ? 1.0 : 0.60);
    const auto legend_width = std::min(340.0, std::max(0.0, available - 30.0));
    const QRectF legend(area.right() - legend_width - 15.0, area.top() + 25.0, legend_width, 18.0);
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), model.legend_font_size));
    double legend_x = legend.left();
    const auto draw_legend_item = [&](const QString& label, const QColor& color) {
        if (label.isEmpty() || legend_x >= legend.right()) {
            return;
        }
        painter.setPen(color);
        painter.drawText(QRectF(legend_x, legend.top(), legend.right() - legend_x, 18.0),
                         Qt::AlignLeft, QStringLiteral("— ") + label);
        legend_x += QFontMetricsF(painter.font(), painter.device()).horizontalAdvance(
            QStringLiteral("— ") + label) + 12.0;
    };
    if (chart_series_is_visible(model.value_style)) {
        draw_legend_item((english_chart(model) ? QStringLiteral("Observed") : QStringLiteral("观测值")), QColor(model.value_style.color));
    }
    if (model.center_style.visible && !model.center.empty()) {
        draw_legend_item(model.center_style.label, QColor(model.center_style.color));
    }
    const bool lower_visible = model.lower_style.visible && !model.lower.empty();
    const bool upper_visible = model.upper_style.visible && !model.upper.empty();
    if (lower_visible && upper_visible) {
        draw_legend_item(english_chart(model) ? QStringLiteral("Control limits") : QStringLiteral("控制限"),
                         QColor(model.lower_style.color));
    } else if (upper_visible || lower_visible) {
        const auto& limit = upper_visible ? model.upper_style : model.lower_style;
        draw_legend_item(limit.label, QColor(limit.color));
    }
    double legend_y = legend.bottom() + 2.0;
    for (const ChartSeries& series : model.series) {
        if (series.label.isEmpty() || !chart_series_is_visible(series.style)) {
            continue;
        }
        painter.setPen(series_color(series));
        painter.drawText(QRectF(legend.left(), legend_y, legend.width(), 16.0),
                         Qt::AlignLeft, QStringLiteral("— ") + series.label);
        legend_y += 15.0;
    }
}

// Tick positions are based on the visible range, including zoom and pan.
// Compute differences before interpolation so a large origin cannot absorb
// the tick spacing. When shifted/scaled, show that operation in the axis title.
struct ScatterAxis {
    QString title;
    double start;
    double span;

    QString label(int tick, const QFontMetricsF& metrics, double width) const
    {
        const auto v = start + span * (tick / 5.0);
        for (int digits = 4; digits >= 2; --digits) {
            const auto text = QString::number(std::abs(v) < span * 1e-12 ? 0 : v, 'g', digits);
            if (metrics.horizontalAdvance(text) <= width) {
                return text;
            }
        }
        return {};
    }
};

ScatterAxis scatter_axis(const QString& title, const QString& fallback, double low, double high)
{
    const double span = high - low;
    if (!std::isfinite(span) || span <= 0) {
        return {title, low, span};
    }
    const double middle = low + span / 2;
    const double origin = std::abs(middle) > 8 * span ? middle : 0;
    const double magnitude = std::max(std::abs(low - origin), std::abs(high - origin));
    const int exponent = magnitude >= 1000 || magnitude < 0.1
        ? static_cast<int>(std::floor(std::log10(magnitude))) : 0;
    const double unit = std::pow(10.0, exponent);
    if ((origin == 0 && exponent == 0) || !std::isfinite(unit) || unit == 0) {
        return {title, low, span};
    }
    QString expression = title.isEmpty() ? fallback : title;
    if (origin != 0) {
        expression += (origin < 0 ? QStringLiteral(" + ") : QStringLiteral(" − "))
            + QString::number(std::abs(origin), 'g', 17);
    }
    if (exponent != 0) {
        expression = QStringLiteral("(%1) / 10^(%2)").arg(expression).arg(exponent);
    }
    return {expression, (low - origin) / unit, span / unit};
}

void draw_scatter_ticks(QPainter& painter, const QRectF& plot, const ScatterAxis& horizontal,
                        const ScatterAxis& vertical, bool draw_x)
{
    painter.save();
    auto font = painter.font();
    font.setPixelSize(11);
    painter.setFont(font);
    const QFontMetricsF metrics(font, painter.device());
    const double step = plot.width() / 5;
    const double width = std::min(90.0, step - 4);
    QString last_x, last_y;
    for (int tick = 0; tick <= 5; ++tick) {
        const auto x_text = horizontal.label(tick, metrics, width);
        const auto y_text = vertical.label(tick, metrics, 30);
        if (draw_x && !x_text.isEmpty() && x_text != last_x) {
            const double x = plot.left() + tick * step;
            painter.drawText(QRectF(x - width / 2, plot.bottom() + 1, width, 17),
                             Qt::AlignCenter, x_text);
            last_x = x_text;
        }
        if (!y_text.isEmpty() && y_text != last_y) {
            const double y = plot.bottom() - tick * plot.height() / 5;
            painter.drawText(QRectF(plot.left() - 34, y - 8, 30, 16),
                             Qt::AlignRight | Qt::AlignVCenter, y_text);
            last_y = y_text;
        }
    }
    painter.restore();
}

void draw_time_series_line(QPainter& painter, const ChartModel& model,
                           const ChartPlotContext& context, const std::vector<double>& base_x)
{
    if (base_x.size() < 2 || model.values.size() < 2 || !context.valid) return;
    const QRectF& plot = context.plot;
    const ChartCoordinateMapper& mapper = context.mapper;
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    painter.setOpacity(std::clamp(model.value_style.opacity, 0.0, 1.0));
    if (chart_series_is_visible(model.value_style) && !context.primary_mirrors_series
        && model.value_style.line_width > 0.0) {
        painter.setPen(QPen(QColor(model.value_style.color), model.value_style.line_width,
                            qt_line_style(model.value_style.line_style)));
        const auto visible_indices = datalab::reporting::chart_downsample_indices(
            base_x, model.values, plot, mapper);
        for (std::size_t position = 1; position < visible_indices.size(); ++position) {
            const std::size_t previous = visible_indices[position - 1];
            const std::size_t index = visible_indices[position];
            if (datalab::reporting::chart_samples_are_connected(
                    base_x, model.values, previous, index)) {
                painter.drawLine(mapper.to_pixel(base_x[previous], model.values[previous]),
                                 mapper.to_pixel(base_x[index], model.values[index]));
            }
        }
    }
    painter.restore();
}

ScatterAxis worksheet_y_axis(const QString& title, const ChartCoordinateMapper& mapper,
                             QPainter& painter)
{
    const ScatterAxis raw{title, mapper.y_min(), mapper.y_max() - mapper.y_min()};
    auto font = painter.font();
    font.setPixelSize(11);
    const QFontMetricsF metrics(font, painter.device());
    QString previous;
    for (int tick = 0; tick <= 5; ++tick) {
        const auto text = raw.label(tick, metrics, 30);
        if (text.isEmpty() || text == previous)
            return scatter_axis(title, QStringLiteral("Y"), mapper.y_min(), mapper.y_max());
        previous = text;
    }
    return raw;
}

void render_scatter(QPainter& painter, const QRectF& area, const ChartModel& model, bool show_title = true)
{
    std::vector<double> implicit_x;
    if (model.x_values.empty()) {
        implicit_x.resize(model.values.size());
        std::iota(implicit_x.begin(), implicit_x.end(), 0.0);
    }
    const auto& base_x = model.x_values.empty() ? implicit_x : model.x_values;

    const std::size_t count = std::min(base_x.size(), model.values.size());
    const ChartPlotContext plot_context = build_scatter_plot_context(model, area);
    if (!plot_context.valid) {
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const QRectF plot = plot_context.plot;
    const ChartCoordinateMapper& mapper = plot_context.mapper;
    painter.setPen(theme_colors(model).grid);
    if (model.show_grid) {
        for (int tick = 0; tick <= 5; ++tick) {
            const double fraction = static_cast<double>(tick) / 5.0;
            const double x = plot.left() + fraction * plot.width();
            const double y = plot.bottom() - fraction * plot.height();
            painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
    }
    painter.setPen(theme_colors(model).axis);
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    // Keep a dense observation line behind the fitted segment means.
    const bool rows = worksheet_series(model);
    if (rows) draw_time_series_line(painter, model, plot_context, base_x);
    painter.setBrush(QColor(model.value_style.color));
    painter.setPen(Qt::NoPen);
    // Line-only series still receive selection rings in paint_selection().
    // Do not insert and sort all selected rows for symbols that cannot be seen.
    const bool symbols = model.value_style.point_style != ChartPointStyle::None;
    std::vector<std::size_t> visible_indices;
    if (symbols) {
        visible_indices = datalab::reporting::chart_visible_point_indices(
            base_x, model.values, plot, mapper);
    }
    std::vector<bool> selected_mask;
    if (!model.view.selected_points.empty()) {
        selected_mask.resize(count, false);
        for (const auto i : model.view.selected_points) {
            if (i >= count) continue;
            selected_mask[i] = true;
            if (symbols) visible_indices.push_back(i);
        }
    }
    if (model.view.hovered_point.has_value() && *model.view.hovered_point < count) {
        visible_indices.push_back(*model.view.hovered_point);
    }
    std::sort(visible_indices.begin(), visible_indices.end());
    visible_indices.erase(std::unique(visible_indices.begin(), visible_indices.end()), visible_indices.end());
    for (const std::size_t index : visible_indices) {
        if (!chart_series_is_visible(model.value_style) || plot_context.primary_mirrors_series
            || !std::isfinite(base_x[index])
            || !std::isfinite(model.values[index])) {
            continue;
        }
        const QPointF point = mapper.to_pixel(base_x[index], model.values[index]);
        const bool selected = !selected_mask.empty() && selected_mask[index];
        if (selected || (model.view.hovered_point.has_value()
                         && *model.view.hovered_point == index)) {
            painter.setBrush(selected ? QColor("#ff9800") : QColor(model.value_style.color));
        }
        if (model.view.hovered_point.has_value() && *model.view.hovered_point == index) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor("#0d47a1"), 2.0));
            painter.drawEllipse(point, 8.0, 8.0);
            painter.setPen(Qt::NoPen);
            painter.setBrush(selected ? QColor("#ff9800") : QColor(model.value_style.color));
        }
        painter.setBrush(selected ? QColor("#ff9800") : QColor(model.value_style.color));
        painter.setPen(QPen(selected ? QColor("#ff9800") : QColor(model.value_style.color), 1.2));
        painter.setOpacity(std::clamp(model.value_style.opacity, 0.0, 1.0));
        draw_point(painter, point, model.value_style.point_style,
                   model.value_style.point_size + (selected ? 1.5 : 0.0));
        painter.setOpacity(1.0);
    }
    for (const ChartSeries& series : model.series) {
        if (!chart_series_is_visible(series.style)) {
            continue;
        }
        const std::size_t count = std::max({
            series.values.size(), series.lower.size(), series.upper.size()});
        if (count == 0) {
            continue;
        }
        const auto x_at = [&](std::size_t index) {
            return index < series.x_values.size()
                ? series.x_values[index] : static_cast<double>(index);
        };
        const QColor color = series_color(series);
        painter.setPen(QPen(color, series.style.line_width,
                            qt_line_style(series.style.line_style)));
        for (std::size_t index = 1; index < series.values.size(); ++index) {
            if (series.style.line_width > 0.0 && std::isfinite(series.values[index - 1])
                && std::isfinite(series.values[index])) {
                painter.drawLine(mapper.to_pixel(x_at(index - 1), series.values[index - 1]),
                                 mapper.to_pixel(x_at(index), series.values[index]));
            }
        }
        if (series.role == ChartSeriesRole::ConfidenceBand
            && series.lower.size() == count && series.upper.size() == count) {
            draw_confidence_band(painter, series, mapper);
        }
        if (series.show_points) {
            painter.setBrush(series_color(series));
            painter.setPen(Qt::NoPen);
            for (std::size_t index = 0; index < series.values.size(); ++index) {
                if (!std::isfinite(series.values[index])) {
                    continue;
                }
                const QPointF point = mapper.to_pixel(x_at(index), series.values[index]);
                draw_point(painter, point, series.style.point_style, series.style.point_size);
            }
        }
    }
    painter.restore();
    painter.setPen(theme_colors(model).text);
    if (show_title) {
        const bool subtitle = !model.subtitle.isEmpty();
        const double available = plot.top() - area.top();
        const double heading = subtitle ? available * 0.60 : available;
        const auto label = [&](const QRectF& rect, const QString& text, QFont font) {
            if (QFontMetricsF(font, painter.device()).height() > rect.height()) {
                font.setPixelSize(std::max(1, static_cast<int>(rect.height() * 0.76)));
            }
            painter.setFont(font);
            const QFontMetricsF fm(font, painter.device());
            painter.drawText(rect, Qt::AlignCenter, fm.elidedText(text, Qt::ElideRight, rect.width()));
        };
        label(QRectF(plot.left(), area.top(), plot.width(), heading),
              model.title, QFont(QStringLiteral("Microsoft YaHei"), model.title_font_size, QFont::Bold));
        if (subtitle) {
            label(QRectF(plot.left(), area.top() + heading, plot.width(), available - heading),
                  model.subtitle, QFont(QStringLiteral("Microsoft YaHei"), std::max(6, model.axis_font_size - 1)));
        }
        if (model.show_legend && !model.series.empty()) {
            painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), model.legend_font_size));
            const QFontMetricsF metrics(painter.font(), painter.device());
            const double left = plot.right() + 10.0;
            const double width = area.right() - left - 20.0;
            const double line_height = metrics.height() + 5.0;
            double top = plot.top();
            if (rows && !plot_context.primary_mirrors_series
                && chart_series_is_visible(model.value_style) && width > 0.0) {
                const double mid = top + line_height * 0.5;
                painter.setPen(QPen(QColor(model.value_style.color), model.value_style.line_width));
                painter.drawLine(QPointF(left, mid), QPointF(left + 14.0, mid));
                painter.setPen(theme_colors(model).text);
                const auto name = english_chart(model) ? QStringLiteral("Observed") : QStringLiteral("观测值");
                painter.drawText(QRectF(left + 19.0, top, width, line_height), Qt::AlignLeft | Qt::AlignVCenter,
                                 metrics.elidedText(name, Qt::ElideRight, width));
                top += line_height;
            }
            for (const auto& series : model.series) {
                if (!chart_series_is_visible(series.style) || series.label.isEmpty() || series.values.empty()) continue;
                if (width <= 0 || top + line_height > plot.bottom()) break;
                const double mid = top + line_height * 0.5;
                const auto color = series_color(series);
                if (series.style.line_width > 0) {
                    painter.setPen(QPen(color, series.style.line_width, qt_line_style(series.style.line_style)));
                    painter.drawLine(QPointF(left, mid), QPointF(left + 14.0, mid));
                }
                if (series.show_points) {
                    painter.setPen(color);
                    painter.setBrush(color);
                    draw_point(painter, QPointF(left + 7.0, mid), series.style.point_style, 3.0);
                }
                painter.setPen(theme_colors(model).text);
                painter.drawText(QRectF(left + 19.0, top, width, line_height), Qt::AlignLeft | Qt::AlignVCenter,
                                 metrics.elidedText(series.label, Qt::ElideRight, width));
                top += line_height;
            }
        }
        painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), model.axis_font_size));
    }
    const bool ticks = show_title && (model.kind == ChartKind::Scatter || rows)
        && plot.width() >= 140 && plot.height() >= 90;
    QString x_title = model.x_axis_title;
    QString y_title = model.y_axis_title;
    if (ticks) {
        const auto x = scatter_axis(x_title, QStringLiteral("X"), mapper.x_min(), mapper.x_max());
        const auto y = rows ? worksheet_y_axis(y_title, mapper, painter)
                            : scatter_axis(y_title, QStringLiteral("Y"), mapper.y_min(), mapper.y_max());
        // Never show scaled numbers if their units would be clipped.
        const QFontMetricsF metrics(painter.font(), painter.device());
        if ((rows || x.title == x_title || metrics.horizontalAdvance(x.title) <= plot.width())
            && (y.title == y_title || metrics.horizontalAdvance(y.title) <= plot.height())) {
            draw_scatter_ticks(painter, plot, x, y, !rows);
            if (!rows) x_title = x.title;
            y_title = y.title;
        }
    }
    painter.drawText(QRectF(plot.left(), plot.bottom() + (ticks ? 18.0 : 8.0), plot.width(), 24.0),
                     Qt::AlignCenter, x_title);
    painter.save();
    painter.translate(area.left() + 16.0, plot.center().y());
    painter.rotate(-90.0);
    painter.drawText(QRectF(-plot.height() / 2.0, -16.0, plot.height(), 24.0),
                     Qt::AlignCenter, y_title);
    painter.restore();
}

void render_probability(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const auto context = build_probability_plot_context(model, area);
    if (!context.valid || model.values.size() != model.x_values.size()) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const auto& plot = context.plot;
    const auto& mapper = context.mapper;
    const double x_min = mapper.x_min(), x_max = mapper.x_max();
    const double y_min = mapper.y_min(), y_max = mapper.y_max();
    painter.setPen(QPen(theme_colors(model).grid, 1.0));
    for (int tick = 0; tick <= 5; ++tick) {
        const double x = x_min + (x_max - x_min) * tick / 5.0;
        const double y = y_min + (y_max - y_min) * tick / 5.0;
        const QPointF x_point = mapper.to_pixel(x, y_min);
        const QPointF y_point = mapper.to_pixel(x_min, y);
        if (model.show_grid) {
            painter.drawLine(QPointF(x_point.x(), plot.top()),
                             QPointF(x_point.x(), plot.bottom()));
            painter.drawLine(QPointF(plot.left(), y_point.y()),
                             QPointF(plot.right(), y_point.y()));
        }
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(QRectF(x_point.x() - 30.0, plot.bottom() + 2.0, 60.0, 18.0),
                         Qt::AlignCenter, QString::number(x, 'g', 3));
        painter.drawText(QRectF(area.left(), y_point.y() - 9.0, 52.0, 18.0),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(y, 'g', 5));
        painter.setPen(QPen(theme_colors(model).grid, 1.0));
    }
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());

    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    double mean_x = 0.0;
    double mean_y = 0.0;
    std::size_t finite_count = 0;
    for (std::size_t index = 0; index < model.values.size(); ++index) {
        if (!std::isfinite(model.x_values[index]) || !std::isfinite(model.values[index])) continue;
        mean_x += model.x_values[index];
        mean_y += model.values[index];
        ++finite_count;
    }
    mean_x /= static_cast<double>(std::max<std::size_t>(1, finite_count));
    mean_y /= static_cast<double>(std::max<std::size_t>(1, finite_count));
    double covariance = 0.0;
    double variance_x = 0.0;
    for (std::size_t index = 0; index < model.values.size(); ++index) {
        if (!std::isfinite(model.x_values[index]) || !std::isfinite(model.values[index])) continue;
        const double dx = model.x_values[index] - mean_x;
        covariance += dx * (model.values[index] - mean_y);
        variance_x += dx * dx;
    }
    const double slope = variance_x > 0.0 ? covariance / variance_x : 0.0;
    const double intercept = mean_y - slope * mean_x;
    if (model.lower.size() == model.x_values.size()
        && model.upper.size() == model.x_values.size()
        && !model.x_values.empty()) {
        QPainterPath band;
        band.moveTo(mapper.to_pixel(model.x_values.front(), model.upper.front()));
        for (std::size_t index = 0; index < model.x_values.size(); ++index) {
            band.lineTo(mapper.to_pixel(model.x_values[index], model.upper[index]));
        }
        for (std::size_t index = model.x_values.size(); index-- > 0; ) {
            band.lineTo(mapper.to_pixel(model.x_values[index], model.lower[index]));
        }
        band.closeSubpath();
        painter.fillPath(band, QColor(198, 40, 40, 40));
    }
    if (model.center.size() == model.x_values.size() && model.center.size() >= 2) {
        painter.setPen(QPen(QColor("#c62828"), 1.4));
        painter.drawLine(mapper.to_pixel(model.x_values.front(), model.center.front()),
                         mapper.to_pixel(model.x_values.back(), model.center.back()));
    } else {
        painter.setPen(QPen(QColor("#c62828"), 1.4));
        painter.drawLine(mapper.to_pixel(x_min, intercept + slope * x_min),
                         mapper.to_pixel(x_max, intercept + slope * x_max));
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(model.value_style.color));
    for (std::size_t index = 0; index < model.values.size(); ++index) {
        if (!chart_series_is_visible(model.value_style) || !std::isfinite(model.x_values[index]) || !std::isfinite(model.values[index])) continue;
        const QPointF point = mapper.to_pixel(model.x_values[index], model.values[index]);
        const bool selected = std::find(model.view.selected_points.cbegin(),
                                        model.view.selected_points.cend(), index)
            != model.view.selected_points.cend();
        const bool hovered = model.view.hovered_point.has_value()
            && *model.view.hovered_point == index;
        painter.setBrush(selected ? QColor("#ff9800") : QColor(model.value_style.color));
        draw_point(painter, point, model.value_style.point_style, model.value_style.point_size + (selected ? 1.5 : 0.0));
        if (hovered) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor("#0d47a1"), 2.0));
            painter.drawEllipse(point, 8.0, 8.0);
            painter.setPen(Qt::NoPen);
        }
    }
    painter.restore();
    draw_title_and_axes(painter, area, plot, model);
}

std::vector<double> histogram_scale_ticks(double low, double high, int count, bool frequency)
{
    const double span = high - low;
    if (!(span > 0) || !std::isfinite(span) || count <= 0) return {};
    const double step = span / count;
    const double base = std::pow(10.0, std::floor(std::log10(step)));
    if (!(base > 0)) return {};
    const double ratio = step / base;
    double tick = (ratio < 1.5 ? 1 : ratio < 3.5 ? 2 : ratio < 7.5 ? 5 : 10) * base;
    // Frequencies represent counts. Only show fractions for a sub-unit zoom.
    if (frequency && span >= 1) tick = std::max(1.0, tick);
    const double origin = std::ceil(low / tick) * tick;
    std::vector<double> ticks;
    for (int i = 0; i <= 2 * count; ++i) {
        const double value = origin + i * tick;
        if (!std::isfinite(value) || value > high) break;
        if (!ticks.empty() && value <= ticks.back()) continue;
        ticks.push_back(std::abs(value) < tick * 1e-8 ? 0.0 : value);
    }
    return ticks;
}

void draw_histogram_ticks(QPainter& painter, const ChartPlotContext& context, const ChartModel& model)
{
    const auto& mapper = context.mapper;
    const auto& plot = context.plot;
    const int count = std::clamp(int(plot.width() / 58), 2, 10);
    double previous = plot.left() - 45;
    for (double value : histogram_scale_ticks(mapper.x_min(), mapper.x_max(), count, false)) {
        const auto point = mapper.to_pixel(value, mapper.y_min());
        const auto label = QString::number(value, 'g', 12);
        const double width = QFontMetricsF(painter.font(), painter.device()).horizontalAdvance(label) + 4;
        const double x = point.x() - width / 2;
        if (x < previous + 6) continue;
        painter.setPen(theme_colors(model).axis);
        painter.drawLine(point, point + QPointF(0, 3));
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(QRectF(x, point.y() + 3, width, 14), Qt::AlignCenter, label);
        previous = x + width;
    }
}

void draw_histogram_curve(QPainter& painter, const ChartPlotContext& context,
                          const ChartModel& model, std::size_t index, double& legend_y)
{
    const auto curve = histogram_curve(model, index);
    if (!curve) return;
    const ChartSeries* series = index < model.series.size() ? &model.series[index] : nullptr;
    const QColor color = series ? series_color(*series) : QColor(index == 0 ? "#455a64" : "#c62828");
    const auto pattern = series ? qt_line_style(series->style.line_style)
                                : index == 0 ? Qt::DashLine : Qt::SolidLine;
    const auto width = series ? series->style.line_width : index == 0 ? 1.2 : 1.4;
    const auto& mapper = context.mapper;
    const double peak = std::clamp(curve->mean, mapper.x_min(), mapper.x_max());
    const double start = std::max(mapper.x_min(), peak - 7 * curve->sigma);
    const double stop = std::min(mapper.x_max(), peak + 7 * curve->sigma);
    QPainterPath path;
    for (int step = 0; step <= 160; ++step) {
        const double x = step < 80 ? start + (peak - start) * (step / 80.0)
                                   : peak + (stop - peak) * ((step - 80) / 80.0);
        const auto point = mapper.to_pixel(x, curve->frequency(x));
        if (!std::isfinite(point.x()) || !std::isfinite(point.y())) continue;
        if (path.elementCount() == 0) path.moveTo(point);
        else path.lineTo(point);
    }
    painter.save();
    painter.setClipRect(context.plot, Qt::IntersectClip);
    painter.setPen(QPen(color, width, pattern));
    painter.drawPath(path);
    painter.restore();
    if (!model.show_legend) return;
    const auto name = series ? series->label : index == 0 ? QStringLiteral("Within") : QStringLiteral("Overall");
    if (name.isEmpty()) return;
    const QFontMetricsF metrics(painter.font(), painter.device());
    painter.setPen(color);
    painter.drawText(QRectF(context.plot.right() + 6, legend_y, 88, 16),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     metrics.elidedText(QStringLiteral("— ") + name, Qt::ElideRight, 88));
    legend_y += 16;
}

void draw_frequency_label(QPainter& painter, QPointF right, double value)
{
    // Five significant digits collapse, for example, 100000 and 100001
    // to the same label when the operator zooms into a high-volume bin.
    const QString label = std::trunc(value) == value && std::abs(value) <= 1e15
        ? QString::number(value, 'f', 0) : QString::number(value, 'g', 15);
    const QFontMetricsF metrics(painter.font(), painter.device());
    const double width = metrics.horizontalAdvance(label) + 1;
    const double scale = std::min(1.0, 52.0 / width);
    painter.save();
    painter.translate(right);
    painter.scale(scale, scale);
    painter.drawText(QPointF(-width, (metrics.ascent() - metrics.descent()) / 2), label);
    painter.restore();
}

void render_histogram(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    if (model.histogram_counts.empty() || model.histogram_edges.size() < 2) {
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const ChartPlotContext context = build_histogram_plot_context(model, area);
    if (!context.valid || context.plot.isEmpty()) return;
    painter.save();
    painter.setClipRect(area, Qt::IntersectClip);
    QFont labels = painter.font();
    labels.setPointSize(std::max(6, model.axis_font_size - 1));
    labels.setBold(false);
    painter.setFont(labels);
    const QRectF plot = context.plot;
    const ChartCoordinateMapper& mapper = context.mapper;
    const double x_min = model.histogram_edges.front();
    const int divisions = std::clamp(int(plot.height() / 34), 2, 5);
    for (double value : histogram_scale_ticks(mapper.y_min(), mapper.y_max(), divisions, true)) {
        const QPointF point = mapper.to_pixel(x_min, value);
        if (model.show_grid) {
            painter.setPen(QPen(theme_colors(model).grid, 1.0));
            painter.drawLine(QPointF(plot.left(), point.y()), QPointF(plot.right(), point.y()));
        }
        painter.setPen(theme_colors(model).muted_text);
        draw_frequency_label(painter, QPointF(area.left() + 52.0, point.y()), value);
    }
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    draw_histogram_ticks(painter, context, model);

    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    for (std::size_t index = 0; index < std::min(model.histogram_counts.size(), model.histogram_edges.size() - 1); ++index) {
        const double left = model.histogram_edges[index];
        const double right = model.histogram_edges[index + 1];
        const QPointF top_left = mapper.to_pixel(left, model.histogram_counts[index]);
        const QPointF bottom_right = mapper.to_pixel(right, 0.0);
        const bool selected = std::find(model.view.selected_points.cbegin(),
                                        model.view.selected_points.cend(), index)
            != model.view.selected_points.cend();
        const bool hovered = model.view.hovered_point.has_value()
            && *model.view.hovered_point == index;
        painter.fillRect(QRectF(top_left, bottom_right),
                         selected ? QColor("#ffcc80") : QColor("#90caf9"));
        painter.setPen(selected || hovered ? QColor("#0d47a1") : QColor("#1565c0"));
        painter.setPen(QPen(painter.pen().color(), selected || hovered ? 2.0 : 1.0));
        painter.drawRect(QRectF(top_left, bottom_right));
    }

    painter.restore();

    // The plot may be zoomed or have explicit limits. Keep all drawing inside
    // the plot, and retain the exact reference value even when the line is off scale.
    double legend_y = plot.top() + 2.0;
    const auto draw_spec = [&](std::optional<double> value, const QColor& color, const QString& label) {
        if (!value || !std::isfinite(*value)) return;
        const bool visible = *value >= mapper.x_min() && *value <= mapper.x_max();
        if (visible) {
            const double x = mapper.to_pixel(*value, 0).x();
            painter.setPen(QPen(color, 1.4, Qt::DashLine));
            painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
        const QString direction = visible ? QString()
            : *value < mapper.x_min() ? QStringLiteral("← ") : QStringLiteral("→ ");
        const auto note = direction + label + QStringLiteral(" ") + QString::number(*value, 'g', 10);
        painter.setPen(color);
        const QRectF slot(plot.right() + 6, legend_y, area.right() - plot.right() - 8, 16);
        const QFontMetricsF metrics(painter.font(), painter.device());
        const double scale = std::min(1.0, slot.width() / (metrics.horizontalAdvance(note) + 2));
        painter.save();
        painter.translate(slot.left(), slot.center().y());
        painter.scale(scale, scale);
        painter.drawText(QPointF(0, (metrics.ascent() - metrics.descent()) / 2), note);
        painter.restore();
        legend_y += 16;
    };
    draw_spec(model.lsl, QColor("#c23f38"), QStringLiteral("LSL"));
    draw_spec(model.usl, QColor("#c23f38"), QStringLiteral("USL"));
    const QString target_label =
        model.center_label.isEmpty() || model.center_label == QStringLiteral("CL")
            ? QStringLiteral("Target")
            : model.center_label;
    draw_spec(model.target, QColor("#6a1b9a"), target_label);

    labels.setPointSize(std::max(6, model.legend_font_size));
    painter.setFont(labels);
    legend_y += 4;
    draw_histogram_curve(painter, context, model, 0, legend_y);
    draw_histogram_curve(painter, context, model, 1, legend_y);
    draw_title_and_axes(painter, area, plot, model);
    painter.restore();
}

void render_boxplot(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const ChartPlotContext plot_context = build_box_plot_context(model, area);
    if (!plot_context.valid) {
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const QRectF plot = plot_context.plot;
    const ChartCoordinateMapper& mapper = plot_context.mapper;
    const std::size_t box_count = std::min({
        model.box_min.size(), model.box_q1.size(), model.box_median.size(),
        model.box_q3.size(), model.box_max.size()});
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());

    const double box_width = std::min(40.0, plot.width() / static_cast<double>(box_count) * 0.4);
    for (std::size_t index = 0; index < box_count; ++index) {
        const double x = static_cast<double>(index);
        const QPointF max_p = mapper.to_pixel(x, model.box_max[index]);
        const QPointF min_p = mapper.to_pixel(x, model.box_min[index]);
        const QPointF q3 = mapper.to_pixel(x, model.box_q3[index]);
        const QPointF q1 = mapper.to_pixel(x, model.box_q1[index]);
        const QPointF med = mapper.to_pixel(x, model.box_median[index]);
        const bool selected = std::find(model.view.selected_points.cbegin(),
                                        model.view.selected_points.cend(), index)
            != model.view.selected_points.cend();
        const bool hovered = model.view.hovered_point.has_value()
            && *model.view.hovered_point == index;
        const QColor box_color = selected ? QColor("#ffcc80") : QColor("#bbdefb");
        painter.save();
        painter.setClipRect(plot, Qt::IntersectClip);
        painter.setPen(QPen(selected || hovered ? QColor("#0d47a1")
                                                : QColor("#1565c0"),
                            selected || hovered ? 2.0 : 1.2));
        painter.drawLine(max_p, q3);
        painter.drawLine(min_p, q1);
        painter.drawLine(QPointF(max_p.x() - 8.0, max_p.y()), QPointF(max_p.x() + 8.0, max_p.y()));
        painter.drawLine(QPointF(min_p.x() - 8.0, min_p.y()), QPointF(min_p.x() + 8.0, min_p.y()));
        painter.fillRect(QRectF(QPointF(q3.x() - box_width / 2.0, q3.y()),
                                QPointF(q1.x() + box_width / 2.0, q1.y())),
                         box_color);
        painter.drawRect(QRectF(QPointF(q3.x() - box_width / 2.0, q3.y()),
                                QPointF(q1.x() + box_width / 2.0, q1.y())));
        painter.setPen(QPen(QColor("#0d47a1"), 2.0));
        painter.drawLine(QPointF(med.x() - box_width / 2.0, med.y()),
                         QPointF(med.x() + box_width / 2.0, med.y()));
        if (hovered) {
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(QRectF(QPointF(q3.x() - box_width / 2.0 - 4.0, q3.y() - 4.0),
                                    QPointF(q1.x() + box_width / 2.0 + 4.0, q1.y() + 4.0)));
        }
        painter.restore();
        if (index < static_cast<std::size_t>(model.box_labels.size())) {
            painter.setPen(QColor("#455a64"));
            painter.drawText(QRectF(min_p.x() - 40.0, plot.bottom() + 4.0, 80.0, 18.0),
                             Qt::AlignCenter, model.box_labels[index]);
        }
    }
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#c62828"));
    for (const ChartSeries& series : model.series) {
        if (!chart_series_is_visible(series.style)) continue;
        painter.setOpacity(chart_series_opacity(series.style));
        const std::size_t count = std::min(series.x_values.size(), series.values.size());
        for (std::size_t index = 0; index < count; ++index) {
            if (!std::isfinite(series.x_values[index]) || !std::isfinite(series.values[index])) continue;
            painter.drawEllipse(mapper.to_pixel(series.x_values[index], series.values[index]),
                                3.0, 3.0);
        }
    }
    painter.restore();
    draw_title_and_axes(painter, area, plot, model);
}

void render_pareto(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    if (!model.series.empty() && !model.categories.empty()) {
        const auto context = build_pareto_plot_context(model, area);
        if (!context.valid) {
            painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
            return;
        }
        const auto& plot = context.plot;
        const auto& mapper = context.mapper;
        const double y_min = mapper.y_min(), y_max = mapper.y_max();
        const double tick_step = (y_max - y_min) / 5.0;
        const std::size_t category_count = model.categories.size();
        const std::size_t series_count = model.series.size();
        painter.setPen(theme_colors(model).text);
        painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 11, QFont::Bold));
        painter.drawText(QRectF(area.left(), area.top(), area.width(), 26.0),
                         Qt::AlignCenter, model.title);
        painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));

        for (int tick = 0; tick <= 5; ++tick) {
            const double value = y_min + tick_step * static_cast<double>(tick);
            const QPointF point = mapper.to_pixel(-0.5, value);
            if (model.show_grid) {
                painter.setPen(QPen(theme_colors(model).grid, 1.0));
                painter.drawLine(QPointF(plot.left(), point.y()), QPointF(plot.right(), point.y()));
            }
            painter.setPen(theme_colors(model).muted_text);
            painter.drawText(QRectF(area.left() + 18.0, point.y() - 10.0, 42.0, 20.0),
                             Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(static_cast<qint64>(std::llround(value))));
        }

        painter.setPen(QPen(theme_colors(model).axis, 1.2));
        painter.drawLine(plot.bottomLeft(), plot.topLeft());
        painter.drawLine(plot.bottomLeft(), plot.bottomRight());

        const double cluster_width =
            std::min(48.0, plot.width() / static_cast<double>(category_count) * 0.7);
        const double bar_width =
            cluster_width / static_cast<double>(std::max<std::size_t>(1, series_count)) * 0.85;
        for (std::size_t category_index = 0; category_index < category_count; ++category_index) {
            for (std::size_t series_index = 0; series_index < series_count; ++series_index) {
                const ChartSeries& series = model.series[series_index];
                if (!chart_series_is_visible(series.style) || category_index >= series.values.size()) {
                    continue;
                }
                const double value = series.values[category_index];
                if (!std::isfinite(value)) {
                    continue;
                }
                const double slot =
                    static_cast<double>(category_index)
                    + (static_cast<double>(series_index)
                       - static_cast<double>(series_count - 1) / 2.0)
                          * (bar_width / cluster_width);
                const QPointF top = mapper.to_pixel(slot, value);
                const QPointF bottom = mapper.to_pixel(slot, 0.0);
                painter.save();
                painter.setClipRect(plot, Qt::IntersectClip);
                const QColor fill = series_color(series);
                painter.fillRect(QRectF(QPointF(top.x() - bar_width / 2.0, top.y()),
                                        QPointF(bottom.x() + bar_width / 2.0, bottom.y())).normalized(),
                                 fill);
                painter.setPen(fill.darker(120));
                painter.drawRect(QRectF(QPointF(top.x() - bar_width / 2.0, top.y()),
                                        QPointF(bottom.x() + bar_width / 2.0, bottom.y())).normalized());
                painter.restore();
            }
            painter.setPen(QColor("#455a64"));
            painter.drawText(
                QRectF(mapper.to_pixel(static_cast<double>(category_index), 0.0).x()
                           - plot.width() / static_cast<double>(category_count) * 0.5 - 20.0,
                       plot.bottom() + 4.0,
                       plot.width() / static_cast<double>(category_count) + 40.0,
                       20.0),
                Qt::AlignCenter,
                model.categories[category_index]);
        }
        if (model.show_legend) {
            double legend_y = area.top() + 30.0;
            for (std::size_t series_index = 0; series_index < series_count; ++series_index) {
                const ChartSeries& series = model.series[series_index];
                painter.setBrush(series_color(series));
                painter.setPen(Qt::NoPen);
                painter.drawRect(QRectF(area.right() - 140.0, legend_y, 12.0, 12.0));
                painter.setPen(theme_colors(model).text);
                painter.drawText(QRectF(area.right() - 124.0, legend_y - 2.0, 120.0, 16.0),
                                 Qt::AlignLeft | Qt::AlignVCenter, series.label);
                legend_y += 18.0;
            }
        }
        return;
    }

    const auto& bar_values = model.category_values.empty() ? model.values : model.category_values;
    const ChartPlotContext plot_context = build_pareto_plot_context(model, area);
    if (!plot_context.valid) {
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const QRectF plot = plot_context.plot;
    const ChartCoordinateMapper& mapper = plot_context.mapper;
    const bool show_cumulative = !model.cumulative_percent.empty();
    const double maximum_count =
        *std::max_element(bar_values.begin(), bar_values.end());
    const double total_count = std::accumulate(
        bar_values.begin(), bar_values.end(), 0.0);
    const double reference = !model.center.empty() && std::isfinite(model.center.front())
        ? model.center.front() : 0.0;
    const double scale_top = show_cumulative
        ? std::max({1.0, maximum_count, total_count})
        : std::max({1.0, maximum_count, reference});
    const double tick_step = std::max(1.0, std::ceil(scale_top / 5.0));
    const double y_max = tick_step * 5.0;

    painter.setPen(theme_colors(model).text);
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 11, QFont::Bold));
    painter.drawText(QRectF(area.left(), area.top(), area.width(), 26.0),
                     Qt::AlignCenter, model.title);
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));

    for (int tick = 0; tick <= 5; ++tick) {
        const double value = tick_step * static_cast<double>(tick);
        const QPointF point = mapper.to_pixel(-0.5, value);
        if (model.show_grid) {
            painter.setPen(QPen(theme_colors(model).grid, 1.0));
            painter.drawLine(QPointF(plot.left(), point.y()), QPointF(plot.right(), point.y()));
        }
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(QRectF(area.left() + 18.0, point.y() - 10.0, 42.0, 20.0),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(static_cast<qint64>(std::llround(value))));
    }

    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    painter.drawLine(plot.bottomRight(), plot.topRight());
    painter.setPen(theme_colors(model).text);
    painter.save();
    painter.translate(area.left() + 12.0, plot.center().y());
    painter.rotate(-90.0);
    painter.drawText(QRectF(-plot.height() / 2.0, -10.0, plot.height(), 20.0),
                     Qt::AlignCenter,
                     model.y_axis_title.isEmpty()
                         ? (english_chart(model) ? QStringLiteral("Count") : QStringLiteral("计数")) : model.y_axis_title);
    painter.restore();
    if (show_cumulative) {
        painter.save();
        painter.translate(area.right() - 12.0, plot.center().y());
        painter.rotate(90.0);
        painter.drawText(QRectF(-plot.height() / 2.0, -10.0, plot.height(), 20.0),
                         Qt::AlignCenter, (english_chart(model) ? QStringLiteral("Percent") : QStringLiteral("百分比")));
        painter.restore();
    }

    const double bar_width = std::min(36.0, plot.width() / static_cast<double>(bar_values.size()) * 0.6);
    for (std::size_t index = 0; index < bar_values.size(); ++index) {
        if (!std::isfinite(bar_values[index])) continue;
        const QPointF top = mapper.to_pixel(static_cast<double>(index), bar_values[index]);
        const QPointF bottom = mapper.to_pixel(static_cast<double>(index), 0.0);
        painter.save();
        painter.setClipRect(plot, Qt::IntersectClip);
        painter.fillRect(QRectF(QPointF(top.x() - bar_width / 2.0, top.y()),
                                QPointF(bottom.x() + bar_width / 2.0, bottom.y())).normalized(),
                         QColor("#64b5f6"));
        painter.setPen(QColor("#1565c0"));
        painter.drawRect(QRectF(QPointF(top.x() - bar_width / 2.0, top.y()),
                                QPointF(bottom.x() + bar_width / 2.0, bottom.y())).normalized());
        painter.restore();
        if (index < static_cast<std::size_t>(model.categories.size())) {
            painter.setPen(QColor("#455a64"));
            painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
            painter.save();
            // Anchor under the bar; rotate so text runs down-right and stays in the label band.
            painter.translate(bottom.x() + 4.0, plot.bottom() + 4.0);
            painter.rotate(45.0);
            painter.drawText(QRectF(0.0, -8.0, 96.0, 16.0),
                             Qt::AlignLeft | Qt::AlignVCenter, model.categories[index]);
            painter.restore();
        }
    }

    if (!model.center.empty() && std::isfinite(model.center.front())
        && model.center.front() > 0.0) {
        const QPointF left = mapper.to_pixel(-0.5, model.center.front());
        const QPointF right = mapper.to_pixel(
            static_cast<double>(bar_values.size()) - 0.5,
            model.center.front());
        painter.setPen(QPen(QColor("#c62828"), 1.6, Qt::DashLine));
        painter.drawLine(left, right);
    }

    if (!model.cumulative_percent.empty()) {
        // Minitab places cum-% markers on the right edge of each bar, not the center.
        const auto cumulative_point = [&](std::size_t index) -> QPointF {
            const QPointF center = mapper.to_pixel(
                static_cast<double>(index),
                model.cumulative_percent[index] / 100.0 * y_max);
            return QPointF(center.x() + bar_width * 0.5, center.y());
        };
        painter.setPen(QPen(QColor("#c62828"), 1.8));
        painter.setBrush(QColor("#c62828"));
        for (std::size_t index = 0; index < model.cumulative_percent.size(); ++index) {
            const QPointF point = cumulative_point(index);
            if (index > 0) {
                painter.drawLine(cumulative_point(index - 1), point);
            }
            painter.drawEllipse(point, 3.5, 3.5);
        }
    }

    painter.setPen(QColor("#c62828"));
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
    if (show_cumulative) {
        for (int tick = 0; tick <= 100; tick += 20) {
            const QPointF point = mapper.to_pixel(
                static_cast<double>(bar_values.size()) - 0.5,
                static_cast<double>(tick) / 100.0 * y_max);
            painter.drawText(
                QRectF(plot.right() + 6.0, point.y() - 8.0, 42.0, 16.0),
                Qt::AlignLeft | Qt::AlignVCenter,
                QStringLiteral("%1%").arg(tick));
        }
    }

    if (!show_cumulative) {
        return;
    }

    // Stats rows sit below the slanted-label band to avoid collisions.
    constexpr double kLabelBand = 78.0;
    constexpr double kStatsTop = kLabelBand + 8.0;
    constexpr double kRowHeight = 16.0;
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
    const QStringList row_labels = {
        (english_chart(model) ? QStringLiteral("Count") : QStringLiteral("计数")),
        (english_chart(model) ? QStringLiteral("Percent") : QStringLiteral("百分比")),
        (english_chart(model) ? QStringLiteral("Cum. %") : QStringLiteral("累积 %"))};
    for (int row = 0; row < row_labels.size(); ++row) {
        painter.setPen(theme_colors(model).text);
        painter.drawText(
            QRectF(area.left() + 2.0, plot.bottom() + kStatsTop + row * kRowHeight, 58.0, kRowHeight),
            Qt::AlignRight | Qt::AlignVCenter, row_labels[row]);
    }
    for (std::size_t index = 0; index < bar_values.size(); ++index) {
        const QPointF point = mapper.to_pixel(static_cast<double>(index), 0.0);
        const double percent = total_count > 0.0
            ? 100.0 * bar_values[index] / total_count
            : 0.0;
        const double cumulative = index < model.cumulative_percent.size()
            ? model.cumulative_percent[index] : 0.0;
        painter.setPen(theme_colors(model).text);
        painter.drawText(QRectF(point.x() - 30.0, plot.bottom() + kStatsTop, 60.0, kRowHeight),
                         Qt::AlignCenter,
                         QString::number(bar_values[index], 'f', 0));
        painter.drawText(QRectF(point.x() - 30.0, plot.bottom() + kStatsTop + kRowHeight, 60.0, kRowHeight),
                         Qt::AlignCenter, QString::number(percent, 'f', 1));
        painter.drawText(QRectF(point.x() - 30.0, plot.bottom() + kStatsTop + 2.0 * kRowHeight, 60.0, kRowHeight),
                         Qt::AlignCenter, QString::number(cumulative, 'f', 1));
    }
}

void render_interval(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const ChartPlotContext plot_context = build_interval_plot_context(model, area);
    if (!plot_context.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const QRectF plot = plot_context.plot;
    const ChartCoordinateMapper& mapper = plot_context.mapper;
    const std::size_t count = std::min({
        model.values.size(), model.interval_lower.size(), model.interval_upper.size()});
    const double minimum = mapper.y_min();
    const double maximum = mapper.y_max();
    if (model.show_grid) {
        painter.setPen(QPen(theme_colors(model).grid, 1.0));
        for (int tick = 0; tick <= 5; ++tick) {
            const double value = minimum + (maximum - minimum) * tick / 5.0;
            const double y = mapper.to_pixel(0.0, value).y();
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            painter.setPen(theme_colors(model).muted_text);
            painter.drawText(QRectF(area.left(), y - 9.0, 52.0, 18.0),
                             Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(value, 'g', 5));
            painter.setPen(QPen(theme_colors(model).grid, 1.0));
        }
    }
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    if (model.target && std::isfinite(*model.target)) {
        const double y = mapper.to_pixel(0.0, *model.target).y();
        if (y >= plot.top() && y <= plot.bottom()) {
            painter.setPen(QPen(theme_colors(model).axis, 1.5, Qt::DashLine));
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
    }
    // Only thin labels. Keep every visible marker and its complete tooltip.
    const QFontMetricsF metrics(painter.font());
    const double spacing = std::abs(mapper.to_pixel(1.0, minimum).x()
                                    - mapper.to_pixel(0.0, minimum).x());
    const double label_width = std::min(160.0, std::max(54.0, spacing - 4.0));
    double next_label = area.left();
    painter.setBrush(QColor("#1565c0"));
    for (std::size_t index = 0; index < count; ++index) {
        const QPointF point = mapper.to_pixel(static_cast<double>(index), model.values[index]);
        const QPointF lower = mapper.to_pixel(
            static_cast<double>(index), model.interval_lower[index]);
        const QPointF upper = mapper.to_pixel(
            static_cast<double>(index), model.interval_upper[index]);
        painter.save();
        painter.setClipRect(plot, Qt::IntersectClip);
        painter.setPen(QPen(QColor("#455a64"), 1.4));
        painter.drawLine(lower, upper);
        painter.drawLine(lower + QPointF(-5.0, 0.0), lower + QPointF(5.0, 0.0));
        painter.drawLine(upper + QPointF(-5.0, 0.0), upper + QPointF(5.0, 0.0));
        painter.setPen(Qt::NoPen);
        const bool selected = std::find(model.view.selected_points.cbegin(),
                                        model.view.selected_points.cend(), index)
            != model.view.selected_points.cend();
        const bool hovered = model.view.hovered_point.has_value()
            && *model.view.hovered_point == index;
        painter.setBrush(selected ? QColor("#ff9800") : QColor("#1565c0"));
        painter.drawEllipse(point, selected ? 6.0 : 4.0, selected ? 6.0 : 4.0);
        if (hovered) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor("#0d47a1"), 2.0));
            painter.drawEllipse(point, 9.0, 9.0);
        }
        painter.restore();
        if (index < static_cast<std::size_t>(model.categories.size())
            && point.x() >= plot.left() && point.x() <= plot.right()) {
            const auto& label = model.categories[index];
            const double width = std::min(label_width, static_cast<double>(metrics.horizontalAdvance(label)) + 2.0);
            const double left = point.x() - width * 0.5;
            if (left >= next_label && left + width <= area.right()) {
                painter.setPen(theme_colors(model).text);
                painter.drawText(QRectF(left, plot.bottom() + 4.0, width, 18.0),
                                 Qt::AlignCenter, metrics.elidedText(label, Qt::ElideMiddle, width));
                next_label = left + width + 4.0;
            }
        }
    }
    draw_title_and_axes(painter, area, plot, model);
}

void render_bubble(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const auto context = build_chart_plot_context(model, area);
    const std::size_t count = std::min({model.x_values.size(), model.values.size(), model.bubble_sizes.size()});
    if (!context.valid || count == 0) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const auto& plot = context.plot;
    const auto& mapper = context.mapper;
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    double size_min = std::numeric_limits<double>::infinity(), size_max = -size_min;
    for (double value : model.bubble_sizes) if (std::isfinite(value)) {
        size_min = std::min(size_min, value); size_max = std::max(size_max, value);
    }
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    const auto group_color = [](const QString& group) {
        const uint hash = qHash(group);
        return QColor::fromHsv(static_cast<int>(hash % 360U), 150, 210, 180);
    };
    for (std::size_t index = 0; index < count; ++index) {
        if (!chart_series_is_visible(model.value_style) || !std::isfinite(model.x_values[index])
            || !std::isfinite(model.values[index]) || !std::isfinite(model.bubble_sizes[index])) continue;
        const double fraction = size_max > size_min
            ? (model.bubble_sizes[index] - size_min) / (size_max - size_min) : 0.5;
        const double radius = 4.0 + std::sqrt(std::clamp(fraction, 0.0, 1.0)) * 18.0;
        const QPointF point = mapper.to_pixel(model.x_values[index], model.values[index]);
        const QString group = index < static_cast<std::size_t>(model.point_groups.size())
            ? model.point_groups[index] : QStringLiteral("全部");
        painter.setPen(QPen(group_color(group).darker(130), 1.0));
        painter.setBrush(group_color(group));
        painter.drawEllipse(point, radius, radius);
        if (index < static_cast<std::size_t>(model.point_labels.size())
            && !model.point_labels[index].isEmpty()) {
            painter.setPen(theme_colors(model).text);
            painter.drawText(point + QPointF(radius + 2.0, 0.0), model.point_labels[index]);
        }
    }
    painter.restore();
    draw_title_and_axes(painter, area, plot, model);
}

void draw_matrix_grid_labels(QPainter& painter, const QRectF& area,
                             const ChartMatrixGridLayout& layout,
                             const std::vector<QString>& columns, const std::vector<QString>& rows)
{
    const auto row_stride = static_cast<std::size_t>(std::max(1.0, std::ceil(14.0 / layout.cell_height)));
    painter.save();
    painter.setClipRect(QRectF(area.left(), layout.viewport.top(),
        layout.viewport.left() - area.left() - 4.0, layout.viewport.height()), Qt::IntersectClip);
    for (std::size_t row = layout.first_row; row < layout.first_row + layout.visible_row_count && row < rows.size(); ++row) {
        if (row % row_stride != 0) continue;
        painter.drawText(QRectF(area.left() + 4.0, layout.origin.y() + (row + 0.5) * layout.cell_height - std::max(14.0, layout.cell_height) * 0.5,
            layout.viewport.left() - area.left() - 10.0, std::max(14.0, layout.cell_height)),
            Qt::AlignRight | Qt::AlignVCenter, rows[row]);
    }
    painter.restore();
    const auto column_stride = static_cast<std::size_t>(std::max(1.0, std::ceil(24.0 / layout.cell_width)));
    painter.save();
    painter.setClipRect(QRectF(layout.viewport.left(), area.top() + 32.0, layout.viewport.width(), 18.0), Qt::IntersectClip);
    for (std::size_t column = layout.first_column; column < layout.first_column + layout.visible_column_count && column < columns.size(); ++column) {
        if (column % column_stride != 0) continue;
        const double width = layout.cell_width * column_stride - 2.0;
        const QRectF label(layout.origin.x() + (column + 0.5) * layout.cell_width - width * 0.5, area.top() + 32.0, width, 18.0);
        painter.drawText(label, Qt::AlignCenter, painter.fontMetrics().elidedText(columns[column], Qt::ElideRight, std::max(1, static_cast<int>(label.width()))));
    }
    painter.restore();
}

void render_correlation(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const ChartMatrixGridLayout layout = build_correlation_grid_layout(model, area);
    const std::size_t count = layout.row_count;
    if (!layout.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const double cell = layout.cell_width;
    const QPointF origin = layout.origin;
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
    painter.save();
    painter.setClipRect(layout.viewport);
    for (std::size_t row = layout.first_row;
         row < layout.first_row + layout.visible_row_count; ++row) {
        for (std::size_t column = layout.first_column;
             column < layout.first_column + layout.visible_column_count; ++column) {
            if (row >= model.matrix_values.size() || column >= model.matrix_values[row].size()
                || !std::isfinite(model.matrix_values[row][column])) continue;
            const double value = model.matrix_values[row][column];
            const double intensity = std::clamp(std::abs(value), 0.0, 1.0);
            const QColor color = value >= 0.0
                ? QColor(33, 113, 181, static_cast<int>(45.0 + intensity * 190.0))
                : QColor(203, 50, 52, static_cast<int>(45.0 + intensity * 190.0));
            const QRectF cell_rect(origin.x() + static_cast<double>(column) * cell,
                                   origin.y() + static_cast<double>(row) * cell,
                                   cell - 2.0, cell - 2.0);
            painter.fillRect(cell_rect, color);
            painter.setPen(theme_colors(model).text);
            painter.drawText(cell_rect, Qt::AlignCenter,
                             QString::number(value, 'f', 2));
        }
    }
    painter.restore();
    painter.setPen(theme_colors(model).text);
    draw_matrix_grid_labels(painter, area, layout, model.matrix_labels, model.matrix_labels);
    painter.drawText(QRectF(area.left(), area.top() + 8.0, area.width(), 24.0),
                     Qt::AlignCenter, model.title);
}

QColor scale_color(double value, double minimum, double maximum)
{
    const double span = std::max(1.0e-12, maximum - minimum);
    const double t = std::clamp((value - minimum) / span, 0.0, 1.0);
    return QColor::fromHsv(static_cast<int>(std::lround(220.0 - t * 220.0)), 170, 230);
}

QColor group_color(const QString& group)
{
    const uint hash = qHash(group.isEmpty() ? QStringLiteral("全部") : group);
    return QColor::fromHsv(static_cast<int>(hash % 360U), 150, 210, 200);
}

void render_ecdf(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const ChartPlotContext plot_context = build_ecdf_plot_context(model, area);
    if (!plot_context.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const QRectF plot = plot_context.plot;
    const ChartCoordinateMapper& mapper = plot_context.mapper;
    const std::size_t count = std::min(model.x_values.size(), model.values.size());
    const double x_max = mapper.x_max();
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    painter.setPen(QPen(QColor(model.value_style.color), model.value_style.line_width));
    QPainterPath path;
    path.moveTo(mapper.to_pixel(model.x_values.front(), 0.0));
    double previous = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        const QPointF low = mapper.to_pixel(model.x_values[index], previous);
        const QPointF high = mapper.to_pixel(model.x_values[index], model.values[index]);
        path.lineTo(low);
        path.lineTo(high);
        previous = model.values[index];
    }
    path.lineTo(mapper.to_pixel(x_max, previous));
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    if (chart_series_is_visible(model.value_style) && model.value_style.line_width > 0.0) painter.drawPath(path);
    painter.restore();
    draw_title_and_axes(painter, area, plot, model);
}

void render_matrix(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const ChartMatrixGridLayout layout = build_matrix_grid_layout(model, area);
    const std::size_t count = layout.row_count;
    if (!layout.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const double cell = layout.cell_width;
    const QPointF origin = layout.origin;
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
    painter.save();
    painter.setClipRect(layout.viewport);
    for (std::size_t row = layout.first_row;
         row < layout.first_row + layout.visible_row_count; ++row) {
        for (std::size_t column = layout.first_column;
             column < layout.first_column + layout.visible_column_count; ++column) {
            const QRectF cell_rect(origin.x() + static_cast<double>(column) * cell,
                                   origin.y() + static_cast<double>(row) * cell,
                                   cell - 4.0, cell - 4.0);
            painter.fillRect(cell_rect, QColor("#f7fafc"));
            painter.setPen(QColor("#90a4ae"));
            painter.drawRect(cell_rect);
            if (row == column) {
                painter.setPen(theme_colors(model).text);
                painter.drawText(cell_rect, Qt::AlignCenter, model.matrix_labels[row]);
                continue;
            }
            if (row >= model.matrix_values.size() || column >= model.matrix_values.size()) continue;
            const auto& xs = model.matrix_values[column];
            const auto& ys = model.matrix_values[row];
            const std::size_t n = std::min(xs.size(), ys.size());
            if (n == 0) {
                continue;
            }
            double x_min = std::numeric_limits<double>::infinity(), x_max = -x_min;
            double y_min = x_min, y_max = -x_min;
            for (std::size_t index = 0; index < n; ++index) {
                if (!std::isfinite(xs[index]) || !std::isfinite(ys[index])) continue;
                x_min = std::min(x_min, xs[index]); x_max = std::max(x_max, xs[index]);
                y_min = std::min(y_min, ys[index]); y_max = std::max(y_max, ys[index]);
            }
            if (!std::isfinite(x_min)) continue;
            ChartCoordinateMapper mapper(cell_rect.adjusted(4.0, 4.0, -4.0, -4.0));
            mapper.set_data_range(x_min, x_min == x_max ? x_min + 1.0 : x_max,
                                  y_min, y_min == y_max ? y_min + 1.0 : y_max);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor("#1565c0"));
            auto indices = datalab::reporting::chart_visible_point_indices(
                xs, ys, cell_rect, mapper);
            for (std::size_t index : model.view.selected_points)
                if (index < n) indices.push_back(index);
            if (model.view.hovered_point.has_value() && *model.view.hovered_point < n) indices.push_back(*model.view.hovered_point);
            std::sort(indices.begin(), indices.end());
            indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
            const std::set<std::size_t> selected(model.view.selected_points.begin(), model.view.selected_points.end());
            painter.save();
            painter.setClipRect(cell_rect, Qt::IntersectClip);
            for (const std::size_t index : indices) {
                if (index >= n || !std::isfinite(xs[index]) || !std::isfinite(ys[index])) continue;
                const bool highlighted = selected.count(index) != 0 || model.view.hovered_point == index;
                painter.setBrush(highlighted ? QColor("#e67e22") : QColor("#1565c0"));
                painter.drawEllipse(mapper.to_pixel(xs[index], ys[index]), highlighted ? 4.0 : 1.8, highlighted ? 4.0 : 1.8);
            }
            painter.restore();
        }
    }
    painter.restore();
    painter.setPen(theme_colors(model).text);
    painter.drawText(QRectF(area.left(), area.top() + 6.0, area.width(), 24.0),
                     Qt::AlignCenter, model.title);
}

void draw_marginal_histogram(
    QPainter& painter, const QRectF& strip, const std::vector<double>& edges,
    const std::vector<double>& counts, const ChartCoordinateMapper& mapper, bool vertical)
{
    if (edges.size() < 2 || strip.width() <= 0.0 || strip.height() <= 0.0) return;
    const std::size_t count = std::min(counts.size(), edges.size() - 1);
    double maximum = 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        if (std::isfinite(counts[index])) maximum = std::max(maximum, counts[index]);
    }
    if (!(maximum > 0.0)) return;
    painter.save();
    painter.setClipRect(strip, Qt::IntersectClip);
    for (std::size_t index = 0; index < count; ++index) {
        if (!std::isfinite(edges[index]) || !std::isfinite(edges[index + 1])
            || !(edges[index] < edges[index + 1])
            || !std::isfinite(counts[index]) || !(counts[index] > 0.0)) continue;
        const double fraction = counts[index] / maximum;
        QRectF bar;
        if (vertical) {
            const double top = mapper.to_pixel(0.0, edges[index + 1]).y();
            const double bottom = mapper.to_pixel(0.0, edges[index]).y();
            bar = QRectF(strip.left(), top, fraction * strip.width(), bottom - top);
        } else {
            const double left = mapper.to_pixel(edges[index], 0.0).x();
            const double right = mapper.to_pixel(edges[index + 1], 0.0).x();
            bar = QRectF(left, strip.bottom() - fraction * strip.height(),
                         right - left, fraction * strip.height());
        }
        painter.fillRect(bar, QColor("#90caf9"));
        painter.setPen(QColor("#1565c0"));
        painter.drawRect(bar);
    }
    painter.restore();
}

void render_marginal(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const ChartMarginalPlotLayout layout = chart_marginal_plot_layout(area);
    const ChartPlotContext context = build_chart_plot_context(model, area);
    if (!layout.valid || !context.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    render_scatter(painter, layout.scatter_canvas, model, false);
    draw_marginal_histogram(painter, layout.x_histogram, model.histogram_edges,
                           model.histogram_counts, context.mapper, false);
    draw_marginal_histogram(painter, layout.y_histogram, model.histogram_edges_y,
                           model.histogram_counts_y, context.mapper, true);
    painter.setPen(theme_colors(model).text);
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 11, QFont::Bold));
    painter.drawText(QRectF(area.left(), area.top(), area.width(), 26.0),
                     Qt::AlignCenter, model.title);
}

void render_parallel(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const auto context = build_parallel_plot_context(model, area);
    const auto& plot = context.plot;
    const std::size_t axes = model.matrix_labels.size();
    if (!context.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    for (std::size_t axis = 0; axis < axes; ++axis) {
        const double x = context.mapper.to_pixel(static_cast<double>(axis), 0.0).x();
        if (x < plot.left() || x > plot.right()) continue;
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        painter.drawText(QRectF(x - 40.0, plot.bottom() + 4.0, 80.0, 18.0),
                         Qt::AlignCenter, model.matrix_labels[axis]);
    }
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    for (std::size_t row = 0; row < model.matrix_values.size(); ++row) {
        const QString group = row < static_cast<std::size_t>(model.point_groups.size())
            ? model.point_groups[row] : QStringLiteral("全部");
        QColor color = group_color(group);
        const bool selected = std::find(model.view.selected_points.cbegin(),
                                        model.view.selected_points.cend(), row)
            != model.view.selected_points.cend();
        const bool hovered = model.view.hovered_point.has_value()
            && *model.view.hovered_point == row;
        color.setAlpha(selected || hovered ? 230 : 140);
        painter.setPen(QPen(color, selected || hovered ? 3.0 : 1.2));
        QPainterPath path;
        bool started = false;
        for (std::size_t axis = 0; axis < axes && axis < model.matrix_values[row].size(); ++axis) {
            const auto projected = chart_parallel_point(model, context, row, axis);
            if (!projected.has_value()) { started = false; continue; }
            const QPointF point = *projected;
            if (!started) {
                path.moveTo(point);
                started = true;
            } else {
                path.lineTo(point);
            }
        }
        painter.drawPath(path);
    }
    painter.restore();
    draw_title_and_axes(painter, area, plot, model);
}

void render_heatmap(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const std::vector<QString>& columns = model.matrix_labels;
    const std::vector<QString>& rows = model.categories.empty() ? model.matrix_labels : model.categories;
    if (columns.empty() || rows.empty() || model.matrix_values.empty()) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const ChartMatrixGridLayout layout = build_heatmap_grid_layout(model, area);
    if (!layout.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const double minimum = model.color_min.value_or(-1.0);
    const double maximum = model.color_max.value_or(1.0);
    const double cell_w = layout.cell_width;
    const double cell_h = layout.cell_height;
    const QPointF origin = layout.origin;
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
    painter.save();
    painter.setClipRect(layout.viewport);
    for (std::size_t row = layout.first_row;
         row < layout.first_row + layout.visible_row_count; ++row) {
        for (std::size_t column = layout.first_column;
             column < layout.first_column + layout.visible_column_count; ++column) {
            if (row >= model.matrix_values.size() || column >= model.matrix_values[row].size()
                || !std::isfinite(model.matrix_values[row][column])) continue;
            const double value = model.matrix_values[row][column];
            const QRectF cell_rect(origin.x() + static_cast<double>(column) * cell_w,
                                   origin.y() + static_cast<double>(row) * cell_h,
                                   cell_w - 2.0, cell_h - 2.0);
            painter.fillRect(cell_rect, scale_color(value, minimum, maximum));
            painter.setPen(theme_colors(model).text);
            painter.drawText(cell_rect, Qt::AlignCenter, QString::number(value, 'f', 2));

        }
    }
    painter.restore();
    painter.setPen(theme_colors(model).text);
    draw_matrix_grid_labels(painter, area, layout, columns, rows);
    painter.drawText(QRectF(area.left(), area.top() + 8.0, area.width(), 24.0),
                     Qt::AlignCenter, model.title);
}

QString format_time_series_x_tick_label(double x_value)
{
    if (x_value < 1.0e9 || x_value > 1.0e11) {
        return QString::number(x_value, 'g', 4);
    }
    const qint64 seconds = static_cast<qint64>(std::llround(x_value));
    const QDateTime date_time = QDateTime::fromSecsSinceEpoch(seconds);
    if (!date_time.isValid()) {
        return QString::number(x_value, 'g', 4);
    }
    return date_time.toString(QStringLiteral("yyyy/MM/dd HH:mm"));
}

void draw_time_series_x_axis_labels(
    QPainter& painter,
    const QRectF& area,
    const ChartModel& model)
{
    const ChartPlotContext context = build_scatter_plot_context(model, area);
    if (!context.valid) {
        return;
    }
    if (worksheet_series(model)) {
        draw_observation_ticks(painter, context, model);
        return;
    }
    const QRectF& plot = context.plot;
    const ChartCoordinateMapper& mapper = context.mapper;
    const double x_min = mapper.x_min();
    const double x_max = mapper.x_max();
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), model.axis_font_size));
    painter.setPen(theme_colors(model).muted_text);
    for (int tick = 0; tick <= 5; ++tick) {
        const double fraction = static_cast<double>(tick) / 5.0;
        const double x_value = x_min + (x_max - x_min) * fraction;
        const QPointF pixel = mapper.to_pixel(x_value, mapper.y_min());
        painter.drawText(
            QRectF(pixel.x() - 44.0, plot.bottom() + 4.0, 88.0, 16.0),
            Qt::AlignCenter,
            format_time_series_x_tick_label(x_value));
    }
}

void render_time_series(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    std::vector<double> implicit_x;
    if (model.x_values.empty()) {
        implicit_x.resize(model.values.size());
        std::iota(implicit_x.begin(), implicit_x.end(), 0.0);
    }
    const auto& base_x = model.x_values.empty() ? implicit_x : model.x_values;

    render_scatter(painter, area, model);
    draw_time_series_x_axis_labels(painter, area, model);
    if (!worksheet_series(model))
        draw_time_series_line(painter, model, build_scatter_plot_context(model, area), base_x);
}

void render_area(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    std::vector<double> implicit_x;
    if (model.x_values.empty()) {
        implicit_x.resize(model.values.size());
        std::iota(implicit_x.begin(), implicit_x.end(), 0.0);
    }
    const auto& base_x = model.x_values.empty() ? implicit_x : model.x_values;

    const ChartPlotContext context = build_scatter_plot_context(model, area);
    const QRectF& plot = context.plot;
    const std::size_t count = std::min(base_x.size(), model.values.size());
    if (count < 2 || !context.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const double y_min = 0.0;
    const ChartCoordinateMapper& mapper = context.mapper;
    QPainterPath path;
    const auto visible_indices = datalab::reporting::chart_downsample_indices(
        base_x, model.values, plot, mapper);
    if (visible_indices.empty()) {
        render_time_series(painter, area, model);
        return;
    }
    std::optional<std::size_t> previous;
    for (const std::size_t index : visible_indices) {
        if (!previous.has_value() || !datalab::reporting::chart_samples_are_connected(
                base_x, model.values, *previous, index)) {
            if (previous.has_value()) {
                path.lineTo(mapper.to_pixel(base_x[*previous], y_min));
                path.closeSubpath();
            }
            path.moveTo(mapper.to_pixel(base_x[index], y_min));
        }
        path.lineTo(mapper.to_pixel(base_x[index], model.values[index]));
        previous = index;
    }
    path.lineTo(mapper.to_pixel(base_x[*previous], y_min));
    path.closeSubpath();
    QColor fill(model.value_style.color);
    fill.setAlpha(90);
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    if (chart_series_is_visible(model.value_style)) painter.fillPath(path, fill);
    painter.restore();
    render_time_series(painter, area, model);
}

void render_contour(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const auto context = build_contour_plot_context(model, area);
    const auto& plot = context.plot;
    // Contour point grids: matrix size == axis size; hexbin edge grids: matrix == axes-1.
    const std::size_t cell_rows = model.contour_y.size() >= 2 ? model.contour_y.size() - 1 : 0;
    const std::size_t cell_cols = model.contour_x.size() >= 2 ? model.contour_x.size() - 1 : 0;
    if (!context.valid || model.contour_x.size() < 2 || model.contour_y.size() < 2
        || model.matrix_values.size() < cell_rows) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const double c_min = model.color_min.value_or(0.0);
    const double c_max = model.color_max.value_or(1.0);
    const auto& mapper = context.mapper;
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    for (std::size_t row = 0; row < cell_rows; ++row) {
        if (row >= model.matrix_values.size()) continue;
        for (std::size_t column = 0; column < std::min(cell_cols, model.matrix_values[row].size()); ++column) {
            const double value = model.matrix_values[row][column];
            if (!std::isfinite(value)) continue;
            const QPointF top_left = mapper.to_pixel(model.contour_x[column], model.contour_y[row + 1]);
            const QPointF bottom_right = mapper.to_pixel(model.contour_x[column + 1], model.contour_y[row]);
            painter.fillRect(QRectF(top_left, bottom_right).normalized(),
                             scale_color(value, c_min, c_max));
        }
    }
    painter.restore();
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    draw_title_and_axes(painter, area, plot, model);
}

void render_violin(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    if (model.series.empty()) {
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const ChartPlotContext plot_context = build_violin_plot_context(model, area);
    if (!plot_context.valid) {
        painter.setPen(theme_colors(model).muted_text);
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const QRectF plot = plot_context.plot;
    const ChartCoordinateMapper& mapper = plot_context.mapper;
    const std::size_t box_count = std::min({
        model.box_min.size(), model.box_q1.size(), model.box_median.size(),
        model.box_q3.size(), model.box_max.size()});
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    draw_title_and_axes(painter, area, plot, model);

    const double half_width = 0.35;
    for (std::size_t index = 0; index < box_count; ++index) {
        painter.save();
        painter.setClipRect(plot, Qt::IntersectClip);
        const double center = static_cast<double>(index);
        if (index < model.series.size() && chart_series_is_visible(model.series[index].style)) {
            const ChartSeries& density = model.series[index];
            const std::size_t count = std::min(density.x_values.size(), density.values.size());
            if (count >= 2) {
                QPainterPath path;
                for (std::size_t i = 0; i < count; ++i) {
                    const QPointF point = mapper.to_pixel(
                        center - half_width * density.x_values[i], density.values[i]);
                    if (i == 0) {
                        path.moveTo(point);
                    } else {
                        path.lineTo(point);
                    }
                }
                for (std::size_t i = count; i-- > 0;) {
                    path.lineTo(mapper.to_pixel(
                        center + half_width * density.x_values[i], density.values[i]));
                }
                path.closeSubpath();
                QColor fill("#90caf9");
                fill.setAlpha(140);
                painter.fillPath(path, series_fill_color(density, fill));
                painter.setPen(QPen(series_color(density), 1.0));
                painter.drawPath(path);
            }
        }
        const QPointF max_p = mapper.to_pixel(center, model.box_max[index]);
        const QPointF min_p = mapper.to_pixel(center, model.box_min[index]);
        const QPointF q3 = mapper.to_pixel(center, model.box_q3[index]);
        const QPointF q1 = mapper.to_pixel(center, model.box_q1[index]);
        const QPointF med = mapper.to_pixel(center, model.box_median[index]);
        const double box_w = std::min(18.0, plot.width() / static_cast<double>(box_count) * 0.15);
        painter.setPen(QPen(QColor("#0d47a1"), 1.4));
        painter.drawLine(max_p, q3);
        painter.drawLine(min_p, q1);
        painter.fillRect(QRectF(QPointF(q3.x() - box_w / 2.0, q3.y()),
                                QPointF(q1.x() + box_w / 2.0, q1.y())),
                         QColor("#bbdefb"));
        painter.drawRect(QRectF(QPointF(q3.x() - box_w / 2.0, q3.y()),
                                QPointF(q1.x() + box_w / 2.0, q1.y())));
        painter.drawLine(QPointF(med.x() - box_w / 2.0, med.y()),
                         QPointF(med.x() + box_w / 2.0, med.y()));
        painter.restore();
        if (index < static_cast<std::size_t>(model.box_labels.size())) {
            painter.setPen(theme_colors(model).muted_text);
            painter.drawText(QRectF(min_p.x() - 40.0, plot.bottom() + 4.0, 80.0, 18.0),
                             Qt::AlignCenter, model.box_labels[index]);
        }
    }
}

void render_surface(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    const auto context = build_surface_plot_context(model, area);
    if (!context.valid) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    const auto& plot = context.plot;
    painter.save();
    painter.setClipRect(plot, Qt::IntersectClip);
    for (std::size_t row = 0; row < model.contour_y.size(); ++row) {
        for (std::size_t column = 0; column < model.contour_x.size(); ++column) {
            const auto start = chart_surface_point(model, context, row, column);
            if (!start.has_value()) continue;
            painter.setPen(QPen(scale_color(model.matrix_values[row][column],
                context.surface_z_min, context.surface_z_max), 1.2));
            painter.setBrush(painter.pen().color());
            painter.drawEllipse(*start, 2.0, 2.0);
            if (column + 1 < model.contour_x.size()) {
                const auto end = chart_surface_point(model, context, row, column + 1);
                if (end.has_value()) painter.drawLine(*start, *end);
            }
            if (row + 1 < model.contour_y.size()) {
                const auto end = chart_surface_point(model, context, row + 1, column);
                if (end.has_value()) painter.drawLine(*start, *end);
            }
        }
    }
    painter.restore();
    painter.setPen(QPen(theme_colors(model).axis, 1.2));
    painter.drawLine(plot.bottomLeft(), plot.topLeft());
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    draw_title_and_axes(painter, area, plot, model);
}

void render_pie(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    if (model.category_values.empty()) {
        painter.drawText(area, Qt::AlignCenter, no_displayable_data_text(model));
        return;
    }
    double total = 0.0;
    for (double value : model.category_values) if (std::isfinite(value) && value > 0.0) total += value;
    const double size = std::min(area.width(), area.height()) * 0.55;
    const QRectF pie(area.center().x() - size / 2.0, area.center().y() - size / 2.2, size, size);
    double angle = 90.0 * 16.0;
    for (std::size_t index = 0; index < model.category_values.size(); ++index) {
        if (!std::isfinite(model.category_values[index]) || model.category_values[index] <= 0.0) continue;
        const double span = total <= 0.0
            ? 0.0
            : -model.category_values[index] / total * 360.0 * 16.0;
        painter.setBrush(group_color(index < static_cast<std::size_t>(model.categories.size())
            ? model.categories[index] : QString::number(static_cast<int>(index))));
        painter.setPen(QPen(QColor("#ffffff"), 1.2));
        painter.drawPie(pie, static_cast<int>(angle), static_cast<int>(span));
        angle += span;
    }
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 8));
    double legend_y = area.bottom() - 24.0 * static_cast<double>(model.categories.size()) - 12.0;
    for (std::size_t index = 0; index < model.categories.size(); ++index) {
        const QString percent = index < model.cumulative_percent.size()
            ? QString::number(model.cumulative_percent[index], 'f', 1) + QStringLiteral("%")
            : QString();
        painter.setBrush(group_color(model.categories[index]));
        painter.setPen(Qt::NoPen);
        painter.drawRect(QRectF(area.left() + 24.0, legend_y, 12.0, 12.0));
        painter.setPen(theme_colors(model).text);
        painter.drawText(QRectF(area.left() + 42.0, legend_y - 2.0, area.width() - 60.0, 18.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         model.categories[index] + QStringLiteral("  ") + percent);
        legend_y += 20.0;
    }
    painter.setPen(theme_colors(model).text);
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 11, QFont::Bold));
    painter.drawText(QRectF(area.left(), area.top() + 8.0, area.width(), 24.0),
                     Qt::AlignCenter, model.title);
}

}  // namespace

void ChartRenderer::render(QPainter& painter, const QRectF& area, const ChartModel& model)
{
    painter.save();
    painter.fillRect(area, theme_colors(model).background);
    fill_data_region(painter, area, model);
    painter.setRenderHint(QPainter::Antialiasing, true);
    switch (model.kind) {
    case ChartKind::Histogram:
        render_histogram(painter, area, model);
        break;
    case ChartKind::BoxPlot:
        render_boxplot(painter, area, model);
        break;
    case ChartKind::Pareto:
        render_pareto(painter, area, model);
        break;
    case ChartKind::Probability:
        render_probability(painter, area, model);
        break;
    case ChartKind::Scatter:
        render_scatter(painter, area, model);
        break;
    case ChartKind::Interval:
        render_interval(painter, area, model);
        break;
    case ChartKind::Correlation:
        render_correlation(painter, area, model);
        break;
    case ChartKind::Bubble:
        render_bubble(painter, area, model);
        break;
    case ChartKind::Ecdf:
        render_ecdf(painter, area, model);
        break;
    case ChartKind::Matrix:
        render_matrix(painter, area, model);
        break;
    case ChartKind::Marginal:
        render_marginal(painter, area, model);
        break;
    case ChartKind::Parallel:
        render_parallel(painter, area, model);
        break;
    case ChartKind::Heatmap:
        render_heatmap(painter, area, model);
        break;
    case ChartKind::TimeSeries:
        render_time_series(painter, area, model);
        break;
    case ChartKind::Area:
        render_area(painter, area, model);
        break;
    case ChartKind::Contour:
        render_contour(painter, area, model);
        break;
    case ChartKind::Surface:
        render_surface(painter, area, model);
        break;
    case ChartKind::Pie:
        render_pie(painter, area, model);
        break;
    case ChartKind::Density:
        render_area(painter, area, model);
        break;
    case ChartKind::Hexbin:
        render_contour(painter, area, model);
        break;
    case ChartKind::Bar:
        render_pareto(painter, area, model);
        break;
    case ChartKind::Violin:
        render_violin(painter, area, model);
        break;
    case ChartKind::Control:
    default:
        render_control(painter, area, model);
        break;
    }
    chart_interaction::paint_selection(painter, model, area);
    painter.restore();
}

QPixmap ChartRenderer::render_to_pixmap(
    const ChartModel& model,
    const QSize& size,
    qreal device_pixel_ratio)
{
    const qreal safe_ratio = device_pixel_ratio > 0.0 ? device_pixel_ratio : 1.0;
    const int pixel_width = std::max(1, static_cast<int>(std::lround(size.width() * safe_ratio)));
    const int pixel_height = std::max(1, static_cast<int>(std::lround(size.height() * safe_ratio)));
    QPixmap pixmap(pixel_width, pixel_height);
    pixmap.setDevicePixelRatio(safe_ratio);
    pixmap.fill(theme_colors(model).background);
    QPainter painter(&pixmap);
    render(painter, QRectF(0.0, 0.0, size.width(), size.height()), model);
    return pixmap;
}
