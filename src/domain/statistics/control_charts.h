#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

enum class SigmaEstimateMethod {
    average_moving_range,
    median_moving_range,
    mssd
};

enum class ControlChartKind {
    individuals,
    moving_range,
    xbar,
    range,
    stdev,
    attribute,
    laney,
    ewma,
    cusum,
    g,
    t,
    zone,
    z_mr,
    moving_average
};

struct SpecialCauseTestSpec {
    int number = 0;
    int default_k = 0;
    const char* rule_id = "";
    const char* short_name = "";
    const char* description = "";
};

struct SpecialCauseSelection {
    std::vector<int> enabled_tests;
    std::string policy;
};

struct ControlChartResult {
    std::vector<double> plotted_values;
    std::vector<double> center_line;
    std::vector<double> lower_control_limit;
    std::vector<double> upper_control_limit;
    std::vector<double> point_sigma;
    std::vector<std::size_t> test1_points;
    // special_cause_points[t-1]：检验 t 的触发点（完成该模式的那一点，Minitab 口径）。
    std::vector<std::vector<std::size_t>> special_cause_points;
    // special_cause_window_points[t-1]：构成模式的全部点，仅供高亮，不计入失控点数。
    std::vector<std::vector<std::size_t>> special_cause_window_points;
    std::vector<double> standardized_values;
    std::vector<double> moving_ranges;
    std::vector<std::vector<int>> triggered_tests;
    std::vector<int> primary_test_by_point;
    std::vector<int> signal_direction;
    std::vector<std::string> phase_labels;
    std::vector<RowId> source_rows;
    double sigma_z = 0.0;
    // Laney: no range exists at the start of a phase. Zero is a valid observed range.
    std::optional<double> laney_mean_range;
    // 计算控制限所用的过程 σ（目前由 EWMA 填写；0 表示未提供）。
    double process_sigma = 0.0;
    // 第二阶段监控：只有前 estimation_point_count 个点参与估计中心线和 σ，其余点只监控。
    // 0 表示全部点都参与估计。
    std::size_t estimation_point_count = 0;
    std::vector<DiagnosticMessage> diagnostics;
};

struct IndividualsMovingRangeOptions {
    int moving_range_length = 2;
    SigmaEstimateMethod method = SigmaEstimateMethod::average_moving_range;
    bool use_nelson_estimate = false;
    std::vector<std::size_t> omit_from_estimate;
    std::optional<double> historical_mean;
    std::optional<double> historical_sigma;
    std::vector<std::string> phase_labels;
    SpecialCauseSelection special_causes;
    // 只用前 k 个观测估计 μ 与 σ（跨过第 k 个观测的移动极差不参与估计）；
    // 0 或不小于观测数时全部观测都参与估计。
    std::size_t estimation_point_count = 0;
};

// Xbar-R / Xbar-S 的可选参数。
struct SubgroupChartOptions {
    // 指定后不再从数据估计；多阶段时各阶段共用同一历史值。
    std::optional<double> historical_mean;
    std::optional<double> historical_sigma;
    // 每个子组一个阶段标签；标签连续相同的一段为一个阶段，各阶段分别估计 μ、σ 与控制限。
    std::vector<std::string> phase_labels;
    SpecialCauseSelection special_causes;
    // 只用前 k 个子组估计 μ 与 σ，控制限用于全部子组；0 或不小于子组数时全部子组都参与估计。
    // 只在不分阶段时生效。
    std::size_t estimation_subgroup_count = 0;
};

struct StageEstimate {
    std::string label;
    std::size_t first_point = 0;
    std::size_t point_count = 0;
    double center = 0.0;
    double sigma = 0.0;
};

struct DualControlChartResult {
    ControlChartResult primary;
    ControlChartResult secondary;
    // 仅 Xbar-R / Xbar-S 填写：每个阶段的 μ 与 σ（未分阶段时只有一项）。
    std::vector<StageEstimate> stages;
    double sigma = 0.0;
    double average_moving_range = 0.0;
    std::size_t nelson_excluded_ranges = 0;
    std::string sigma_method_label = "average_moving_range";
    std::vector<DiagnosticMessage> diagnostics;
};

struct ImrRsChartResult {
    ControlChartResult individuals;
    ControlChartResult moving_range;
    ControlChartResult within;
    std::string within_chart;
    double sigma_within = 0.0;
    double sigma_xbar = 0.0;
    double sigma_between = 0.0;
    double sigma_between_within = 0.0;
    bool between_variance_truncated = false;
    std::string method;
    std::vector<DiagnosticMessage> diagnostics;
};

struct LaneyChartOptions {
    std::vector<int> enabled_special_cause_tests;
    std::string special_cause_rule_policy = "minitab_like";
    std::optional<double> historical_center;
    std::optional<double> historical_sigma_z;
    std::vector<std::string> phase_labels;
};

struct EwmaOptions {
    double lambda = 0.2;
    double limit_sigma = 3.0;
    std::optional<double> historical_mean;
    std::optional<double> historical_sigma;
    SpecialCauseSelection special_causes;
};

struct CusumOptions {
    double target = 0.0;
    double sigma = 1.0;
    double k = 0.5;
    double h = 4.0;
    bool fast_initial_response = false;
};

struct ZoneChartOptions {
    int moving_range_length = 2;
    double signal_threshold = 8.0;
    std::optional<double> historical_mean;
    std::optional<double> historical_sigma;
};

struct ZoneChartResult {
    ControlChartResult individuals;
    std::vector<double> zone_scores;
    std::vector<int> zone_band;  // 0=within1,1=1-2,2=2-3,3=>3 (signed via signal_direction)
    std::vector<std::size_t> signal_points;
    double center = 0.0;
    double sigma = 0.0;
    std::vector<DiagnosticMessage> diagnostics;
};

struct ZmrOptions {
    int moving_range_length = 2;
    std::vector<std::string> group_labels;  // optional; empty = single process
    // Parallel historical params per unique group order of first appearance; empty = sample est.
    std::vector<double> historical_means;
    std::vector<double> historical_sigmas;
};

struct ZmrChartResult {
    ControlChartResult z_chart;
    ControlChartResult mr_chart;
    std::vector<double> z_values;
    double average_mr = 0.0;
    std::vector<DiagnosticMessage> diagnostics;
};

struct MovingAverageOptions {
    int window = 3;
    double limit_sigma = 3.0;
    int moving_range_length = 2;
    std::optional<double> historical_mean;
    std::optional<double> historical_sigma;
};

struct TimeWeightedControlChartResult {
    ControlChartResult primary;
    ControlChartResult secondary;
    std::vector<std::size_t> upper_signal_points;
    std::vector<std::size_t> lower_signal_points;
    std::vector<DiagnosticMessage> diagnostics;
};

class ControlCharts final {
public:
    static ControlChartResult individuals_moving_range(
        const std::vector<double>& observations);

    static DualControlChartResult individuals_moving_range_dual(
        const std::vector<double>& observations,
        const IndividualsMovingRangeOptions& options = {});

    static ControlChartResult xbar_range(
        const std::vector<std::vector<double>>& subgroups);

    static DualControlChartResult xbar_range_dual(
        const std::vector<std::vector<double>>& subgroups,
        const SpecialCauseSelection& special_causes = {});

    static DualControlChartResult xbar_s_dual(
        const std::vector<std::vector<double>>& subgroups,
        const SpecialCauseSelection& special_causes = {});

    // 带历史参数与阶段的 Xbar-R / Xbar-S。子组大小可以不等：σ 按 Minitab 的加权公式估计，
    // 控制限逐点为 μ ± 3σ/√n_i；只有 1 个观测的子组在 R / S 图上留空。
    static DualControlChartResult xbar_range_chart(
        const std::vector<std::vector<double>>& subgroups,
        const SubgroupChartOptions& options);

    static DualControlChartResult xbar_s_chart(
        const std::vector<std::vector<double>>& subgroups,
        const SubgroupChartOptions& options);

    static ImrRsChartResult imr_rs_triple(
        const std::vector<std::vector<double>>& subgroups,
        const SpecialCauseSelection& special_causes = {});

    // estimation_count > 0 时只用前 estimation_count 个子组估计 p̄（第二阶段监控），
    // 控制限仍按每个子组自己的检验数计算。u_chart 同理。
    static ControlChartResult p_chart(
        const std::vector<std::size_t>& defectives,
        const std::vector<std::size_t>& inspected,
        const SpecialCauseSelection& special_causes = {},
        std::size_t estimation_count = 0);

    static ControlChartResult np_chart(
        const std::vector<std::size_t>& defectives,
        const std::vector<std::size_t>& inspected,
        const SpecialCauseSelection& special_causes = {});

    static ControlChartResult c_chart(
        const std::vector<std::size_t>& defects,
        std::size_t constant_units,
        const SpecialCauseSelection& special_causes = {});

    static ControlChartResult u_chart(
        const std::vector<std::size_t>& defects,
        const std::vector<std::size_t>& units,
        const SpecialCauseSelection& special_causes = {},
        std::size_t estimation_count = 0);

    static ControlChartResult laney_p_chart(
        const std::vector<std::size_t>& defectives,
        const std::vector<std::size_t>& inspected,
        const LaneyChartOptions& options = {});

    static ControlChartResult laney_u_chart(
        const std::vector<std::size_t>& defects,
        const std::vector<std::size_t>& units,
        const LaneyChartOptions& options = {});

    // 单值 EWMA：未给历史 σ 时用 MR̄/d2 估计。
    static ControlChartResult ewma_chart(
        const std::vector<double>& observations,
        const EwmaOptions& options = {});

    // 子组 EWMA：绘制子组均值的 EWMA，未给历史 σ 时用合并标准差；子组大小可以不等。
    static ControlChartResult ewma_chart_subgroups(
        const std::vector<std::vector<double>>& subgroups,
        const EwmaOptions& options = {});

    static TimeWeightedControlChartResult cusum_chart(
        const std::vector<double>& observations,
        const CusumOptions& options = {});

    static ZoneChartResult zone_chart(
        const std::vector<double>& observations,
        const ZoneChartOptions& options = {});

    static ZmrChartResult z_mr_chart(
        const std::vector<double>& observations,
        const ZmrOptions& options = {});

    static ControlChartResult moving_average_chart(
        const std::vector<double>& observations,
        const MovingAverageOptions& options = {});

    static ControlChartResult g_chart(
        const std::vector<double>& intervals,
        const std::vector<RowId>& source_rows = {},
        const SpecialCauseSelection& special_causes = {});

    static ControlChartResult t_chart(
        const std::vector<double>& intervals,
        const std::vector<RowId>& source_rows = {},
        const SpecialCauseSelection& special_causes = {});
};

const std::vector<SpecialCauseTestSpec>& all_special_cause_tests();
std::vector<int> applicable_special_cause_tests(ControlChartKind kind);
std::vector<int> default_special_cause_tests(ControlChartKind kind);
ControlChartKind control_chart_kind_from_name(const std::string& name);
std::string control_chart_kind_name(ControlChartKind kind);
SpecialCauseSelection special_cause_selection_from_configuration(
    const std::vector<int>& enabled_tests,
    const std::string& policy);
std::vector<int> parse_special_cause_tests(const std::string& text);
std::string format_special_cause_tests(const std::vector<int>& tests);
std::vector<int> resolve_special_cause_tests(
    const SpecialCauseSelection& selection,
    ControlChartKind kind,
    std::vector<DiagnosticMessage>* diagnostics = nullptr);
void apply_special_cause_tests(
    ControlChartResult& result,
    ControlChartKind kind,
    const SpecialCauseSelection& selection = {});

struct WithinSubgroupSigmaEstimate {
    bool ok = false;
    double sigma = 0.0;
    std::string method;
    std::string chart;
    std::string error_code;
    std::string error_message;
};

WithinSubgroupSigmaEstimate estimate_within_subgroup_sigma(
    const std::vector<std::vector<double>>& subgroups);

enum class SubgroupSigmaMethod {
    pooled_standard_deviation,
    average_range,
    average_standard_deviation
};

// 过程能力用的组内 σ 估计，允许子组大小不等（Minitab「正态能力分析」的方法与公式）。
// 只有一个观测的子组不提供组内信息，被忽略；估计结果均已做无偏修正：
//   合并标准差  σ = Sp / c4(ν + 1)，Sp² = ΣΣ(x_ij − x̄_i)² / ν，ν = Σ(n_i − 1)
//   R̄          σ = Σ f_i·R_i/d2(n_i) / Σ f_i，f_i = d2(n_i)² / d3(n_i)²
//   S̄          σ = Σ h_i·s_i/c4(n_i) / Σ h_i，h_i = c4(n_i)² / (1 − c4(n_i)²)
// 子组大小相等时，后两式退化为 R̄/d2 与 S̄/c4。
WithinSubgroupSigmaEstimate estimate_capability_within_sigma(
    const std::vector<std::vector<double>>& subgroups,
    SubgroupSigmaMethod method = SubgroupSigmaMethod::pooled_standard_deviation);

}  // namespace datalab::domain::statistics
