#pragma once

#include "domain/quality_types.h"

namespace datalab::domain::statistics {

struct RegularizedModel {
    RegressionCenter response_center;
    std::vector<RegressionCenter> feature_centers;
    double intercept = 0;
    std::vector<double> coefficients;
    std::vector<double> standardized;  // response units per training SD
    std::vector<double> scales;
    std::size_t iterations = 0;
    double kkt_error = 0;
};

struct RegressionValidationScore {
    std::size_t count = 0;
    double rmse = 0;
    double mae = 0;
    std::optional<double> r_squared;
};

struct RegularizedChoice {
    std::string method;
    double penalty = 0;
    double l1_ratio = 0;
    double inner_rmse = 0;
    std::size_t inner_folds = 0;
};

struct RegularizedComparison {
    RegularizedChoice full_data_choice;
    RegressionValidationScore held_out;
};

struct RegularizedRegressionResult {
    RegularizedChoice chosen;
    std::vector<RegularizedChoice> fold_choices;
    std::vector<RegularizedComparison> comparison;
    std::string error;
    RegularizedModel model;  // refit on all rows after validation
    std::vector<std::size_t> fold;  // zero based, aligned to the input
    std::vector<double> predictions;  // held out exactly once per row
    std::vector<double> residuals;  // evaluated before restoring the response origin
    std::vector<RegressionValidationScore> validation;
    RegressionValidationScore pooled;
    RegressionValidationScore training;
    double l1_ratio = 0;
};

// X is row-major. Batches are empty for shuffled folds or one group key per row.
// Minimize SSE/(2n) + penalty * (r ||b||_1 + (1-r) ||b||²/2) on training-scaled X.
RegularizedRegressionResult regularized_regression(
    const std::vector<std::vector<double>>& x, const std::vector<double>& y,
    const std::vector<std::size_t>& batches, const RegularizedRegressionConfiguration& options);

}  // namespace datalab::domain::statistics
