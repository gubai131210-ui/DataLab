#include "domain/statistics/accelerated_life.h"

#include "domain/statistics/likelihood_newton.h"
#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <vector>

namespace datalab::domain::statistics {
namespace {

double arrhenius_transform(double celsius)
{
    return 11604.83 / (celsius + 273.15);
}

double two_sided_normal_p(double z)
{
    return std::erfc(std::abs(z) / std::sqrt(2.0));
}

// In (a, b, shape) coordinates log cumulative hazard is linear:
// z = a + b * centered_stress + shape * centered_log_time.
// Each failure adds log(shape) - log(time) + z, each row subtracts exp(z).
double weibull_likelihood(const likelihood::Vector& v, const std::vector<double>& log_times,
    const std::vector<bool>& events, const std::vector<double>& stress,
    double time_origin, double stress_origin, likelihood::Derivatives* d)
{
    const double shape = v[2];
    if (!(shape > 0.0)) {
        return likelihood::invalid;
    }
    double ll = 0.0;
    for (std::size_t i = 0; i < log_times.size(); ++i) {
        const std::array<double, 3> x{1.0, stress[i] - stress_origin, log_times[i] - time_origin};
        const double z = v[0] + v[1] * x[1] + shape * x[2];
        const double hazard = std::exp(z);
        ll -= hazard;
        if (events[i]) {
            ll += std::log(shape) - log_times[i] + z;
        }
        if (d) {
            const double residual = (events[i] ? 1.0 : 0.0) - hazard;
            for (std::size_t j = 0; j < x.size(); ++j) {
                d->score[j] += residual * x[j];
                for (std::size_t l = 0; l <= j; ++l) {
                    d->information[j][l] += hazard * x[j] * x[l];
                }
            }
            if (events[i]) {
                d->score[2] += 1.0 / shape;
                d->information[2][2] += 1.0 / (shape * shape);
            }
        }
    }
    return ll;
}

void append_percentile_triplet(
    std::vector<AcceleratedLifePercentile>& target,
    double intercept,
    double slope,
    double shape,
    double stress_celsius)
{
    for (const double percentile : {10.0, 50.0, 90.0}) {
        AcceleratedLifePercentile row;
        row.stress_celsius = stress_celsius;
        row.percentile = percentile;
        row.life = accelerated_life_percentile_at_stress(
            intercept, slope, shape, stress_celsius, percentile);
        target.push_back(row);
    }
}

void build_life_stress_curve(
    std::vector<LifeStressCurvePoint>& curve,
    double intercept,
    double slope,
    double shape,
    double min_stress,
    double max_stress)
{
    curve.clear();
    if (!(min_stress < max_stress) || !(shape > 0.0)) {
        return;
    }
    constexpr std::size_t point_count = 25;
    for (const double percentile : {10.0, 50.0, 90.0}) {
        for (std::size_t index = 0; index < point_count; ++index) {
            const double fraction = static_cast<double>(index)
                / static_cast<double>(point_count - 1);
            const double stress = min_stress + fraction * (max_stress - min_stress);
            LifeStressCurvePoint point;
            point.stress_celsius = stress;
            point.percentile = percentile;
            point.life = accelerated_life_percentile_at_stress(
                intercept, slope, shape, stress, percentile);
            curve.push_back(point);
        }
    }
}

AcceleratedLifeCoefficient make_coefficient(
    const std::string& term,
    double estimate,
    double standard_error,
    double confidence_level)
{
    AcceleratedLifeCoefficient coefficient;
    coefficient.term = term;
    coefficient.estimate = estimate;
    coefficient.standard_error = standard_error;
    if (standard_error > 0.0) {
        coefficient.z_statistic = estimate / standard_error;
        coefficient.p_value = two_sided_normal_p(coefficient.z_statistic);
    }
    const double z_crit = -standard_normal_quantile((1.0 - confidence_level) / 2.0);
    coefficient.confidence_lower = estimate - z_crit * standard_error;
    coefficient.confidence_upper = estimate + z_crit * standard_error;
    return coefficient;
}

}  // namespace
double accelerated_life_percentile_at_stress(
    double intercept,
    double slope,
    double shape,
    double stress_celsius,
    double percentile)
{
    if (!(shape > 0.0) || !std::isfinite(shape) || !std::isfinite(stress_celsius)
        || stress_celsius <= -273.15 || !(percentile > 0.0 && percentile < 100.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double log_scale = intercept + slope * arrhenius_transform(stress_celsius);
    return std::exp(log_scale + std::log(-std::log1p(-percentile / 100.0)) / shape);
}

AcceleratedLifeResult fit_accelerated_life_weibull_arrhenius(
    const std::vector<double>& times,
    const std::vector<bool>& events,
    const std::vector<double>& stress_celsius,
    const std::vector<std::size_t>& source_rows,
    double confidence_level,
    double use_stress_celsius)
{
    (void)source_rows;
    AcceleratedLifeResult result;
    result.transform = "arrhenius";
    result.distribution = "weibull";
    result.use_stress_celsius = use_stress_celsius;
    if (times.size() < 6 || times.size() != events.size()
        || times.size() != stress_celsius.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "alt_invalid",
            "加速寿命需要 ≥6 行且寿命/事件/应力列对齐。"});
        return result;
    }
    if (!std::isfinite(use_stress_celsius) || use_stress_celsius <= -273.15
        || !(confidence_level > 0.0 && confidence_level < 1.0)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "alt_settings",
            "使用温度须高于绝对零度，置信水平须在 0 与 1 之间。"});
        return result;
    }
    std::vector<double> log_times;
    std::vector<bool> aligned_events;
    std::vector<double> stress;
    std::set<double> stress_levels;
    double min_stress = std::numeric_limits<double>::infinity();
    double max_stress = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (!(times[i] > 0.0) || !std::isfinite(times[i])
            || !std::isfinite(stress_celsius[i]) || stress_celsius[i] <= -273.15) {
            continue;
        }
        log_times.push_back(std::log(times[i]));
        aligned_events.push_back(events[i]);
        const double x = arrhenius_transform(stress_celsius[i]);
        stress.push_back(x);
        stress_levels.insert(stress_celsius[i]);
        min_stress = std::min(min_stress, stress_celsius[i]);
        max_stress = std::max(max_stress, stress_celsius[i]);
    }
    result.observation_count = log_times.size();
    result.stress_level_count = stress_levels.size();
    if (result.observation_count < times.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "alt_invalid_rows",
            "已排除寿命无效或温度无效的观测。"});
    }
    if (result.observation_count < 6 || result.stress_level_count < 2) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "alt_levels",
            "ALT 需要 ≥6 有效观测与 ≥2 应力水平。"});
        return result;
    }
    for (bool event : aligned_events) {
        if (event) {
            ++result.failure_count;
        } else {
            ++result.censored_count;
        }
    }
    if (result.failure_count < 3) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "alt_failures",
            "ALT Weibull 至少需要 3 个失效观测。"});
        return result;
    }
    const double time_origin = *std::max_element(log_times.begin(), log_times.end());
    const double stress_origin = (arrhenius_transform(min_stress)
                                  + arrhenius_transform(max_stress)) * 0.5;
    double exposure = 0.0;
    for (double t : log_times) {
        exposure += std::exp(t - time_origin);
    }
    likelihood::Vector v{std::log(static_cast<double>(result.failure_count) / exposure), 0.0, 1.0};
    likelihood::Fit fit;
    result.converged = likelihood::maximize(v, fit, 100, 1.0e-7,
        [&](const likelihood::Vector& params, likelihood::Derivatives* d) {
            return weibull_likelihood(params, log_times, aligned_events, stress,
                                      time_origin, stress_origin, d);
        });
    if (!result.converged) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "alt_no_converge",
            "加速寿命拟合未收敛，请检查各温度下的失效数和寿命变异。"});
        return result;
    }

    const double shape = v[2];
    result.log_likelihood = fit.log_likelihood;
    result.shape = shape;
    result.log_shape = std::log(shape);
    result.slope = -v[1] / shape;
    result.intercept = time_origin - v[0] / shape - result.slope * stress_origin;
    result.shape_se = fit.standard_error({0.0, 0.0, 1.0});
    const double intercept_se = fit.standard_error({
        -1.0 / shape, stress_origin / shape, (time_origin - result.intercept) / shape});
    const double slope_se = fit.standard_error({0.0, -1.0 / shape, -result.slope / shape});
    result.coefficients.push_back(make_coefficient(
        "Intercept", result.intercept, intercept_se, confidence_level));
    result.coefficients.push_back(make_coefficient(
        "Stress", result.slope, slope_se, confidence_level));
    append_percentile_triplet(
        result.percentiles_at_use_stress,
        result.intercept, result.slope, result.shape, use_stress_celsius);
    if (std::any_of(result.percentiles_at_use_stress.begin(),
                    result.percentiles_at_use_stress.end(), [](const auto& row) {
                        return !std::isfinite(row.life) || row.life <= 0.0;
                    })) {
        result.percentiles_at_use_stress.clear();
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "alt_extrapolation",
            "使用温度的外推寿命超出数值范围，已省略该温度的百分位。"});
    } else {
        result.b10_at_use_stress = result.percentiles_at_use_stress[0].life;
        result.b50_at_use_stress = result.percentiles_at_use_stress[1].life;
        result.b90_at_use_stress = result.percentiles_at_use_stress[2].life;
    }
    for (const double level : stress_levels) {
        append_percentile_triplet(
            result.percentiles_at_stress_levels,
            result.intercept, result.slope, result.shape, level);
    }
    build_life_stress_curve(
        result.life_stress_curve,
        result.intercept, result.slope, result.shape, min_stress, max_stress);
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "alt_newton_mle",
        "Weibull+Arrhenius 右删失数据采用 Newton-Raphson MLE 估计。"});
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "alt_observed_information",
        "回归系数与形状参数标准误来自 MLE 处观测信息矩阵。"});
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "alt_scope",
        "Weibull+Arrhenius 窄化 ALT；非 Minitab golden；参数仅供调查。"});
    return result;
}

}  // namespace datalab::domain::statistics
