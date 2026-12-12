#include "application/chart_pages.h"

#include "application/column_assembly.h"
#include "application/output_builder.h"
#include "domain/column_extract.h"

#include <algorithm>
#include <numeric>
#include <unordered_set>

namespace datalab::application {

namespace {

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;
using datalab::domain::ExtractedNumericColumn;
using datalab::domain::OutputPage;
using datalab::domain::PlotSpec;
using datalab::domain::StatisticTable;
using datalab::domain::extract_numeric_column;
using datalab::domain::extract_text_column;
using datalab::domain::is_missing_cell;
using datalab::domain::parse_finite_number;

void append_dropped_rows_diagnostic(
    OutputPage& page,
    const AttributeChartData& data,
    const std::string& count_header,
    const std::string& denominator_header)
{
    if (data.dropped_row_count == 0) {
        return;
    }
    page.diagnostics.push_back({
        datalab::domain::DiagnosticMessage::Severity::info, "incomplete_rows_dropped",
        "有 " + std::to_string(data.dropped_row_count) + " 行的“" + count_header + "”或“"
            + denominator_header + "”缺失或不是数值，已整行剔除；两列按原始行配对。"});
}

}  // namespace

EstimationPhase resolve_estimation_phase(
    const AnalysisConfiguration& configuration,
    std::size_t point_count,
    std::size_t minimum_count,
    const std::string& unit,
    bool fully_historical)
{
    EstimationPhase phase;
    if (!configuration.control.estimation_point_count.has_value()) {
        return phase;
    }
    const std::size_t requested = *configuration.control.estimation_point_count;
    const std::string option = "“用前 k 个" + unit + "估计”";
    if (configuration.control.stage_column.has_value()) {
        phase.error = option + "不能和阶段列同时使用：指定阶段列时，各阶段分别估计自己的控制限。";
        return phase;
    }
    if (requested < minimum_count) {
        phase.error = option + "的 k 至少为 " + std::to_string(minimum_count) + "。";
        return phase;
    }
    if (fully_historical) {
        phase.diagnostics.push_back({
            datalab::domain::DiagnosticMessage::Severity::info, "estimation_count_ignored",
            "已指定历史均值和历史 Sigma，控制限不从数据估计，" + option + "没有起作用。"});
        return phase;
    }
    if (requested >= point_count) {
        phase.diagnostics.push_back({
            datalab::domain::DiagnosticMessage::Severity::info, "estimation_count_covers_all",
            "k = " + std::to_string(requested) + " 不小于" + unit + "数 "
                + std::to_string(point_count) + "，全部" + unit + "都参与估计，没有监控阶段。"});
        return phase;
    }
    phase.estimation_count = requested;
    return phase;
}

std::vector<std::string> estimation_phase_labels(
    std::size_t point_count, std::size_t estimation_count)
{
    std::vector<std::string> labels(point_count, "监控");
    std::fill_n(labels.begin(), std::min(point_count, estimation_count), std::string("估计"));
    return labels;
}

std::size_t monitoring_signal_count(
    std::size_t estimation_count,
    const datalab::domain::statistics::ControlChartResult& primary,
    const datalab::domain::statistics::ControlChartResult* secondary)
{
    std::unordered_set<std::size_t> signals;
    for (const std::size_t index : primary.test1_points) {
        if (index >= estimation_count) {
            signals.insert(index);
        }
    }
    if (secondary != nullptr) {
        for (const std::size_t index : secondary->test1_points) {
            if (index >= estimation_count) {
                signals.insert(index);
            }
        }
    }
    return signals.size();
}

void append_estimation_phase_summary(
    StatisticTable& parameters,
    datalab::domain::SpcFacts& facts,
    std::size_t estimation_count,
    std::size_t point_count,
    std::size_t monitoring_signals,
    std::size_t monitoring_rule_signals,
    const std::string& unit)
{
    if (estimation_count == 0 || estimation_count >= point_count) {
        return;
    }
    parameters.rows.push_back({
        "估计用" + unit + "数",
        std::to_string(estimation_count) + "（第 1–" + std::to_string(estimation_count) + " 个）"});
    parameters.rows.push_back({
        "监控阶段" + unit + "数",
        std::to_string(point_count - estimation_count) + "（第 "
            + std::to_string(estimation_count + 1) + "–" + std::to_string(point_count) + " 个）"});
    parameters.rows.push_back({
        "监控阶段「单点超出 3σ 控制限」触发点数", std::to_string(monitoring_signals)});
    facts.estimation_point_count = estimation_count;
    parameters.rows.push_back({
        "监控阶段任一已启用规则的触发点数", std::to_string(monitoring_rule_signals)});
    facts.monitoring_out_of_control_count = monitoring_signals;
    facts.monitoring_special_cause_count = monitoring_rule_signals;
}

std::size_t monitoring_rule_signal_count(
    std::size_t estimation_count,
    const datalab::domain::statistics::ControlChartResult& primary,
    const datalab::domain::statistics::ControlChartResult* secondary)
{
    std::unordered_set<std::size_t> signals;
    for (const datalab::domain::statistics::ControlChartResult* chart : {&primary, secondary}) {
        if (chart == nullptr) {
            continue;
        }
        for (const std::vector<std::size_t>& points : chart->special_cause_points) {
            for (const std::size_t index : points) {
                if (index >= estimation_count) {
                    signals.insert(index);
                }
            }
        }
    }
    return signals.size();
}

std::optional<AttributeChartData> assemble_paired_attribute_counts(
    const DataTable& table,
    std::size_t count_column,
    std::size_t denominator_column,
    const std::vector<std::size_t>& excluded_rows,
    const std::string& invalid_message,
    std::string& error)
{
    const std::unordered_set<std::size_t> excluded(excluded_rows.cbegin(), excluded_rows.cend());
    static const std::string kEmptyCell;
    std::vector<double> counts;
    std::vector<double> denominators;
    AttributeChartData data;
    for (std::size_t row_index = 0; row_index < table.rows.size(); ++row_index) {
        if (excluded.count(row_index) != 0) {
            continue;
        }
        const auto& row = table.rows[row_index];
        const std::string& count_cell = count_column < row.size() ? row[count_column] : kEmptyCell;
        const std::string& denominator_cell =
            denominator_column < row.size() ? row[denominator_column] : kEmptyCell;
        const bool count_missing = is_missing_cell(count_cell);
        const bool denominator_missing = is_missing_cell(denominator_cell);
        if (count_missing && denominator_missing) {
            continue;
        }
        double count = 0.0;
        double denominator = 0.0;
        if (count_missing || denominator_missing
            || !parse_finite_number(count_cell, count)
            || !parse_finite_number(denominator_cell, denominator)) {
            ++data.dropped_row_count;
            continue;
        }
        counts.push_back(count);
        denominators.push_back(denominator);
        data.source_rows.push_back(row_index);
    }
    if (!append_nonnegative_counts(counts, data.counts)
        || !append_nonnegative_counts(denominators, data.denominators)) {
        error = invalid_message;
        return std::nullopt;
    }
    return data;
}

OutputPage subgroup_dual_chart_page(
    const DataTable& table,
    const AnalysisConfiguration& configuration,
    const DualSubgroupChartSpec& spec)
{
    const ExtractedNumericColumn extracted =
        extract_numeric_column(table, first_variable(configuration), configuration.excluded_rows);
    std::string subgroup_error;
    // 子组大小可以不等：缺失、非数值或被排除的单元格只让所在子组变小。
    const auto input = build_unequal_subgroups(table, extracted, configuration, subgroup_error);
    if (!input.has_value()) {
        return error_page(spec.title, spec.method_name, subgroup_error);
    }
    const std::vector<std::vector<double>>& subgroups = input->values;
    if (spec.validate && !spec.validate(subgroups).empty()) {
        return error_page(spec.title, spec.method_name, spec.validate(subgroups));
    }
    const auto special_causes =
        datalab::domain::statistics::special_cause_selection_from_configuration(
            configuration.control.enabled_special_cause_tests,
            configuration.control.special_cause_rule_policy);
    std::vector<std::string> stages;
    if (configuration.control.stage_column.has_value()) {
        const std::vector<std::string> stage_values = extract_text_column(
            table, *configuration.control.stage_column);
        for (const auto& rows : input->source_rows) {
            const std::size_t row = rows.front();
            const std::string stage = row < stage_values.size() ? stage_values[row] : "";
            if (is_missing_cell(stage)) {
                return error_page(spec.title, spec.method_name,
                                  "阶段列存在缺失标签，请补齐原始数据。");
            }
            stages.push_back(stage);
        }
    }
    datalab::domain::statistics::SubgroupChartOptions options;
    options.special_causes = special_causes;
    options.historical_mean = configuration.control.historical_center;
    options.historical_sigma = configuration.control.historical_sigma;
    options.phase_labels = stages;
    const EstimationPhase estimation = resolve_estimation_phase(
        configuration, subgroups.size(), 1, "子组",
        options.historical_mean.has_value() && options.historical_sigma.has_value());
    if (!estimation.error.empty()) {
        return error_page(spec.title, spec.method_name, estimation.error);
    }
    options.estimation_subgroup_count = estimation.estimation_count;
    auto dual = spec.compute(subgroups, options);
    if (dual.primary.plotted_values.empty()) {
        std::string message = "无法计算" + spec.title + "。";
        for (const auto& diagnostic : dual.diagnostics) {
            if (diagnostic.severity == datalab::domain::DiagnosticMessage::Severity::error) {
                message = diagnostic.message;
                break;
            }
        }
        OutputPage failure = error_page(spec.title, spec.method_name, message);
        failure.diagnostics.insert(
            failure.diagnostics.end(), dual.diagnostics.cbegin(), dual.diagnostics.cend());
        return failure;
    }
    OutputPage page;
    page.id = new_id(spec.id_prefix);
    page.title = spec.title;
    page.method_name = spec.method_name;
    page.configuration = configuration;
    page.diagnostics = dual.diagnostics;
    page.diagnostics.insert(
        page.diagnostics.end(), estimation.diagnostics.cbegin(), estimation.diagnostics.cend());
    if (input->incomplete_count > 0) {
        page.diagnostics.push_back({
            datalab::domain::DiagnosticMessage::Severity::info, "incomplete_subgroups",
            "有 " + std::to_string(input->incomplete_count)
                + " 个子组因缺失、非数值或被排除的单元格而少于设定的子组大小；"
                  "子组按原始行位置划分，控制限按各子组的实际大小计算。"});
    }
    page.diagnostics.insert(
        page.diagnostics.end(), dual.primary.diagnostics.begin(), dual.primary.diagnostics.end());
    page.diagnostics.insert(
        page.diagnostics.end(), dual.secondary.diagnostics.begin(), dual.secondary.diagnostics.end());
    page.parameter_summary = "变量: " + extracted.name
        + (spec.use_config_subgroup_size_in_summary
            ? "    子组大小 = " + std::to_string(configuration.control.subgroup_size.value_or(5))
            : "    子组数 = " + std::to_string(subgroups.size()))
        + "    σ = " + spec.sigma_expression + " = " + format_number(dual.sigma)
        + (estimation.estimation_count > 0
            ? "    估计 = 前 " + std::to_string(estimation.estimation_count) + " 个子组"
            : "");
    StatisticTable table_out;
    table_out.title = spec.parameter_table_title;
    table_out.headers = {"指标", "数值"};
    table_out.rows = {
        {"子组数", std::to_string(subgroups.size())},
        {"X̄", format_number(dual.primary.center_line.empty() ? 0.0 : dual.primary.center_line.front())},
        {spec.sigma_label, format_number(dual.average_moving_range)},
        {"σ (within)", format_number(dual.sigma)},
        {"Xbar「单点超出 3σ 控制限」触发点数", std::to_string(dual.primary.test1_points.size())},
        {spec.secondary_short + "「单点超出 3σ 控制限」触发点数",
         std::to_string(dual.secondary.test1_points.size())},
        {"规则策略", configuration.control.special_cause_rule_policy == "explicit"
            ? "用户指定"
            : (configuration.control.special_cause_rule_policy == "minitab_like"
                   || configuration.control.special_cause_rule_policy == "default_minitab_like"
                   ? "minitab_like（仅「单点超出 3σ 控制限」）"
                   : "all_applicable（全部适用）")},
        {"Xbar 启用测试", datalab::domain::statistics::format_special_cause_tests(
            datalab::domain::statistics::resolve_special_cause_tests(
                datalab::domain::statistics::special_cause_selection_from_configuration(
                    configuration.control.enabled_special_cause_tests,
                    configuration.control.special_cause_rule_policy),
                datalab::domain::statistics::ControlChartKind::xbar))},
        {spec.secondary_short + " 适用规则", "单点超出 3σ 控制限、连续 9 点同侧、连续 6 点趋势、连续 14 点交替"}};
    if (options.historical_mean.has_value()) {
        table_out.rows.push_back({"历史均值", format_number(*options.historical_mean)});
    }
    if (options.historical_sigma.has_value()) {
        table_out.rows.push_back({"历史 σ", format_number(*options.historical_sigma)});
    }
    page.facts.spc = datalab::domain::SpcFacts{};
    append_estimation_phase_summary(
        table_out, *page.facts.spc, estimation.estimation_count, subgroups.size(),
        monitoring_signal_count(estimation.estimation_count, dual.primary, &dual.secondary),
        monitoring_rule_signal_count(estimation.estimation_count, dual.primary, &dual.secondary),
        "子组");
    page.tables.push_back(table_out);
    if (dual.stages.size() > 1) {
        StatisticTable stage_table;
        stage_table.title = "各阶段参数";
        stage_table.headers = {"阶段", "子组数", "中心线 X̄", "σ (within)"};
        for (const auto& stage : dual.stages) {
            stage_table.rows.push_back({
                stage.label, std::to_string(stage.point_count),
                format_number(stage.center), format_number(stage.sigma)});
        }
        page.tables.push_back(std::move(stage_table));
    }
    std::vector<std::size_t> subgroup_rows;
    for (std::size_t index = 0; index < subgroups.size(); ++index) {
        subgroup_rows.push_back(input->source_rows[index].front());
    }
    page.tables.push_back(subgroup_dual_point_table(
        dual.primary, dual.secondary, subgroups, subgroup_rows, input->labels,
        estimation.estimation_count > 0
            ? estimation_phase_labels(subgroups.size(), estimation.estimation_count) : stages,
        spec.subgroup_table_title, spec.secondary_short));
    dual.primary.source_rows = subgroup_rows;
    dual.secondary.source_rows = subgroup_rows;
    page.plots.push_back(control_plot("Xbar 图", "子组均值", dual.primary, subgroup_rows));
    page.plots.push_back(control_plot(
        spec.secondary_plot_title, spec.secondary_axis, dual.secondary, subgroup_rows));
    std::size_t out_of_control_union = 0;
    for (std::size_t index = 0; index < subgroups.size(); ++index) {
        const bool xbar_failed = std::find(
            dual.primary.test1_points.cbegin(), dual.primary.test1_points.cend(), index)
            != dual.primary.test1_points.cend();
        const bool secondary_failed = std::find(
            dual.secondary.test1_points.cbegin(), dual.secondary.test1_points.cend(), index)
            != dual.secondary.test1_points.cend();
        if (xbar_failed || secondary_failed) {
            ++out_of_control_union;
        }
    }
    page.facts.spc->sigma_within = dual.sigma;
    page.facts.spc->out_of_control_count = out_of_control_union;
    attach_special_cause_rules(
        *page.facts.spc,
        dual.primary,
        datalab::domain::statistics::ControlChartKind::xbar,
        special_causes);
    append_special_cause_rule_table(page, *page.facts.spc);
    return page;
}

OutputPage attribute_chart_page(
    const DataTable& table,
    const AnalysisConfiguration& configuration,
    const AttributeChartSpec& spec)
{
    std::string error;
    const auto data = spec.assemble(table, configuration, error);
    if (!data.has_value()) {
        return error_page(spec.title, spec.method_name, error);
    }
    const auto special_causes =
        datalab::domain::statistics::special_cause_selection_from_configuration(
            configuration.control.enabled_special_cause_tests,
            configuration.control.special_cause_rule_policy);
    std::vector<std::string> stages;
    if (configuration.control.stage_column.has_value()) {
        const std::vector<std::string> stage_values = extract_text_column(
            table, *configuration.control.stage_column);
        for (const std::size_t row : data->source_rows) {
            const std::string stage = row < stage_values.size() ? stage_values[row] : "";
            if (is_missing_cell(stage)) {
                return error_page(spec.title, spec.method_name,
                                  "阶段列存在缺失标签，请补齐原始数据。");
            }
            stages.push_back(stage);
        }
    }
    EstimationPhase estimation;
    if (configuration.control.estimation_point_count.has_value()) {
        if (!spec.compute_with_estimation) {
            return error_page(spec.title, spec.method_name,
                              spec.title + "不支持“用前 k 个子组估计”。");
        }
        estimation = resolve_estimation_phase(configuration, data->counts.size(), 1, "子组");
        if (!estimation.error.empty()) {
            return error_page(spec.title, spec.method_name, estimation.error);
        }
    }
    auto chart = estimation.estimation_count > 0
        ? spec.compute_with_estimation(
              data->counts, data->denominators, special_causes, estimation.estimation_count)
        : spec.compute(data->counts, data->denominators, special_causes);
    chart.source_rows = data->source_rows;
    if (!stages.empty()) {
        chart.phase_labels = stages;
        datalab::domain::statistics::apply_special_cause_tests(
            chart, datalab::domain::statistics::ControlChartKind::attribute, special_causes);
    }
    if (chart.plotted_values.empty()) {
        return error_page(spec.title, spec.method_name, chart.diagnostics.empty()
            ? spec.title + "没有可显示的数据。" : chart.diagnostics.front().message);
    }
    OutputPage page;
    page.id = new_id(spec.id_prefix);
    page.title = spec.title;
    page.method_name = spec.method_name;
    page.configuration = configuration;
    page.diagnostics = chart.diagnostics;
    page.diagnostics.insert(
        page.diagnostics.end(), estimation.diagnostics.cbegin(), estimation.diagnostics.cend());
    append_dropped_rows_diagnostic(page, *data, spec.count_header, spec.denominator_header);
    page.parameter_summary = spec.parameter_summary
        + (estimation.estimation_count > 0
            ? "    估计 = 前 " + std::to_string(estimation.estimation_count) + " 个子组"
            : "");
    StatisticTable parameters;
    parameters.title = spec.title + " 方法与参数";
    parameters.headers = {"指标", "数值"};
    const auto enabled = datalab::domain::statistics::resolve_special_cause_tests(
        special_causes,
        datalab::domain::statistics::ControlChartKind::attribute);
    parameters.rows = {
        {"有效子组数", std::to_string(chart.plotted_values.size())},
        {"规则策略", configuration.control.special_cause_rule_policy == "explicit"
            ? "用户指定"
            : (configuration.control.special_cause_rule_policy == "minitab_like"
                   || configuration.control.special_cause_rule_policy == "default_minitab_like"
                   ? "minitab_like（仅「单点超出 3σ 控制限」）"
                   : "all_applicable（全部适用）")},
        {"启用规则", datalab::domain::statistics::format_special_cause_tests(enabled)},
        {"「单点超出 3σ 控制限」触发点数", std::to_string(chart.test1_points.size())},
        {"判定口径", "特殊原因规则 beyond_control_limit…eight_beyond_1sigma；超过 kσ 使用严格大于，窗口不跨阶段或缺失断点"}};
    page.facts.spc = datalab::domain::SpcFacts{};
    append_estimation_phase_summary(
        parameters, *page.facts.spc, estimation.estimation_count, chart.plotted_values.size(),
        monitoring_signal_count(estimation.estimation_count, chart),
        monitoring_rule_signal_count(estimation.estimation_count, chart), "子组");
    page.tables.push_back(parameters);
    page.tables.push_back(attribute_chart_table(
        spec.title + "逐子组统计", data->counts, data->denominators, chart,
        spec.count_header, spec.denominator_header, spec.rate_header,
        estimation.estimation_count > 0
            ? estimation_phase_labels(chart.plotted_values.size(), estimation.estimation_count)
            : stages));
    page.plots.push_back(control_plot(spec.plot_title, spec.y_axis, chart, data->source_rows));
    page.facts.spc->out_of_control_count = chart.test1_points.size();
    attach_special_cause_rules(
        *page.facts.spc,
        chart,
        datalab::domain::statistics::ControlChartKind::attribute,
        special_causes);
    append_special_cause_rule_table(page, *page.facts.spc);
    return page;
}

OutputPage laney_chart_page(
    const DataTable& table,
    const AnalysisConfiguration& configuration,
    const LaneyChartSpec& spec)
{
    AnalysisConfiguration effective = configuration;
    if (!effective.included_rows.empty()) {
        effective.excluded_rows.clear();
        for (std::size_t row = 0; row < table.rows.size(); ++row) {
            if (std::find(effective.included_rows.cbegin(), effective.included_rows.cend(), row)
                == effective.included_rows.cend()) {
                effective.excluded_rows.push_back(row);
            }
        }
    }
    std::string error;
    const auto data = spec.assemble(table, effective, error);
    if (!data.has_value()) {
        return error_page(spec.title, spec.method_name, error);
    }
    std::vector<std::string> stages;
    if (effective.control.stage_column.has_value()) {
        const std::vector<std::string> stage_values = extract_text_column(
            table, *effective.control.stage_column);
        for (const std::size_t row : data->source_rows) {
            const std::string stage = row < stage_values.size() ? stage_values[row] : "";
            if (is_missing_cell(stage)) {
                return error_page(spec.title, spec.method_name,
                                  "阶段列存在缺失标签，请补齐原始数据。");
            }
            stages.push_back(stage);
        }
    }
    datalab::domain::statistics::LaneyChartOptions options;
    options.enabled_special_cause_tests = effective.control.enabled_special_cause_tests;
    options.special_cause_rule_policy = effective.control.special_cause_rule_policy;
    options.historical_center = effective.control.historical_center;
    options.historical_sigma_z = effective.control.historical_sigma_z;
    options.phase_labels = stages;
    auto chart = spec.compute(data->counts, data->denominators, options);
    chart.source_rows = data->source_rows;
    if (!stages.empty()) {
        chart.phase_labels = stages;
        datalab::domain::statistics::apply_special_cause_tests(
            chart, datalab::domain::statistics::ControlChartKind::laney,
            datalab::domain::statistics::special_cause_selection_from_configuration(
                effective.control.enabled_special_cause_tests,
                effective.control.special_cause_rule_policy));
    }
    if (chart.plotted_values.empty()) {
        return error_page(spec.title, spec.method_name, chart.diagnostics.empty()
            ? spec.title + "没有可显示的数据。" : chart.diagnostics.front().message);
    }
    OutputPage page;
    page.id = new_id(spec.id_prefix);
    page.title = spec.title;
    page.method_name = spec.method_name;
    page.configuration = effective;
    page.diagnostics = chart.diagnostics;
    append_dropped_rows_diagnostic(page, *data, spec.count_header, spec.denominator_header);
    const bool historical_center = effective.control.historical_center.has_value();
    const bool historical_sigma = effective.control.historical_sigma_z.has_value();
    page.parameter_summary = "分布 = " + spec.distribution_text + "    "
        + spec.center_label + " = " + format_number(chart.center_line.front())
        + (historical_center ? "（历史参数）" : "（估计）")
        + "    Sigma Z = " + format_number(chart.sigma_z)
        + (historical_sigma ? "（历史参数）" : "（估计）");
    StatisticTable parameters;
    parameters.title = spec.title + " 参数";
    parameters.headers = {"指标", "数值"};
    parameters.rows = {
        {spec.center_label, format_number(chart.center_line.front())
            + (historical_center ? "（历史参数）" : "")},
        {"Sigma Z", format_number(chart.sigma_z)
            + (historical_sigma ? "（历史参数）" : "")},
        {"MR̄(Z)", format_number(chart.moving_ranges.size() > 1
            ? std::accumulate(chart.moving_ranges.cbegin() + 1, chart.moving_ranges.cend(), 0.0)
                / static_cast<double>(chart.moving_ranges.size() - 1) : 0.0)},
        {"有效子组数", std::to_string(chart.plotted_values.size())},
        {"「单点超出 3σ 控制限」触发点数", std::to_string(chart.test1_points.size())}};
    if (spec.include_enabled_tests_row) {
        const auto enabled = datalab::domain::statistics::resolve_special_cause_tests(
            datalab::domain::statistics::special_cause_selection_from_configuration(
                effective.control.enabled_special_cause_tests,
                effective.control.special_cause_rule_policy),
            datalab::domain::statistics::ControlChartKind::laney);
        parameters.rows.push_back({"规则策略",
            effective.control.special_cause_rule_policy == "explicit"
                ? "用户指定"
                : (effective.control.special_cause_rule_policy == "minitab_like"
                       || effective.control.special_cause_rule_policy
                           == "default_minitab_like"
                       ? "minitab_like（仅「单点超出 3σ 控制限」）"
                       : "all_applicable（全部适用）")});
        parameters.rows.push_back({"启用规则",
            datalab::domain::statistics::format_special_cause_tests(enabled)});
    }
    page.tables.push_back(parameters);
    page.tables.push_back(laney_chart_table(
        data->counts, data->denominators, chart, stages,
        spec.count_header, spec.denominator_header));
    PlotSpec plot = control_plot(spec.title, spec.y_axis, chart, data->source_rows);
    plot.subtitle = "Sigma Z = " + format_number(chart.sigma_z);
    plot.sigma_z = chart.sigma_z;
    page.plots.push_back(plot);
    page.facts.spc = datalab::domain::SpcFacts{};
    page.facts.spc->sigma_z = chart.sigma_z;
    page.facts.spc->out_of_control_count = chart.test1_points.size();
    const auto laney_selection =
        datalab::domain::statistics::special_cause_selection_from_configuration(
            effective.control.enabled_special_cause_tests,
            effective.control.special_cause_rule_policy);
    attach_special_cause_rules(
        *page.facts.spc,
        chart,
        datalab::domain::statistics::ControlChartKind::laney,
        laney_selection);
    append_special_cause_rule_table(page, *page.facts.spc);
    return page;
}

}  // namespace datalab::application
