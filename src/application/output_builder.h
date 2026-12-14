#pragma once

#include "domain/quality_types.h"
#include "domain/statistics/control_charts.h"
#include "domain/statistics/descriptive_statistics.h"
#include "domain/statistics/hypothesis_tests.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace datalab::application {

// ---- 数字格式化（全应用统一格式策略） ----

// 通用数值格式：digits 位有效数字；|x| ≥ 1e-4 时不用科学计数法，整数部分完整显示。
std::string format_number(double value, int digits = 6);
// P 值格式：3 位小数；小于 0.001 显示 "<0.001"；非有限值显示 "*"。
std::string format_p_value(double value);
std::string format_test_interval(std::optional<double> lower, std::optional<double> upper);
std::string format_optional_p_value(const std::optional<double>& value);
std::string format_optional(const std::optional<double>& value, int digits = 6);
std::optional<double> parse_numeric_cell(const std::string& text);

// ---- 页面装配辅助 ----

std::string new_id(const std::string& prefix);
domain::OutputPage error_page(
    const std::string& title,
    const std::string& method,
    const std::string& message);
void append_diagnostics(
    std::vector<domain::DiagnosticMessage>& target,
    const std::vector<domain::DiagnosticMessage>& source,
    const std::string& prefix);
void append_rule_table(
    domain::OutputPage& page,
    const std::vector<domain::RuleEvidence>& rules);

// ---- 配置字符串 → 领域枚举 / 文案 ----

domain::statistics::TestAlternative parse_alternative(const std::string& value);
domain::statistics::VarianceMethod parse_variance_method(const std::string& value);
std::string alternative_label(const std::string& value);
bool append_nonnegative_counts(
    const std::vector<double>& values,
    std::vector<std::size_t>& counts);

// ---- 通用表格 / 控制图构建器 ----

domain::StatisticTable t_test_table(
    const std::string& title,
    const domain::statistics::TTestResult& result,
    const std::string& variable);

domain::StatisticTable descriptive_table(
    const std::vector<domain::statistics::DescriptiveStatisticsResult>& rows);

domain::StatisticTable attribute_chart_table(
    const std::string& title,
    const std::vector<std::size_t>& counts,
    const std::vector<std::size_t>& denominators,
    const domain::statistics::ControlChartResult& chart,
    const std::string& count_header,
    const std::string& denominator_header,
    const std::string& rate_header,
    const std::vector<std::string>& stages = {});

domain::StatisticTable laney_chart_table(
    const std::vector<std::size_t>& counts,
    const std::vector<std::size_t>& denominators,
    const domain::statistics::ControlChartResult& chart,
    const std::vector<std::string>& stages,
    const std::string& count_header,
    const std::string& denominator_header);

domain::StatisticTable individuals_point_table(
    const domain::statistics::ControlChartResult& individuals,
    const domain::statistics::ControlChartResult& moving_range,
    const std::vector<std::size_t>& source_rows,
    const std::vector<std::string>& stages);

domain::StatisticTable subgroup_dual_point_table(
    const domain::statistics::ControlChartResult& primary,
    const domain::statistics::ControlChartResult& secondary,
    const std::vector<std::vector<double>>& subgroups,
    const std::vector<std::size_t>& subgroup_source_rows,
    const std::vector<std::string>& labels,
    const std::vector<std::string>& stages,
    const std::string& title,
    const std::string& secondary_short);

domain::StatisticTable ewma_point_table(
    const domain::statistics::ControlChartResult& chart,
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows);

domain::StatisticTable rare_event_point_table(
    const std::string& title,
    const domain::statistics::ControlChartResult& chart,
    const std::vector<std::size_t>& source_rows);

domain::StatisticTable cusum_point_table(
    const domain::statistics::TimeWeightedControlChartResult& chart,
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows);

domain::StatisticTable cusum_signal_table(
    const domain::statistics::TimeWeightedControlChartResult& chart,
    const std::vector<std::size_t>& source_rows);

domain::StatisticTable zone_point_table(
    const domain::statistics::ZoneChartResult& chart,
    const std::vector<std::size_t>& source_rows);

domain::StatisticTable zmr_point_table(
    const domain::statistics::ZmrChartResult& chart,
    const std::vector<std::size_t>& source_rows,
    const std::vector<std::string>& group_labels);

domain::StatisticTable moving_average_point_table(
    const domain::statistics::ControlChartResult& chart,
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows);

domain::PlotSpec control_plot(
    const std::string& title,
    const std::string& y_axis,
    const domain::statistics::ControlChartResult& chart,
    const std::vector<std::size_t>& source_rows);

void attach_special_cause_rules(
    domain::SpcFacts& spc,
    const domain::statistics::ControlChartResult& chart,
    domain::statistics::ControlChartKind kind,
    const domain::statistics::SpecialCauseSelection& selection);

void append_special_cause_rule_table(
    domain::OutputPage& page,
    const domain::SpcFacts& spc);

}  // namespace datalab::application
