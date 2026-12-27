#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

inline constexpr std::size_t max_shift_observations = 250'000;

struct MeanShiftOptions {
    std::size_t minimum_length = 10;
    std::optional<double> penalty;
    // A limit on active-segment updates, not on the number of changes.
    std::size_t work_limit = 60'000'000;
};

struct MeanSegment {
    std::size_t begin = 0;
    std::size_t end = 0; // Half-open interval [begin, end).
    double mean = 0;
    double sample_sd = 0;
    double change_from_previous = 0;
};

struct MeanShiftResult {
    std::vector<MeanSegment> segments;
    double penalty = 0;
    double residual_sse = 0;
    double objective = 0;
    std::size_t work = 0;
    bool resolution_fallback = false;
    std::string error;
};

// Minimize total within-segment SSE + penalty * (number of segments - 1).
// Unit candidate step. A failed or budget-limited run has no partial segments.
MeanShiftResult detect_mean_shifts(const std::vector<double>& values,
                                   const MeanShiftOptions& options = {});

}  // namespace datalab::domain::statistics
