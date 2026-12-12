#include "domain/statistics/gage_rr.h"

#include "domain/statistics/hypothesis_tests.h"

#include "domain/statistics/model_scale.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace datalab::domain::statistics {
namespace {

void add_error(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

void add_warning(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::warning, code, message});
}

GageVarianceComponent make_component(
    const std::string& source,
    const detail::ModelScale& scale,
    double raw_variance,
    double total,
    double tolerance,
    double multiplier,
    std::vector<DiagnosticMessage>& diagnostics)
{
    GageVarianceComponent component;
    component.source = source;
    component.raw_variance_component = scale.square(raw_variance);
    component.truncated = raw_variance < 0.0;
    const double variance = std::max(0.0, raw_variance);
    component.variance_component = scale.square(variance);
    if (component.truncated) {
        add_warning(diagnostics, "negative_variance_component",
                    "方差分量原始估计为负，已截断为 0。");
    }
    const double sigma = std::sqrt(variance);
    component.standard_deviation = scale.distance(sigma);
    component.percent_contribution = total > 0.0
        ? variance / total * 100.0 : 0.0;
    component.study_variation = scale.distance(multiplier * sigma);
    component.percent_study_variation = total > 0.0
        ? sigma / std::sqrt(total) * 100.0 : 0.0;
    if (std::isfinite(tolerance) && tolerance > 0.0) {
        int exponent = 0;
        const double fraction = std::frexp(tolerance, &exponent);
        component.percent_tolerance = detail::restore_moment(
            multiplier * sigma * 100.0 / fraction, scale.exponent - exponent);
        component.percent_tolerance_available = std::isfinite(component.percent_tolerance);
    }
    return component;
}

struct Cell {
    detail::CompensatedSum sum;
    std::size_t count = 0;
    long double mean() const { return sum.value() / count; }
};

}  // namespace

GageRrResult crossed_gage_rr(
    const std::vector<double>& measurements,
    const std::vector<std::string>& parts,
    const std::vector<std::string>& operators,
    double tolerance,
    double interaction_removal_alpha)
{
    GageRrResult result;
    result.tolerance = tolerance;
    result.method = "anova";
    result.evidence.method_version = "3";
    result.evidence.assumption_status = "not_verified";
    result.design_balanced = true;
    if (!std::isfinite(interaction_removal_alpha) || interaction_removal_alpha < 0.0) {
        add_error(result.diagnostics, "invalid_interaction_alpha",
                  "交互项移除阈值必须为有限非负数。");
        return result;
    }
    if (!std::isfinite(tolerance) || tolerance < 0.0) {
        add_error(result.diagnostics, "invalid_tolerance",
                  "公差必须为有限非负数；NaN、无穷或负数不可用。");
        return result;
    }
    if (measurements.size() < 4 || measurements.size() != parts.size()
        || measurements.size() != operators.size()) {
        add_error(result.diagnostics, "invalid_gage_shape",
                  "Gage R&R 要求测量值、零件和操作员列长度一致且至少有四条记录。");
        return result;
    }
    std::map<std::string, std::size_t> part_index;
    std::map<std::string, std::size_t> operator_index;
    for (std::size_t index = 0; index < measurements.size(); ++index) {
        if (!std::isfinite(measurements[index]) || parts[index].empty()
            || operators[index].empty()) {
            add_error(result.diagnostics, "invalid_gage_row",
                      "测量值、零件和操作员标签必须有效。");
            return result;
        }
        part_index.emplace(parts[index], part_index.size());
        operator_index.emplace(operators[index], operator_index.size());
    }
    result.part_count = part_index.size();
    result.operator_count = operator_index.size();
    if (result.part_count < 2 || result.operator_count < 2) {
        add_error(result.diagnostics, "insufficient_gage_levels",
                  "Crossed Gage R&R 至少需要两个零件和两个操作员。");
        return result;
    }
    const auto unbalanced = [&]() {
        add_error(result.diagnostics, "unbalanced_gage_design",
                  "每个零件×操作员组合必须具有相同的重复次数。");
        result.design_balanced = false;
        result.rules.push_back({
            "design_balance", "triggered",
            "零件×操作员单元重复次数不一致。", {},
            "交叉设计需要平衡重复后才能解释方差分量。"});
    };
    // Reject sparse designs before allocating the Cartesian product.
    if (result.part_count > measurements.size() / result.operator_count) {
        unbalanced();
        return result;
    }
    const std::size_t combinations = result.part_count * result.operator_count;
    const detail::ModelScale scale(measurements);
    std::vector<Cell> cells(combinations);
    std::vector<std::size_t> cell_ids;
    cell_ids.reserve(measurements.size());
    for (std::size_t i = 0; i < measurements.size(); ++i) {
        const auto id = part_index.at(parts[i]) * result.operator_count
            + operator_index.at(operators[i]);
        cell_ids.push_back(id);
        cells[id].sum.add(scale(measurements[i]));
        ++cells[id].count;
    }
    const std::size_t expected_replicates = cells.front().count;
    if (std::any_of(cells.begin(), cells.end(), [expected_replicates](const Cell& cell) {
            return cell.count != expected_replicates;
        })) {
        unbalanced();
        return result;
    }
    if (expected_replicates < 2) {
        add_error(result.diagnostics, "insufficient_replicates",
                  "每个零件与操作员组合至少需要两次重复测量。");
        return result;
    }
    result.replicate_count = expected_replicates;
    std::vector<Cell> parts_summary(result.part_count);
    std::vector<Cell> operators_summary(result.operator_count);
    detail::CompensatedSum total_sum;
    for (std::size_t id = 0; id < cells.size(); ++id) {
        auto& part = parts_summary[id / result.operator_count];
        auto& oper = operators_summary[id % result.operator_count];
        part.sum.add(cells[id].sum.value());
        oper.sum.add(cells[id].sum.value());
        part.count += expected_replicates;
        oper.count += expected_replicates;
        total_sum.add(cells[id].sum.value());
    }
    const auto grand = total_sum.value() / measurements.size();
    const auto main_effect = [grand](const std::vector<Cell>& levels) {
        detail::CompensatedSum squares;
        for (const auto& level : levels) {
            const auto delta = level.mean() - grand;
            squares.add(level.count * delta * delta);
        }
        return static_cast<double>(squares.value());
    };
    const double ss_part = main_effect(parts_summary);
    const double ss_operator = main_effect(operators_summary);
    detail::CompensatedSum interactions;
    for (std::size_t id = 0; id < cells.size(); ++id) {
        const auto contrast = (cells[id].mean() - parts_summary[id / result.operator_count].mean())
            - (operators_summary[id % result.operator_count].mean() - grand);
        interactions.add(expected_replicates * contrast * contrast);
    }
    detail::CompensatedSum repeats;
    for (std::size_t i = 0; i < measurements.size(); ++i) {
        const auto residual = scale(measurements[i]) - cells[cell_ids[i]].mean();
        repeats.add(residual * residual);
    }
    const double ss_interaction = static_cast<double>(interactions.value());
    const double ss_repeatability = static_cast<double>(repeats.value());
    const std::size_t df_part = result.part_count - 1;
    const std::size_t df_operator = result.operator_count - 1;
    const std::size_t df_interaction = df_part * df_operator;
    const std::size_t df_repeatability = result.part_count
        * result.operator_count * (expected_replicates - 1);
    const double ms_part = ss_part / static_cast<double>(df_part);
    const double ms_operator = ss_operator / static_cast<double>(df_operator);
    const double ms_interaction = df_interaction > 0
        ? ss_interaction / static_cast<double>(df_interaction) : 0.0;
    const double ms_repeatability = ss_repeatability
        / static_cast<double>(df_repeatability);
    const double f_part = ms_interaction > 0.0 ? ms_part / ms_interaction : 0.0;
    const double f_operator = ms_interaction > 0.0 ? ms_operator / ms_interaction : 0.0;
    const double f_interaction = ms_repeatability > 0.0
        ? ms_interaction / ms_repeatability : 0.0;
    const std::optional<double> p_part = ms_interaction > 0.0
        ? std::optional<double>(f_right_tail(
              f_part, static_cast<double>(df_part),
              static_cast<double>(df_interaction)))
        : std::nullopt;
    const std::optional<double> p_operator = ms_interaction > 0.0
        ? std::optional<double>(f_right_tail(
              f_operator, static_cast<double>(df_operator),
              static_cast<double>(df_interaction)))
        : std::nullopt;
    const std::optional<double> p_interaction = ms_repeatability > 0.0
        ? std::optional<double>(f_right_tail(
              f_interaction, static_cast<double>(df_interaction),
              static_cast<double>(df_repeatability)))
        : std::nullopt;
    result.anova_rows = {
        {"Part", df_part, scale.square(ss_part), scale.square(ms_part), f_part, p_part},
        {"Operator", df_operator, scale.square(ss_operator), scale.square(ms_operator), f_operator, p_operator},
        {"Part * Operator", df_interaction, scale.square(ss_interaction), scale.square(ms_interaction),
         f_interaction, p_interaction},
        {"Repeatability", df_repeatability, scale.square(ss_repeatability), scale.square(ms_repeatability), 0.0,
         std::nullopt}};
    result.interaction_p_value = p_interaction;
    // Keep the full ANOVA for diagnostics. Only the variance-component
    // estimates use the pooled residual when the interaction is removed.
    result.interaction_reduction_recommended =
        p_interaction.has_value() && *p_interaction > interaction_removal_alpha;
    result.interaction_retained = !result.interaction_reduction_recommended;
    const double pooled_error_ms = (ss_interaction + ss_repeatability)
        / static_cast<double>(df_interaction + df_repeatability);
    if (result.interaction_reduction_recommended) {
        add_warning(result.diagnostics, "interaction_pooling_investigation",
                    "Part×Operator 交互的 P 值超过设定阈值，已将交互并入重复性，"
                    "方差分量按不含交互的模型计算；ANOVA 表仍显示含交互的完整模型。");
    }
    // The denominator for the part and operator estimates follows the selected model.
    const double error_ms = result.interaction_retained ? ms_interaction : pooled_error_ms;
    const double raw_repeatability =
        result.interaction_retained ? ms_repeatability : pooled_error_ms;
    const double raw_interaction = result.interaction_retained
        ? (ms_interaction - ms_repeatability) / static_cast<double>(expected_replicates)
        : 0.0;
    const double raw_operator = (ms_operator - error_ms)
        / static_cast<double>(result.part_count * expected_replicates);
    const double raw_part = (ms_part - error_ms)
        / static_cast<double>(result.operator_count * expected_replicates);
    const double repeatability = std::max(0.0, raw_repeatability);
    const double interaction = std::max(0.0, raw_interaction);
    const double operator_variance = std::max(0.0, raw_operator);
    const double part_variance = std::max(0.0, raw_part);
    const double reproducibility = interaction + operator_variance;
    const double gage_rr = repeatability + reproducibility;
    const double total = gage_rr + part_variance;
    result.negative_variance_truncated =
        raw_repeatability < 0.0 || raw_interaction < 0.0
        || raw_operator < 0.0 || raw_part < 0.0;
    result.variance_components.push_back(make_component(
        "Repeatability", scale, raw_repeatability, total, tolerance,
        result.study_var_multiplier, result.diagnostics));
    result.variance_components.push_back(make_component(
        "Operator", scale, raw_operator, total, tolerance,
        result.study_var_multiplier, result.diagnostics));
    result.variance_components.push_back(make_component(
        "Operator * Part", scale, raw_interaction, total, tolerance,
        result.study_var_multiplier, result.diagnostics));
    result.variance_components.push_back(make_component(
        "Reproducibility", scale, reproducibility, total, tolerance,
        result.study_var_multiplier, result.diagnostics));
    result.variance_components.push_back(make_component(
        "Total Gage R&R", scale, gage_rr, total, tolerance,
        result.study_var_multiplier, result.diagnostics));
    result.variance_components.push_back(make_component(
        "Part-To-Part", scale, raw_part, total, tolerance,
        result.study_var_multiplier, result.diagnostics));
    result.variance_components.push_back(make_component(
        "Total Variation", scale, total, total, tolerance,
        result.study_var_multiplier, result.diagnostics));
    if (gage_rr > 0.0) {
        result.ndc = std::floor(1.41 * std::sqrt(part_variance / gage_rr));
        if (result.ndc < 1.0) {
            result.ndc = 1.0;
        }
        result.ndc_available = true;
        if (result.ndc < 5.0) {
            add_warning(result.diagnostics, "ndc_investigation",
                        "ndc<5 只作为调查提示，不是量具不合格的绝对结论。");
        }
    } else {
        add_error(result.diagnostics, "not_estimable",
                  "Gage 标准差为 0，ndc 不可估计。");
    }
    if (total == 0.0) {
        add_error(result.diagnostics, "zero_total_variation",
                  "所有测量值相同，无法估计 Gage R&R 方差分量。");
    }
    result.evidence.valid_count = measurements.size();
    result.rules.push_back({
        "design_balance", "not_triggered",
        "交叉设计单元重复次数平衡。", {},
        "平衡设计是 ANOVA 方差分量解释的前提。"});
    result.rules.push_back({
        "interaction_model",
        result.interaction_reduction_recommended ? "triggered" : "not_triggered",
        result.interaction_reduction_recommended
            ? "交互项 P 值超过设定阈值，已并入重复性，方差分量按不含交互的模型计算。"
            : "当前保留 Part×Operator 交互模型。",
        {},
        interaction_removal_alpha >= 1.0 ? "设置为始终保留交互项。"
            : "交互项移除阈值 α = " + std::to_string(interaction_removal_alpha)});
    result.rules.push_back({
        "negative_variance",
        result.negative_variance_truncated ? "triggered" : "not_triggered",
        result.negative_variance_truncated
            ? "存在负方差分量，已截断为 0，并保留原始估计。"
            : "方差分量原始估计均非负。",
        {},
        "截断后的分量用于 %Contribution；解释时同时查看原始值。"});
    result.rules.push_back({
        "percent_metrics", "not_triggered",
        "%Contribution 基于方差，%Study Var 基于标准差，口径不同。",
        {},
        "不要把 %Contribution 与 %Study Var 当成同一个百分比。"});
    if (tolerance <= 0.0) {
        result.rules.push_back({
            "invalid_tolerance", "triggered",
            "未提供有效公差，%Tolerance 不可用。", {},
            "只有有限正公差才能计算 %Tolerance。"});
    }
    return result;
}

}  // namespace datalab::domain::statistics
