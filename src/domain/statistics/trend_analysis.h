#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct TrendAnalysisInput {
    std::vector<double> time;
    std::vector<double> values;
};

struct TrendAnalysisOptions {
    bool include_mann_kendall = false;
    double confidence_level = 0.95;
};

struct TrendAnalysisResult {
    std::size_t n = 0;
    std::string algorithm_id = "trend_analysis_linear_ols";
    bool used_sequential_time_index = false;
    bool mann_kendall_requested = false;
    std::optional<double> intercept;
    std::optional<double> slope;
    std::optional<double> slope_standard_error;
    std::optional<double> slope_t_statistic;
    std::optional<double> slope_p_value;
    std::optional<double> r_squared;
    std::optional<double> mann_kendall_s;
    std::optional<double> mann_kendall_z;
    std::optional<double> mann_kendall_p_value;
    std::vector<double> time;
    std::vector<double> values;
    std::vector<double> fitted;
    std::vector<double> residuals;
    std::vector<DiagnosticMessage> diagnostics;
};

// Linear OLS trend Y_t = beta0 + beta1 * t + epsilon on time index (or supplied time).
// Optional Mann-Kendall S statistic with normal-approximation P on ordered values.
TrendAnalysisResult analyze_trend(
    const TrendAnalysisInput& input,
    const TrendAnalysisOptions& options = {});

}  // namespace datalab::domain::statistics
