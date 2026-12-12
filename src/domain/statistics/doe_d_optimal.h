#pragma once

#include "domain/quality_types.h"
#include "domain/statistics/doe_factorial.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct DoeDOptimalOptions {
    std::vector<DoeFactor> factors;
    std::vector<double> low_levels;
    std::vector<double> high_levels;
    std::size_t run_count = 0;
    bool include_interactions = false;
    std::size_t random_starts = 10;
    bool randomize = true;
    std::uint64_t random_seed = 1;
};

struct DoeDOptimalRun {
    std::size_t candidate_index = 0;
    std::size_t standard_order = 0;
    std::size_t run_order = 0;
    std::vector<int> coded_levels;
    std::vector<double> actual_levels;
};

struct DoeDOptimalResult {
    std::vector<DoeFactor> factors;
    std::vector<DoeDOptimalRun> runs;
    std::size_t factor_count = 0;
    std::size_t candidate_count = 0;
    std::size_t run_count = 0;
    std::size_t model_term_count = 0;
    bool include_interactions = false;
    double log_det = 0.0;
    std::size_t exchange_iterations = 0;
    std::size_t random_starts_used = 0;
    bool randomized = false;
    std::uint64_t random_seed = 0;
    std::string algorithm_id = "doe_d_optimal_fedorov";
    std::string evidence_type = "formula_reference";
    std::vector<DiagnosticMessage> diagnostics;
};

DoeDOptimalResult generate_d_optimal_design(const DoeDOptimalOptions& options);

}  // namespace datalab::domain::statistics
