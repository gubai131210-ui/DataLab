#pragma once

#include "domain/statistics/hypothesis_tests.h"

namespace datalab::domain::statistics {

struct WelchGroup {
    AnovaGroupSummary summary;
    double weight_fraction = 0.0;
    double standard_error = 0.0;
    double lower = 0.0;
    double upper = 0.0;
};

struct GamesHowellPair {
    std::size_t first = 0;
    std::size_t second = 0;
    double difference = 0.0;
    double standard_error = 0.0;
    double df = 0.0;
    double q = 0.0;
    double adjusted_p = 0.0;
    double lower = 0.0;
    double upper = 0.0;
    bool significant = false;
};

struct WelchAnovaResult {
    std::vector<WelchGroup> groups;
    std::vector<GamesHowellPair> pairs;
    double numerator_df = 0.0;
    double denominator_df = 0.0;
    double f_statistic = 0.0;
    std::optional<double> p_value;
    QualityEvidence evidence;
    std::vector<DiagnosticMessage> diagnostics;
};

// Independent groups. No fallback to a pooled estimate for a degenerate group.
WelchAnovaResult welch_anova(
    const std::vector<std::vector<double>>& groups,
    const std::vector<std::string>& labels = {},
    double confidence = 0.95,
    bool compare_pairs = true);

}  // namespace datalab::domain::statistics
