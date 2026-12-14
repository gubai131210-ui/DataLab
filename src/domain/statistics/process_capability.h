#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

enum class CapabilityMethod {
    normal,
    johnson,
    non_normal,
    between_within
};

struct CapabilityMixtureComponent {
    double weight = 0.0;
    double mean = 0.0;
    double sd = 0.0;
};

struct ProcessCapabilityResult {
    double mean = 0.0;
    double within_standard_deviation = 0.0;
    double overall_standard_deviation = 0.0;
    std::optional<double> subgroup_within_standard_deviation;
    std::optional<double> between_standard_deviation;
    std::optional<double> between_within_standard_deviation;
    std::size_t sample_size = 0;
    std::optional<double> cp;
    std::optional<double> cp_lower;
    std::optional<double> cp_upper;
    std::optional<double> cpl;
    std::optional<double> cpl_lower;
    std::optional<double> cpl_upper;
    std::optional<double> cpu;
    std::optional<double> cpu_lower;
    std::optional<double> cpu_upper;
    std::optional<double> cpk;
    std::optional<double> cpk_lower;
    std::optional<double> cpk_upper;
    std::optional<double> cpm;
    std::optional<double> pp;
    std::optional<double> pp_lower;
    std::optional<double> pp_upper;
    std::optional<double> ppl;
    std::optional<double> ppl_lower;
    std::optional<double> ppl_upper;
    std::optional<double> ppu;
    std::optional<double> ppu_lower;
    std::optional<double> ppu_upper;
    std::optional<double> ppk;
    std::optional<double> ppk_lower;
    std::optional<double> ppk_upper;
    double within_degrees_of_freedom = 0.0;
    double overall_degrees_of_freedom = 0.0;
    std::string capability_ci_method;
    std::optional<double> observed_ppm_below;
    std::optional<double> observed_ppm_above;
    std::optional<double> observed_ppm_total;
    std::optional<double> expected_ppm_within_below;
    std::optional<double> expected_ppm_within_above;
    std::optional<double> expected_ppm_within_total;
    std::optional<double> expected_ppm_overall_below;
    std::optional<double> expected_ppm_overall_above;
    std::optional<double> expected_ppm_overall_total;
    std::optional<double> z_lsl;
    std::optional<double> z_usl;
    std::optional<double> z_bench;
    std::string specification_mode;
    std::string within_sigma_method;
    std::string overall_sigma_method = "sample_standard_deviation";
    std::string between_sigma_method;
    std::string between_within_sigma_method;
    std::string capability_method = "normal";
    std::string johnson_family;
    std::optional<double> transform_p_value;
    std::optional<double> transform_anderson_darling;
    std::string nonnormal_distribution;
    // 非正态能力指数的算法："iso"（百分位法）或 "z_score"。
    std::string nonnormal_method;
    std::optional<double> fitted_shape;
    std::optional<double> fitted_scale;
    std::vector<double> transformed_values;
    QualityEvidence evidence;
    std::vector<DiagnosticMessage> diagnostics;
    // CAP stability prerequisite screen (I-MR Rule 1); never alone verifies assumptions.
    std::string stability_screen_status = "not_run";  // not_run | clear | signals | insufficient_n
    std::size_t stability_out_of_control_count = 0;
    // CAP bimodality histogram screen; suspected ≠ mixture model fit.
    std::string bimodality_screen_status = "not_run";  // not_run | clear | suspected | insufficient_n
    std::size_t bimodality_peak_count = 0;
    // CAP Hartigan dip screen (formula_reference); never opens pass/fail; not mixture fit.
    std::string hartigan_dip_status = "not_run";  // not_run | insufficient_n | consistent | evidence_against
    double hartigan_dip_statistic = 0.0;
    std::optional<double> hartigan_dip_p_value;
    // CAP Gaussian mixture EM+BIC (k=1..k_max); preferred ≠ process fail; never opens pass/fail.
    std::string mixture_status = "not_run";
    // not_run | insufficient_n | failed | not_preferred | preferred_2comp | preferred_kcomp
    int mixture_k_selected = 1;
    int mixture_k_max = 4;
    double mixture_weight1 = 0.0;
    double mixture_mean1 = 0.0;
    double mixture_mean2 = 0.0;
    double mixture_sd1 = 0.0;
    double mixture_sd2 = 0.0;
    double mixture_delta_bic = 0.0;
    std::string mixture_algorithm_id = "gaussian_mixture_k_bic";
    std::string mixture_evidence_type = "formula_reference";
    std::vector<CapabilityMixtureComponent> mixture_components;
};

class ProcessCapability final {
public:
    static ProcessCapabilityResult calculate(
        double mean,
        double within_standard_deviation,
        double overall_standard_deviation,
        const SpecificationLimits& specifications);

    static ProcessCapabilityResult calculate(
        const std::vector<double>& observations,
        double within_standard_deviation,
        const SpecificationLimits& specifications);

    static ProcessCapabilityResult calculate_johnson(
        const std::vector<double>& observations,
        const SpecificationLimits& specifications,
        double p_criterion = 0.10);

    // method："iso"（ISO 百分位法，Minitab 默认）或 "z_score"（Z 值法）。
    // 非正观测不参与拟合，sample_size 只计参与拟合的观测，并给出剔除数量的警告。
    static ProcessCapabilityResult calculate_nonnormal(
        const std::vector<double>& observations,
        const SpecificationLimits& specifications,
        const std::string& distribution,
        const std::string& method = "iso");

    static ProcessCapabilityResult calculate_between_within(
        const std::vector<double>& observations,
        const std::vector<std::vector<double>>& subgroups,
        const SpecificationLimits& specifications);
};

// Preliminary I-MR Rule-1 screen only. Clear ≠ verified stability; never sets
// assumption_status to "verified" or invents pass/fail authorization.
void apply_capability_stability_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations);

// Reuse an I chart computed with Rule 1 enabled and the selected within-sigma method.
struct ControlChartResult;
void apply_individuals_stability_screen(
    ProcessCapabilityResult& result,
    const ControlChartResult& individuals);

// Histogram peak/valley screen for suspected bimodality under a single-distribution
// capability fit. Suspected → evidence_against; clear ≠ unimodality proof.
// evidence_type remains formula_reference (not vendor_oracle / golden).
void apply_capability_bimodality_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations);

// Hartigan & Hartigan (1985) dip of unimodality — formula_reference research screen.
// evidence_against → assumption evidence_against; never opens pass/fail; not a mixture model.
void apply_capability_hartigan_dip_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations);

// Gaussian mixture EM + BIC search k=1..k_max (formula_reference / gaussian_mixture_k_bic).
// preferred_2comp | preferred_kcomp → assumption evidence_against; never opens pass/fail; not vendor_oracle.
void apply_capability_mixture_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations);

void fill_capability_index_intervals(
    ProcessCapabilityResult& result, double confidence_level = 0.95);

// 组间/组内能力 Cp、Cpk 置信区间的自由度 ν（Minitab 帮助文档
// Between/Within Capability Analysis > Methods and formulas > B/W capability）：
//   ν = [(MS_B + (m − 1)·MS_E)/m]² / [ (m − 1)²/m² · MS_E²/df_E + MS_B²/(m²·df_B) ]
//   m = (N² − Σnᵢ²) / (N·(I − 1))，df_E = Σ(nᵢ − 1)，df_B = I − 1。
// 不能计算时返回 0。
double between_within_degrees_of_freedom(const std::vector<std::vector<double>>& subgroups);

enum class WithinSigmaEstimator {
    pooled_standard_deviation,
    average_range,
    average_standard_deviation,
    moving_range,
    mssd
};

// Cp/Cpk 置信区间里组内 σ 的自由度 ν，按 Minitab 帮助文档
// （Normal Capability Analysis > Methods and formulas > Potential capability）：
//   合并标准差：ν = Σ(nᵢ − 1)
//   平均/中位数移动极差：ν ≈ k − Rspan + 1
//   MSSD 平方根：ν = k − 1
//   R̄：ν = 0.9·k·(n̄ − 1)
//   S̄：ν = f(n̄)·k·(n̄ − 1)，f 随 n̄ 查表
// sample_count 是 k：子组数；单值数据时是观测数。
// observation_count 是总观测数，moving_range_length 是 Rspan。
// 不能计算时返回 0。
double capability_within_degrees_of_freedom(
    WithinSigmaEstimator estimator,
    std::size_t sample_count,
    std::size_t observation_count,
    int moving_range_length = 2);

}  // namespace datalab::domain::statistics
