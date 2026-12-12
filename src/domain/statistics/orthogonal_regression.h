#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct OrthogonalRegressionOptions {
    bool fit_intercept = true;
    double confidence_level = 0.95;
};

struct OrthogonalRegressionResult {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    bool fit_intercept = true;
    std::optional<double> slope;
    std::optional<double> intercept;
    std::optional<double> slope_standard_error;
    std::optional<double> slope_ci_lower;
    std::optional<double> slope_ci_upper;
    double s_xx = 0.0;
    double s_yy = 0.0;
    double s_xy = 0.0;
    double confidence_level = 0.95;
    std::string algorithm_id = "orthogonal_regression_mle_equal_variance";
    std::string evidence_type = "formula_reference";
    std::vector<DiagnosticMessage> diagnostics;
};

OrthogonalRegressionResult fit_orthogonal_regression(
    const std::vector<double>& x,
    const std::vector<double>& y,
    const OrthogonalRegressionOptions& options = {});

}  // namespace datalab::domain::statistics
