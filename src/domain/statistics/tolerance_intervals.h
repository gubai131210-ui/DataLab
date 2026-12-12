#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct ToleranceIntervalResult {
    std::size_t valid_count = 0;
    std::size_t missing_count = 0;
    double mean = 0.0;
    double sample_standard_deviation = 0.0;
    double coverage = 0.95;
    double confidence_level = 0.95;
    std::string interval_type = "two_sided";
    std::string method;
    std::optional<double> k_factor;
    std::optional<double> achieved_confidence;
    std::optional<double> lower;
    std::optional<double> upper;
    std::string method_family = "normal";
    std::vector<std::size_t> source_rows;
    std::vector<DiagnosticMessage> diagnostics;
    std::string assumption_status = "not_verified";
};

// 正态单侧容差因子的精确解：k = t'(γ; n−1, z_P·√n) / √n（非中心 t 分位数）。
// 无法求解时返回 NaN。
double normal_tolerance_factor_one_sided(std::size_t n, double coverage, double confidence_level);

// 正态双侧容差因子的精确解：求 k 使
// 2·√(n/2π) ∫₀^∞ P(χ²_{n−1} > (n−1)·r(z)²/k²)·e^{−n z²/2} dz = γ，
// 其中 r(z) 满足 Φ(z+r) − Φ(z−r) = P。无法求解时返回 NaN。
double normal_tolerance_factor_two_sided(std::size_t n, double coverage, double confidence_level);

ToleranceIntervalResult normal_tolerance_interval(
    const std::vector<double>& values,
    const std::vector<std::size_t>& source_rows = {},
    double coverage = 0.95,
    double confidence_level = 0.95,
    const std::string& interval_type = "two_sided");

ToleranceIntervalResult nonparametric_tolerance_interval(
    const std::vector<double>& values,
    const std::vector<std::size_t>& source_rows = {},
    double coverage = 0.95,
    double confidence_level = 0.95,
    const std::string& interval_type = "two_sided");

}  // namespace datalab::domain::statistics
