#pragma once

// 控制图的 OC（操作特性）曲线和 ARL（平均运行长度）。
// 只考虑“单点超出控制限”这一条规则；超出按严格大于 / 小于判定。

#include "domain/quality_types.h"

#include <cstddef>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct OcCurvePoint {
    // Xbar 图：均值偏移量，单位是过程标准差；P 图：不合格品率；C 图：缺陷数均值。
    double x = 0.0;
    // 这一点不报警的概率 β。
    double beta = 0.0;
    // 平均运行长度 1 / (1 − β)；β = 1 时为正无穷。
    double arl = 0.0;
};

struct OcCurveSeries {
    std::string label;
    std::size_t subgroup_size = 0;  // C 图为 0
    double lower_limit = 0.0;       // Xbar 图以 σ/√n 为单位（即 −L、+L）
    double upper_limit = 0.0;
    // 受控时一个点报警的概率，以及对应的 ARL。
    double false_alarm_probability = 0.0;
    double in_control_arl = 0.0;
    std::vector<OcCurvePoint> points;
};

struct OcCurveResult {
    std::string kind;  // xbar | p | c
    double sigma_multiplier = 3.0;
    double in_control_value = 0.0;  // P 图的 p0、C 图的 c0；Xbar 图为 0
    std::vector<OcCurveSeries> series;
    std::vector<DiagnosticMessage> diagnostics;
};

// β(δ) = Φ(L − δ√n) − Φ(−L − δ√n)，δ 从 0 到 max_shift。
OcCurveResult oc_curve_xbar(
    const std::vector<std::size_t>& subgroup_sizes,
    double sigma_multiplier = 3.0,
    double max_shift = 5.0,
    std::size_t step_count = 50);

// 控制限 p0 ± L√(p0(1 − p0)/n)（下限不小于 0，上限不大于 1）；
// β(p) = P(⌈n·LCL⌉ ≤ D ≤ ⌊n·UCL⌋)，D ~ 二项(n, p)，p 从 0 到 1。
OcCurveResult oc_curve_p(
    double in_control_proportion,
    const std::vector<std::size_t>& subgroup_sizes,
    double sigma_multiplier = 3.0,
    std::size_t step_count = 100);

// 控制限 c0 ± L√c0（下限不小于 0）；β(λ) = P(⌈LCL⌉ ≤ X ≤ ⌊UCL⌋)，X ~ 泊松(λ)。
OcCurveResult oc_curve_c(
    double in_control_mean,
    double sigma_multiplier = 3.0,
    std::size_t step_count = 50);

}  // namespace datalab::domain::statistics
