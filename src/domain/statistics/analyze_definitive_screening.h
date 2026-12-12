#pragma once

#include "domain/statistics/stepwise_regression.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct AnalyzeDefinitiveScreeningOptions {
    bool strong_heredity = true;
    std::string stage1_criterion = "aicc";  // forward_aicc
    std::string stage2_criterion = "aicc";
};

struct SecondOrderTermResult {
    std::string term;
    double coefficient = 0.0;
    std::optional<double> p_value;
    bool active = false;
};

struct AnalyzeDefinitiveScreeningResult {
    std::size_t observation_count = 0;
    std::size_t factor_count = 0;
    std::vector<double> yme;
    std::vector<double> y2nd;
    StepwiseRegressionResult stage1_main_effects;
    std::vector<std::string> active_main_effects;
    std::vector<SecondOrderTermResult> second_order_terms;
    std::vector<DiagnosticMessage> diagnostics;
    std::string algorithm_id = "analyze_definitive_screening_yme_y2nd";
    std::string evidence_type = "formula_reference";
};

AnalyzeDefinitiveScreeningResult fit_analyze_definitive_screening(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& factors,
    const std::vector<std::string>& factor_labels,
    const AnalyzeDefinitiveScreeningOptions& options = {});

}  // namespace datalab::domain::statistics
