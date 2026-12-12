#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <vector>

namespace datalab::domain::statistics {

struct MsaType1Result {
    std::size_t count = 0;
    double mean = 0.0;
    double standard_deviation = 0.0;
    double bias = 0.0;
    double bias_standard_error = 0.0;
    double t_statistic = 0.0;
    double p_value = 1.0;
    double bias_ci_lower = 0.0;
    double bias_ci_upper = 0.0;
    double degrees_of_freedom = 0.0;
    double cg = 0.0;
    double cgk = 0.0;
    double percent_tolerance = 0.0;
    // When false (zero repeatability), t_statistic, p_value and the bias CI hold
    // placeholders only and must be reported as missing, never as T = 0 / P = 1.
    bool inference_available = false;
    // False when the tolerance is missing or the repeatability is zero; cg and cgk
    // are then placeholders and must be reported as missing.
    bool capability_available = false;
    // False when no positive tolerance was supplied; percent_tolerance is a placeholder.
    bool percent_tolerance_available = false;
    std::vector<RuleEvidence> rules;
    std::vector<DiagnosticMessage> diagnostics;
};

struct BiasLinearityLevel {
    double reference = 0.0;
    std::size_t valid_count = 0;
    double bias = 0.0;
    std::optional<double> percent_bias;
    std::optional<double> standard_error;
    std::optional<double> t_statistic;
    std::optional<double> p_value;
    std::vector<std::size_t> source_rows;
};

struct BiasLinearityBandPoint {
    double x = 0.0;
    double fitted = 0.0;
    double ci_lower = 0.0;
    double ci_upper = 0.0;
};

struct BiasLinearityResult {
    double intercept = 0.0;
    double slope = 0.0;
    double slope_standard_error = 0.0;
    double slope_ci_lower = 0.0;
    double slope_ci_upper = 0.0;
    double r_squared = 0.0;
    double bias_at_low = 0.0;
    double bias_at_high = 0.0;
    double reference_mean = 0.0;
    double sum_of_squares_x = 0.0;
    double mean_square_error = 0.0;
    double residual_degrees_of_freedom = 0.0;
    std::optional<double> residual_s;
    std::optional<double> intercept_standard_error;
    std::optional<double> intercept_p_value;
    double average_bias = 0.0;
    std::optional<double> average_bias_t;
    std::optional<double> average_bias_p;
    std::optional<double> linearity;
    std::optional<double> percent_linearity;
    std::optional<double> slope_p_value;
    std::optional<double> process_variation_used;
    std::vector<BiasLinearityLevel> levels;
    std::vector<std::size_t> observation_source_rows;
    std::vector<BiasLinearityBandPoint> mean_band;
    std::vector<RuleEvidence> rules;
    std::vector<DiagnosticMessage> diagnostics;
};

struct StabilityResult {
    double center = 0.0;
    double sigma = 0.0;
    double lower_control_limit = 0.0;
    double upper_control_limit = 0.0;
    std::vector<double> values;
    std::vector<std::size_t> out_of_control;
    std::vector<std::size_t> source_rows;
    std::vector<std::vector<int>> triggered_tests;
    std::vector<int> primary_test_by_point;
    std::string limit_source = "estimated_individuals";
    std::vector<RuleEvidence> rules;
    std::vector<DiagnosticMessage> diagnostics;
};

MsaType1Result msa_type1(const std::vector<double>& measurements,
                         double reference,
                         double tolerance = 0.0,
                         double confidence_level = 0.95);
BiasLinearityResult bias_linearity(const std::vector<double>& references,
                                   const std::vector<double>& measurements,
                                   double confidence_level = 0.95,
                                   const std::vector<std::size_t>& source_rows = {},
                                   std::optional<double> process_variation = std::nullopt);
StabilityResult gage_stability(const std::vector<double>& measurements);

}  // namespace datalab::domain::statistics
