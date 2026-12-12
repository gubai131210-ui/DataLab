#include "domain/statistics/trend_analysis.h"

#include "domain/statistics/normal_distribution.h"
#include "domain/statistics/regression.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <numeric>
#include <vector>

namespace datalab::domain::statistics {
namespace {

constexpr double kEpsilon = 1.0e-12;

void add_diagnostic(
    TrendAnalysisResult& result,
    DiagnosticMessage::Severity severity,
    const char* code,
    const char* message)
{
    result.diagnostics.push_back({severity, code, message});
}

double mann_kendall_s(const std::vector<double>& values)
{
    const std::size_t count = values.size();
    double statistic = 0.0;
    for (std::size_t first = 0; first < count; ++first) {
        for (std::size_t second = first + 1; second < count; ++second) {
            if (values[second] > values[first]) {
                statistic += 1.0;
            } else if (values[second] < values[first]) {
                statistic -= 1.0;
            }
        }
    }
    return statistic;
}

double mann_kendall_variance(const std::vector<double>& values)
{
    const double count = static_cast<double>(values.size());
    if (count < 3.0) {
        return 0.0;
    }
    std::vector<double> sorted = values;
    std::sort(sorted.begin(), sorted.end());
    double tie_correction = 0.0;
    std::size_t i = 0;
    while (i < sorted.size()) {
        std::size_t j = i + 1;
        while (j < sorted.size()
               && std::abs(sorted[j] - sorted[i])
                   <= kEpsilon * std::max({1.0, std::abs(sorted[i]), std::abs(sorted[j])})) {
            ++j;
        }
        const double tie_size = static_cast<double>(j - i);
        if (tie_size > 1.0) {
            tie_correction += tie_size * (tie_size - 1.0) * (2.0 * tie_size + 5.0);
        }
        i = j;
    }
    return (count * (count - 1.0) * (2.0 * count + 5.0) - tie_correction) / 18.0;
}

std::optional<double> mann_kendall_normal_p(double statistic, double variance)
{
    if (!(variance > kEpsilon)) {
        return std::nullopt;
    }
    const double standard_error = std::sqrt(variance);
    double z = 0.0;
    if (statistic > 0.0) {
        z = (statistic - 1.0) / standard_error;
    } else if (statistic < 0.0) {
        z = (statistic + 1.0) / standard_error;
    }
    return 2.0 * (standard_normal_upper_tail(std::abs(z)));
}

}  // namespace

TrendAnalysisResult analyze_trend(
    const TrendAnalysisInput& input,
    const TrendAnalysisOptions& options)
{
    TrendAnalysisResult result;
    result.mann_kendall_requested = options.include_mann_kendall;

    const std::size_t count = input.values.size();
    if (count < 3) {
        add_diagnostic(
            result,
            DiagnosticMessage::Severity::error,
            "insufficient_observations",
            "趋势分析至少需要 3 个有效观测。");
        return result;
    }
    if (!input.time.empty() && input.time.size() != count) {
        add_diagnostic(
            result,
            DiagnosticMessage::Severity::error,
            "invalid_time_alignment",
            "时间列与数值列必须等长。");
        return result;
    }
    for (std::size_t index = 0; index < count; ++index) {
        if (!std::isfinite(input.values[index])) {
            add_diagnostic(
                result,
                DiagnosticMessage::Severity::error,
                "invalid_value",
                "数值列包含缺失或非有限值。");
            return result;
        }
        if (!input.time.empty() && !std::isfinite(input.time[index])) {
            add_diagnostic(
                result,
                DiagnosticMessage::Severity::error,
                "invalid_time",
                "时间列包含缺失或非有限值。");
            return result;
        }
    }

    result.n = count;
    result.values = input.values;
    result.time = input.time;
    result.used_sequential_time_index = result.time.empty();
    if (result.used_sequential_time_index) {
        result.time.reserve(count);
        for (std::size_t index = 0; index < count; ++index) {
            result.time.push_back(static_cast<double>(index + 1));
        }
    } else {
        for (std::size_t index = 1; index < count; ++index) {
            if (result.time[index] <= result.time[index - 1]) {
                add_diagnostic(
                    result,
                    DiagnosticMessage::Severity::error,
                    "invalid_time_order",
                    "时间必须严格递增。");
                return result;
            }
        }
    }

    std::vector<std::vector<double>> predictors(count);
    for (std::size_t index = 0; index < count; ++index) {
        predictors[index] = {result.time[index]};
    }
    const auto regression = fit_linear_regression(
        result.values,
        predictors,
        {"Time"},
        options.confidence_level);
    if (!regression.diagnostics.empty()
        && std::any_of(
            regression.diagnostics.begin(),
            regression.diagnostics.end(),
            [](const DiagnosticMessage& message) {
                return message.severity == DiagnosticMessage::Severity::error;
            })) {
        result.diagnostics.insert(
            result.diagnostics.end(),
            regression.diagnostics.begin(),
            regression.diagnostics.end());
        return result;
    }
    if (regression.coefficients.size() < 2) {
        add_diagnostic(
            result,
            DiagnosticMessage::Severity::error,
            "trend_regression_failed",
            "线性趋势回归未能估计截距与斜率。");
        return result;
    }

    result.intercept = regression.coefficients[0].coefficient;
    result.slope = regression.coefficients[1].coefficient;
    result.slope_standard_error = regression.coefficients[1].standard_error;
    result.slope_t_statistic = regression.coefficients[1].t_statistic;
    result.slope_p_value = regression.coefficients[1].p_value;
    result.r_squared = regression.r_squared;
    result.fitted.reserve(regression.observations.size());
    result.residuals.reserve(regression.observations.size());
    for (const auto& observation : regression.observations) {
        result.fitted.push_back(observation.fitted);
        result.residuals.push_back(observation.residual);
    }

    if (options.include_mann_kendall) {
        if (count < 8) {
            add_diagnostic(
                result,
                DiagnosticMessage::Severity::warning,
                "mann_kendall_small_n",
                "Mann-Kendall 正态近似在 n<8 时仅作参考。");
        }
        const double statistic = mann_kendall_s(result.values);
        const double variance = mann_kendall_variance(result.values);
        result.mann_kendall_s = statistic;
        result.mann_kendall_p_value = mann_kendall_normal_p(statistic, variance);
        if (result.mann_kendall_p_value.has_value() && variance > kEpsilon) {
            const double standard_error = std::sqrt(variance);
            if (statistic > 0.0) {
                result.mann_kendall_z = (statistic - 1.0) / standard_error;
            } else if (statistic < 0.0) {
                result.mann_kendall_z = (statistic + 1.0) / standard_error;
            } else {
                result.mann_kendall_z = 0.0;
            }
        } else {
            add_diagnostic(
                result,
                DiagnosticMessage::Severity::warning,
                "mann_kendall_variance_zero",
                "Mann-Kendall 方差为零，未输出正态近似 P。");
        }
        result.algorithm_id = "trend_analysis_linear_ols_mann_kendall";
    }

    return result;
}

}  // namespace datalab::domain::statistics
