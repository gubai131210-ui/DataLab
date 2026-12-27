#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

using ObservationMatrix = std::vector<std::vector<double>>;
inline constexpr std::size_t max_baseline_variables = 32;
inline constexpr std::size_t max_baseline_rows = 1'000'000;

struct T2Baseline {
    std::size_t count = 0;
    std::vector<double> means;
    // Preserve sub-ULP corrections when a measurement has a large DC offset.
    std::vector<double> mean_corrections;
    // The unbiased covariance is diag(scales) * correlation * diag(scales).
    std::vector<double> scales;
    ObservationMatrix correlation;
};

struct BaselineFit {
    T2Baseline model;
    std::string error;
};

struct HistoricalT2Result {
    std::vector<double> scores;
    double upper_limit = 0.0;
    std::size_t alarms = 0;
    std::string error;
    // Components of z' R^-1 z for the first maximum. Individual signs may differ.
    std::vector<double> peak_contributions;
};

// Callers filter missing rows and retain the corresponding worksheet indices.
BaselineFit fit_t2_baseline(const ObservationMatrix& history);
std::string validate_t2_baseline(const T2Baseline& model);
HistoricalT2Result monitor_t2(const T2Baseline& model, const ObservationMatrix& current,
                              double alpha = 0.01);

}  // namespace datalab::domain::statistics
