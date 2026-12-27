#include "domain/statistics/historical_t2.h"

#include "domain/statistics/multivariate_control.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace datalab::domain::statistics {
namespace {

using Vector = std::vector<long double>;
using Matrix = std::vector<Vector>;

bool complete(const ObservationMatrix& rows, std::size_t p)
{
    return std::all_of(rows.begin(), rows.end(), [p](const auto& row) {
        return row.size() == p && std::all_of(row.begin(), row.end(),
            [](double x) { return std::isfinite(x); });
    });
}

long double centered(const T2Baseline& model, std::size_t j, double value)
{
    return (static_cast<long double>(value) - model.means[j]) - model.mean_corrections[j];
}

bool valid_dimensions(const T2Baseline& model)
{
    const auto p = model.means.size();
    if (p < 2 || p > max_baseline_variables || model.count <= p
        || model.count > max_baseline_rows || model.mean_corrections.size() != p
        || model.scales.size() != p || model.correlation.size() != p
        || !complete(model.correlation, p)) return false;
    for (std::size_t i = 0; i < p; ++i) {
        const double tol = std::numeric_limits<double>::epsilon() * std::abs(model.means[i]);
        if (!std::isfinite(model.means[i]) || !std::isfinite(model.mean_corrections[i])
            || std::abs(model.mean_corrections[i]) > tol
            || !std::isnormal(model.scales[i]) || model.scales[i] <= 0
            || model.correlation[i][i] != 1.0) return false;
    }
    return true;
}

constexpr long double minimum_conditional_variance = 1e-10L;

bool identifiable(const Matrix& lower)
{
    // A pivot tests only preceding columns. 1 / (R^-1)[j,j] tests variable
    // j given ALL other variables and does not depend on their input order.
    Vector column(lower.size());
    for (std::size_t j = 0; j < lower.size(); ++j) {
        long double precision = 0;
        for (std::size_t i = j; i < lower.size(); ++i) {
            long double value = i == j ? 1 : 0;
            for (std::size_t k = j; k < i; ++k) value -= lower[i][k] * column[k];
            column[i] = value / lower[i][i];
            precision += column[i] * column[i];
            if (!(precision < 1 / minimum_conditional_variance)) return false;
        }
    }
    return true;
}

std::string factor(const T2Baseline& model, Matrix& lower)
{
    if (!valid_dimensions(model)) return "baseline_invalid";
    const auto p = model.means.size();
    lower.assign(p, Vector(p));
    for (std::size_t i = 0; i < p; ++i) {
        for (std::size_t j = 0; j <= i; ++j) {
            long double entry = model.correlation[i][j];
            if (entry != model.correlation[j][i] || std::abs(entry) > 1)
                return "baseline_invalid";
            for (std::size_t k = 0; k < j; ++k) entry -= lower[i][k] * lower[j][k];
            // Check a dimensionless conditional variance, independent of units.
            if (i == j && entry <= minimum_conditional_variance) return "baseline_singular";
            lower[i][j] = i == j ? std::sqrt(entry) : entry / lower[j][j];
        }
    }
    return identifiable(lower) ? "" : "baseline_singular";
}

bool estimate_location_scale(T2Baseline& model, const ObservationMatrix& rows)
{
    const auto p = rows.front().size();
    model.count = rows.size();
    for (std::size_t j = 0; j < p; ++j) {
        const long double origin = rows.front()[j];
        long double total = 0, compensation = 0;
        for (const auto& row : rows) {
            const long double increment = (row[j] - origin) - compensation;
            const long double updated = total + increment;
            compensation = (updated - total) - increment;
            total = updated;
        }
        // TwoSum retains the bits lost even by a long-double addition. A
        // spurious residual can otherwise hide exact collinearity near 2^52.
        const long double offset = total / rows.size();
        const long double mean = origin + offset;
        const long double shifted = mean - origin;
        const long double low = (origin - (mean - shifted)) + (offset - shifted);
        const auto rounded = static_cast<double>(mean);
        model.means.push_back(rounded);
        model.mean_corrections.push_back(static_cast<double>((mean - rounded) + low));
        long double norm = 0;
        for (const auto& row : rows) norm = std::hypot(norm, centered(model, j, row[j]));
        const auto sigma = static_cast<double>(norm / std::sqrt(rows.size() - 1.0L));
        if (!std::isfinite(rounded) || !std::isnormal(sigma) || sigma <= 0.0) return false;
        model.scales.push_back(sigma);
    }
    return true;
}

void estimate_correlation(T2Baseline& model, const ObservationMatrix& history)
{
    const auto p = model.means.size();
    Matrix gram(p, Vector(p));
    Vector z(p);
    for (const auto& row : history) {
        for (std::size_t j = 0; j < p; ++j) {
            z[j] = centered(model, j, row[j]) / model.scales[j];
            for (std::size_t k = 0; k < j; ++k) gram[j][k] += z[j] * z[k];
        }
    }
    model.correlation.assign(p, std::vector<double>(p, 1.0));
    for (std::size_t j = 0; j < p; ++j) {
        for (std::size_t k = 0; k < j; ++k) {
            const auto r = static_cast<double>(gram[j][k] / (model.count - 1));
            model.correlation[j][k] = model.correlation[k][j] = std::clamp(r, -1.0, 1.0);
        }
    }
}

double squared_distance(const T2Baseline& model, const Matrix& lower,
                        const std::vector<double>& row, Vector& work)
{
    long double sum = 0;
    for (std::size_t i = 0; i < row.size(); ++i) {
        long double value = centered(model, i, row[i]) / model.scales[i];
        for (std::size_t k = 0; k < i; ++k) value -= lower[i][k] * work[k];
        work[i] = value / lower[i][i];
        sum += work[i] * work[i];
    }
    return static_cast<double>(sum);
}

std::vector<double> contributions(const T2Baseline& model, const Matrix& lower,
                                  const std::vector<double>& row, Vector& work)
{
    // Solve L L' w = z once at the peak. z_i w_i sum to T²; a negative
    // component reflects correlation and is not an independent alarm.
    squared_distance(model, lower, row, work);
    std::vector<double> terms(row.size());
    for (std::size_t i = row.size(); i-- > 0;) {
        for (std::size_t k = i + 1; k < row.size(); ++k) work[i] -= lower[k][i] * work[k];
        work[i] /= lower[i][i];
        const auto z = centered(model, i, row[i]) / model.scales[i];
        terms[i] = static_cast<double>(z * work[i]);
        if (!std::isfinite(terms[i])) return {};
    }
    return terms;
}

}  // namespace

std::string validate_t2_baseline(const T2Baseline& model)
{
    Matrix lower;
    return factor(model, lower);
}

BaselineFit fit_t2_baseline(const ObservationMatrix& history)
{
    if (history.empty()) return {{}, "baseline_count"};
    const auto p = history.front().size();
    if (p < 2 || p > max_baseline_variables) return {{}, "baseline_dimensions"};
    if (history.size() <= p || history.size() > max_baseline_rows) return {{}, "baseline_count"};
    if (!complete(history, p)) return {{}, "baseline_data"};
    T2Baseline model;
    if (!estimate_location_scale(model, history)) return {{}, "baseline_variation"};
    estimate_correlation(model, history);
    const auto error = validate_t2_baseline(model);
    if (!error.empty()) return {{}, error};
    return {std::move(model), {}};
}

HistoricalT2Result monitor_t2(const T2Baseline& model, const ObservationMatrix& current,
                              double alpha)
{
    Matrix lower;
    const auto error = factor(model, lower);
    if (!error.empty()) return {{}, 0, 0, error, {}};
    const auto p = model.means.size();
    if (!(alpha >= 1e-6 && alpha <= 0.5)) return {{}, 0, 0, "baseline_alpha", {}};
    if (current.empty() || !complete(current, p)) return {{}, 0, 0, "monitor_data", {}};

    HistoricalT2Result result;
    result.upper_limit = hotelling_prediction_limit(model.count, p, alpha);
    if (!std::isfinite(result.upper_limit) || !(result.upper_limit > 0))
        return {{}, 0, 0, "monitor_range", {}};
    Vector work(p);
    result.scores.reserve(current.size());
    for (const auto& row : current) {
        auto score = squared_distance(model, lower, row, work);
        if (!std::isfinite(score)) return {{}, 0, 0, "monitor_range", {}};
        // Canonicalize numerical equality before the plot, table and alarm
        // count use the same strict comparison. Never compare printed digits.
        if (std::abs(score - result.upper_limit) <=
            16 * std::numeric_limits<double>::epsilon() * result.upper_limit)
            score = result.upper_limit;
        result.scores.push_back(score);
        if (score > result.upper_limit) ++result.alarms;
    }
    const auto peak = std::max_element(result.scores.begin(), result.scores.end());
    result.peak_contributions = contributions(model, lower, current[peak - result.scores.begin()], work);
    if (result.peak_contributions.empty()) return {{}, 0, 0, "monitor_range", {}};
    return result;
}

}  // namespace datalab::domain::statistics
