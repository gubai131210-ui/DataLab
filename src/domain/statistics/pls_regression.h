#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct PlsComponentSummary {
    std::size_t component_count = 0;
    double r_squared = 0.0;
    // Empty unless leave-one-out cross-validation was actually run for this
    // component count; a training residual sum of squares is never substituted.
    // Single response: response units squared. Several responses: pooled on
    // the standardized scale.
    std::optional<double> press;
    std::optional<double> r_squared_pred;
    // Cumulative share of the standardized X sum of squares explained.
    double x_variance_explained = 0.0;
};

struct PlsCoefficient {
    std::string term;
    double coefficient = 0.0;
};

struct PlsRegressionOptions {
    std::size_t min_components = 1;
    std::size_t max_components = 0;  // 0 → min(10, p)
    bool use_cross_validation = true;
    double tolerance = 1.0e-8;
    std::size_t max_nipals_iterations = 500;
};

struct PlsRegressionResult {
    std::size_t observation_count = 0;
    std::size_t predictor_count = 0;
    std::size_t response_count = 1;
    std::size_t selected_component_count = 0;
    double r_squared = 0.0;
    std::optional<double> press;
    std::optional<double> r_squared_pred;
    std::vector<PlsComponentSummary> model_selection;
    std::vector<PlsCoefficient> coefficients;
    std::vector<std::string> predictor_labels;
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "pls_regression_nipals";
    std::vector<DiagnosticMessage> diagnostics;
};

PlsRegressionResult fit_pls_regression(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& predictor_labels,
    const PlsRegressionOptions& options = {},
    const std::vector<std::size_t>& source_rows = {});

PlsRegressionResult fit_pls_regression_multi(
    const std::vector<std::vector<double>>& responses,
    const std::vector<std::string>& response_labels,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& predictor_labels,
    const PlsRegressionOptions& options = {},
    const std::vector<std::size_t>& source_rows = {});

}  // namespace datalab::domain::statistics
