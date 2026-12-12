#pragma once

#include "domain/quality_types.h"
#include "domain/statistics/hypothesis_tests.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct GrubbsTestResult {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    double mean = 0.0;
    double sample_standard_deviation = 0.0;
    std::optional<double> g_statistic;
    std::optional<double> p_value;
    std::optional<double> outlier_value;
    std::optional<std::size_t> outlier_index;
    std::optional<std::size_t> source_row;
    std::string direction;
    std::string alternative = "two_sided";
    double alpha = 0.05;
    std::string assumption_status = "not_verified";
    std::vector<DiagnosticMessage> diagnostics;
};

GrubbsTestResult grubbs_outlier_test(
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows = {},
    TestAlternative alternative = TestAlternative::two_sided,
    double alpha = 0.05,
    std::size_t missing_count = 0);

struct DixonTestResult {
    std::size_t n = 0;
    std::size_t missing_count = 0;
    double mean = 0.0;
    double sample_standard_deviation = 0.0;
    std::optional<double> r_statistic;
    std::optional<double> critical_value;
    std::optional<double> p_value;
    std::optional<double> outlier_value;
    std::optional<std::size_t> outlier_index;
    std::optional<std::size_t> source_row;
    std::string direction;
    std::string alternative = "two_sided";
    std::string ratio = "r10";
    double alpha = 0.05;
    std::string assumption_status = "not_verified";
    std::vector<DiagnosticMessage> diagnostics;
};

// Dixon 比值 r_ij 的累积分布函数 F_ij(r)（正态样本，样本量 n）。
// i = 1、2 是与可疑值同侧的极端值个数，j = 0、1、2 是另一侧的极端值个数。
// 数值积分的点数按 Minitab 帮助文档：Gauss-Laguerre 30、Gauss-Hermite 30、Gauss-Legendre 16。
double dixon_ratio_cdf(double r, std::size_t n, int same_side = 1, int opposite_side = 0);

// Dixon r_ij 异常值检验。单侧 P = 1 − F(r)；双侧 P ≈ 2(1 − F(r))（King 1953）。
// 临界值由同一分布反解。n 的范围是 [i + j + 2, 100]。
DixonTestResult dixon_outlier_test(
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows,
    int same_side,
    int opposite_side,
    TestAlternative alternative = TestAlternative::two_sided,
    double alpha = 0.05,
    std::size_t missing_count = 0);

// Dixon r10（Dixon's Q），等价于 dixon_outlier_test(..., 1, 0, ...)。
DixonTestResult dixon_r10_outlier_test(
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows = {},
    TestAlternative alternative = TestAlternative::two_sided,
    double alpha = 0.05,
    std::size_t missing_count = 0);

}  // namespace datalab::domain::statistics
