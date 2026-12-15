#pragma once

#include "reporting/chart_model.h"

#include <optional>
#include <vector>

// Safe to reuse on a different worksheet. No labels, measurements, control
// limits, axis bounds, series identities, row selections or hidden states.
struct ChartAppearance {
    explicit ChartAppearance(const ChartModel& m)
        : theme(m.theme_preset), grid_color(m.grid_color), fill(m.data_region_fill),
          grid(m.show_grid), legend(m.show_legend), title_size(m.title_font_size),
          axis_size(m.axis_font_size), legend_size(m.legend_font_size), width(m.line_width),
          primary(m.value_style)
    {
        primary.visible = true;
    }

    void apply(ChartModel& m) const
    {
        m.theme_preset = theme;
        m.grid_color = grid_color;
        m.data_region_fill = fill;
        m.show_grid = grid;
        m.show_legend = legend;
        m.title_font_size = title_size;
        m.axis_font_size = axis_size;
        m.legend_font_size = legend_size;
        m.line_width = width;
        const bool visible = m.value_style.visible;
        m.value_style = primary;
        m.value_style.visible = visible;
    }

    QString theme, grid_color, fill;
    bool grid, legend;
    int title_size, axis_size, legend_size;
    double width;
    ChartSeriesStyle primary;
};

// A panel edit on a million-row chart needs only its display settings for undo.
struct ChartPresentation {
    explicit ChartPresentation(const ChartModel& m)
        : look(m), title(m.title), subtitle(m.subtitle), x_title(m.x_axis_title),
          y_title(m.y_axis_title), x_min(m.x_min), x_max(m.x_max),
          y_min(m.y_min), y_max(m.y_max), center(m.center_style),
          lower(m.lower_style), upper(m.upper_style), value_visible(m.value_style.visible),
          zoom(m.view.zoom_factor), pan(m.view.pan_offset), pan_reference(m.view.pan_reference_size)
    {
        series.reserve(m.series.size());
        for (const auto& s : m.series) {
            series.push_back({s.style, s.line_width, s.show_points});
        }
    }

    void apply(ChartModel& m) const
    {
        look.apply(m);
        m.title = title;
        m.subtitle = subtitle;
        m.x_axis_title = x_title;
        m.y_axis_title = y_title;
        m.x_min = x_min;
        m.x_max = x_max;
        m.y_min = y_min;
        m.y_max = y_max;
        m.center_style = center;
        m.lower_style = lower;
        m.upper_style = upper;
        m.value_style.visible = value_visible;
        m.view.zoom_factor = zoom;
        m.view.pan_offset = pan;
        m.view.pan_reference_size = pan_reference;
        for (std::size_t i = 0; i < series.size() && i < m.series.size(); ++i) {
            m.series[i].style = series[i].style;
            m.series[i].line_width = series[i].width;
            m.series[i].show_points = series[i].points;
        }
    }

    struct SeriesFormat {
        ChartSeriesStyle style;
        double width;
        bool points;
    };
    ChartAppearance look;
    QString title, subtitle, x_title, y_title;
    std::optional<double> x_min, x_max, y_min, y_max;
    ChartReferenceStyle center, lower, upper;
    bool value_visible;
    double zoom;
    QPointF pan;
    QSizeF pan_reference;
    std::vector<SeriesFormat> series;
};
