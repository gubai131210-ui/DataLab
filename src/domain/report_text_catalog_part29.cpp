#include "domain/report_text_catalog_parts.h"

namespace datalab::domain {
namespace {

const ReportTextEntry kReportTextCatalogPart29[] = {
{"interp.randomization_test_summary",
 "随机化检验：N1 = %1，N2 = %2，B = %3，P = %4。",
 "Randomization test: N1 = %1, N2 = %2, B = %3, P = %4."},
{"interp.randomization_test_method",
 "D₀ = X̄₁ − X̄₂；标签置换；蒙特卡洛双侧 P = (#{|D*| ≥ |D₀|} + 1) / (B + 1)，精确枚举双侧 P = #{|D*| ≥ |D₀|} / B。",
 "D0 = Xbar1 - Xbar2; label permutation; Monte Carlo two-sided P = (count + 1) / (B + 1), exact enumeration two-sided P = count / B."},
{"interp.randomization_test_scope",
 "专用 randomization_test_dialog；≠ bootstrap_two_sample。",
 "Dedicated randomization_test_dialog; not bootstrap_two_sample."},
{"interp.orthogonal_regression_summary",
 "正交回归（orthogonal_regression）：N = %1，斜率 = %2，截距 = %3。",
 "Orthogonal regression: N = %1, slope = %2, intercept = %3."},
{"interp.orthogonal_regression_method",
 "等方差 MLE 斜率；delta 法 SE/CI（S_yy、S_xx、S_xy 闭式）。",
 "Equal-variance MLE slope; delta-method SE/CI from S_yy, S_xx, S_xy closed form."},
{"interp.orthogonal_regression_scope",
 "专用 orthogonal_regression_dialog；非 OLS/逐步回归。",
 "Dedicated orthogonal_regression_dialog; not OLS or stepwise regression."},
{"interp.trend_analysis_summary",
 "趋势分析（%1）：N = %2，斜率 = %3，R² = %4。",
 "Trend analysis (%1): N = %2, slope = %3, R² = %4."},
{"interp.trend_analysis_method",
 "线性 OLS 趋势；可选 Mann-Kendall S + 正态近似 P。",
 "Linear OLS trend; optional Mann-Kendall S with normal-approximation P."},
{"interp.trend_analysis_scope",
 "专用 trend_analysis_dialog；≠ time_series_decomposition。",
 "Dedicated trend_analysis_dialog; not time_series_decomposition."},
{"interp.doe_d_optimal_summary",
 "D-最优：因子 = %1，候选 = %2，运行 = %3，log|det| = %4。",
 "D-optimal: factors = %1, candidates = %2, runs = %3, log|det| = %4."},
{"interp.doe_d_optimal_method",
 "Fedorov 交换 D-optimal；2^k 候选 + 截距/主效应/可选 2FI。",
 "Fedorov exchange D-optimal; 2^k candidates + intercept/main (+ optional 2FI)."},
{"interp.doe_d_optimal_scope",
 "专用 doe_d_optimal_dialog；≠ vendor_oracle。",
 "Dedicated doe_d_optimal_dialog; not vendor_oracle."},
// tools/sync_report_linguist.py only reads entries whose two texts are one string
// literal each, so long texts stay on a single line.
{"diag.km_interval.unsupported_observation",
 "存在没有任何候选质量点支持的观测，无法给出包含全部观测的 Turnbull 估计。",
 "At least one observation is not supported by any candidate mass point, so a Turnbull estimate that includes every observation cannot be given."},
{"diag.km_interval.tail_mass",
 "最大观测时间之后仍有右删失单元未失效：生存曲线停在末端 S(t)，不会降到 0；该部分概率的失效时间无法由数据确定。",
 "Some right-censored units were still unfailed after the largest observed time: the survival curve stops at its last S(t) and does not drop to 0; the data cannot place the failure time of that share of the probability."},
{"interp.g_err_non_integer_interval",
 "G 图的间隔是事件之间的天数或机会数，必须为非负整数；连续时间间隔请改用 T 图。",
 "G-chart intervals count days or opportunities between events and must be non-negative integers; use a T chart for continuous time between events."},
{"diag.cap.nonnormal_z_not_finite",
 "有规格限落在拟合分布的取值范围之外，或对应的尾概率小到无法用数值表示；相应的 Z 值为无穷大，按缺失显示。",
 "A specification limit lies outside the support of the fitted distribution, or its tail probability is too small to represent; the corresponding Z value is infinite and is shown as missing."},
};

}  // namespace

void append_report_text_catalog_part29(std::vector<ReportTextEntry>& out)
{
    out.insert(
        out.end(),
        std::begin(kReportTextCatalogPart29),
        std::end(kReportTextCatalogPart29));
}

}  // namespace datalab::domain
