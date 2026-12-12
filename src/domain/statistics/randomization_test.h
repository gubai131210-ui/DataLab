#pragma once

#include "domain/quality_types.h"
#include "domain/statistics/resampling_limits.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct RandomizationTestOptions {
    std::size_t permutations = 4999;
    std::uint32_t seed = 1;
    bool exact_enumeration = false;
};

struct RandomizationTestResult {
    std::size_t n_first = 0;
    std::size_t n_second = 0;
    std::size_t missing_count = 0;
    std::size_t permutations = 0;
    std::size_t extreme_count = 0;
    bool exact_enumeration = false;
    std::string algorithm_id = "randomization_test_two_sample_mean";
    std::optional<double> mean_first;
    std::optional<double> mean_second;
    std::optional<double> mean_difference;
    std::optional<double> p_value;
    std::vector<double> permuted_differences;
    std::vector<DiagnosticMessage> diagnostics;
};

// Two-sample mean difference permutation test: D0 = X̄1 - X̄2.
// Exact enumeration: two-sided P = #(|D*| >= |D0|) / (number of labellings).
// Monte Carlo with B draws: two-sided P = (#(|D*| >= |D0|) + 1) / (B + 1).
RandomizationTestResult randomization_test_two_sample_mean_difference(
    const std::vector<double>& first_sample,
    const std::vector<double>& second_sample,
    const RandomizationTestOptions& options = {});

}  // namespace datalab::domain::statistics
