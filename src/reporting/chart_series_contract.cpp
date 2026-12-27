#include "reporting/chart_series_contract.h"

namespace datalab::reporting {
namespace {

bool same_coordinate(double first, double second)
{
    return first == second || (std::isnan(first) && std::isnan(second));
}

} // namespace

bool chart_has_fixed_upper_limit(const ChartModel& model)
{
    const auto n = model.values.size();
    if (model.kind != ChartKind::Control || !n || model.upper.size() != n
        || !model.center.empty() || !model.lower.empty() || model.x_values.size() != n
        || model.source_rows.size() != n || !model.special_cause_points.empty()
        || !std::isfinite(model.upper[0])) return false;
    for (std::size_t i = 0; i < n; ++i) {
        if (!std::isfinite(model.values[i]) || model.upper[i] != model.upper[0]
            || model.x_values[i] != static_cast<double>(model.source_rows[i]) + 1.0
            || (i && model.x_values[i] <= model.x_values[i - 1])) return false;
    }
    return true;
}

bool worksheet_series(const ChartModel& model)
{
    return model.kind == ChartKind::TimeSeries && !model.values.empty()
        && !model.series.empty() && model.series.front().role == ChartSeriesRole::Fitted
        && model.values.size() == model.source_rows.size()
        && model.values.size() == model.x_values.size()
        && std::equal(model.x_values.begin(), model.x_values.end(), model.source_rows.begin(),
                      [](double x, std::size_t row) { return x == static_cast<double>(row) + 1; });
}

bool chart_primary_mirrors_series(const ChartModel& model)
{
    if (model.kind != ChartKind::TimeSeries || model.values.empty() || model.series.empty()) {
        return false;
    }
    std::size_t count = 0;
    for (const ChartSeries& series : model.series) {
        if (!series.values.empty() && series.role != ChartSeriesRole::Generic
            && series.role != ChartSeriesRole::Actual) return false;
        if (series.values.size() > model.values.size() - count) return false;
        count += series.values.size();
    }
    if (count != model.values.size()) return false;
    std::size_t offset = 0;
    for (const ChartSeries& series : model.series) {
        for (std::size_t index = 0; index < series.values.size(); ++index) {
            const double primary_x = offset + index < model.x_values.size()
                ? model.x_values[offset + index] : static_cast<double>(offset + index);
            const double series_x = index < series.x_values.size()
                ? series.x_values[index] : static_cast<double>(index);
            if (!same_coordinate(model.values[offset + index], series.values[index])
                || !same_coordinate(primary_x, series_x)) return false;
        }
        offset += series.values.size();
    }
    return true;
}

} // namespace datalab::reporting
