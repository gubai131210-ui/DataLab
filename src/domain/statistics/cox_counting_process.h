#pragma once

// Cox proportional hazards — counting process form (intervals, Efron, robust VC).
// algorithm_id=cox_counting_process — formula_reference; not vendor_oracle.

#include "domain/statistics/cox_regression.h"

#include "domain/quality_types.h"

#include <cstddef>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct CoxCountingProcessInterval {
    double start = 0.0;
    double end = 0.0;
    bool event = false;
    std::string case_id;
    std::vector<double> covariates;
    std::size_t source_row = 0;
};

struct CoxCountingProcessOptions {
    double confidence_level = 0.95;
    std::string ties_method = "efron";
    bool robust_variance = true;
    std::size_t max_iterations = 100;
    double tolerance = 1.0e-8;
    std::vector<std::string> covariate_labels;
};

struct CoxCountingProcessResult {
    std::size_t interval_count = 0;
    std::size_t subject_count = 0;
    std::size_t events = 0;
    std::size_t censored = 0;
    bool converged = false;
    bool robust_variance = true;
    double log_likelihood = 0.0;
    std::string ties_method = "efron";
    std::string evidence_type = "formula_reference";
    std::string algorithm_id = "cox_counting_process";
    std::vector<CoxRegressionCoefficient> coefficients;
    std::vector<std::size_t> source_rows;
    std::vector<DiagnosticMessage> diagnostics;
};

CoxCountingProcessResult fit_cox_counting_process(
    const std::vector<CoxCountingProcessInterval>& intervals,
    const CoxCountingProcessOptions& options = {});

}  // namespace datalab::domain::statistics
