#include "application/monitoring_pages.h"

#include "application/monitoring_report.h"
#include "application/output_builder.h"

#include <QUuid>

#include <algorithm>
#include <numeric>
#include <utility>

namespace datalab::application::monitoring {
namespace {

using namespace domain;
using namespace domain::statistics;
using std::to_string;

std::string location(double x)
{
    return format_number(x, std::abs(x) >= 1e9 ? 17 : 12);
}

OutputPage page_for(const AnalysisConfiguration& c, bool historical)
{
    OutputPage page;
    page.analysis_command_id = historical ? "historical_t2" : "mean_shift_pelt";
    // Saved pages and new analyses share the navigator after a restart.
    page.id = page.analysis_command_id + "_" + QUuid::createUuid().toString(QUuid::Id128).toStdString();
    page.title = historical ? "历史基准监控 T²" : "均值变点检测";
    page.method_name = historical ? "Hotelling T² / Phase II" : "PELT / L2";
    page.configuration = c;
    page.configuration.chart_type = page.analysis_command_id;
    page.method_metadata.algorithm = page.method_name;
    page.method_metadata.estimation_method = historical ? "fixed_sample_covariance" : "mean_sse";
    page.method_metadata.missing_policy = historical ? "complete_rows_by_partition" : "reject_gaps";
    return page;
}

OutputPage finish(OutputPage page)
{
    auto& meta = page.method_metadata;
    meta.parameters = page.parameter_summary;
    for (const auto& diagnostic : page.diagnostics) meta.diagnostic_codes.push_back(diagnostic.code);
    if (!page.plots.empty()) {
        const auto& rows = page.plots.front().source_rows;
        meta.source_rows.assign(rows.begin(), rows.end());
        meta.valid_count = rows.size();
    }
    describe_monitoring(page);
    return page;
}

void warn(OutputPage& page, const std::string& code)
{
    DiagnosticMessage diagnostic;
    diagnostic.severity = DiagnosticMessage::Severity::warning;
    diagnostic.code = code;
    diagnostic.message = monitoring_message(code);
    page.diagnostics.push_back(std::move(diagnostic));
}

StatisticTable baseline_summary(const T2Reference& ref, const HistoricalT2Facts& f,
                                std::size_t peak_row)
{
    StatisticTable t;
    t.title = "基准与监控结果";
    t.headers = {"项目", "结果"};
    t.rows = {{"基准编号", f.model_id}, {"批次或版本", ref.label.empty() ? "—" : ref.label},
              {"历史有效行数", to_string(f.history_count)}, {"历史跳过行数", to_string(f.history_skipped)},
              {"监控有效行数", to_string(f.monitored_count)}, {"监控跳过行数", to_string(f.skipped_count)},
              {"单点 α", format_number(f.alpha, 10)}, {"控制上限 UCL", format_number(f.upper_limit, 10)},
              {"超限行数", to_string(f.alarm_count)}, {"峰值所在行", to_string(peak_row)},
              {"最大 T²", format_number(f.maximum, 10)}};
    return t;
}

StatisticTable profile(const T2Reference& ref, const std::vector<double>& peak,
                       const std::vector<double>& contributions)
{
    StatisticTable t;
    t.title = "最大 T² 行与历史基准对比";
    t.headers = {"变量", "基准均值", "基准标准差", "峰值行实测", "偏离量 (σ)", "T² 有符号贡献"};
    const auto& model = ref.model;
    for (std::size_t i = 0; i < peak.size(); ++i) {
        const auto z = static_cast<double>(((static_cast<long double>(peak[i]) - model.means[i])
                                            - model.mean_corrections[i]) / model.scales[i]);
        t.rows.push_back({ref.columns[i], location(model.means[i]),
                          format_number(model.scales[i], 10), location(peak[i]),
                          format_number(z, 8), format_number(contributions[i], 12)});
    }
    t.footnotes = {"贡献按 zᵢ(R⁻¹z)ᵢ 计算，未取整的贡献之和为峰值 T²。相关性可产生负贡献，不能据此认定根因。"};
    return t;
}

StatisticTable point_scores(const HistoricalT2Result& result, const std::vector<std::size_t>& rows)
{
    StatisticTable points;
    points.title = "逐行监控";
    points.headers = {"工作表行号", "T²", "UCL", "判定"};
    points.column_kinds = {"row_id", "number", "number", "status"};
    points.row_ids.assign(rows.begin(), rows.end());
    points.rows.reserve(rows.size());
    const auto limit = format_number(result.upper_limit, 10);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto x = result.scores[i];
        points.rows.push_back({to_string(rows[i] + 1), format_number(x, 10), limit,
                               x > result.upper_limit ? "超限" : "限内"});
    }
    points.footnotes = {"按未取整的 T² 严格大于 UCL 判定超限。"};
    return points;
}

PlotSpec monitor_plot(HistoricalT2Result result, std::vector<std::size_t> rows)
{
    PlotSpec plot;
    plot.kind = PlotKind::control;
    plot.title = "固定基准 T² 监控图";
    plot.x_axis_title = "工作表行号";
    plot.y_axis_title = "T²";
    plot.y_min = 0.0;
    plot.center_style.visible = false;
    plot.lower_style.visible = false;
    plot.upper_style.line_width = 1.8;
    plot.upper.assign(rows.size(), result.upper_limit);
    plot.x_values.reserve(rows.size());
    for (auto row : rows) plot.x_values.push_back(static_cast<double>(row + 1));
    plot.values = std::move(result.scores);
    plot.source_rows = std::move(rows);
    return plot;
}

void add_limit_trace(OutputPage& page, const HistoricalT2Facts& f)
{
    ComputationTrace trace;
    trace.command_id = trace.formula_id = page.analysis_command_id;
    trace.title = "第二阶段单侧控制上限";
    trace.plain_formula = "UCL = p(m+1)(m-1) F(1-α, p, m-p) / [m(m-p)]";
    const auto m = to_string(f.history_count), p = to_string(f.variable_count);
    const auto alpha = format_number(f.alpha, 10);
    trace.bindings = {{"m", "历史有效行数", m, "input"}, {"p", "变量数", p, "input"},
                      {"α", "单点显著性水平", alpha, "input"}};
    trace.result_symbol = "UCL";
    trace.result_value = format_number(f.upper_limit, 12);
    trace.substituted_text = "m = " + m + ", p = " + p + ", α = " + alpha
        + ", df = (" + p + ", " + to_string(f.history_count - f.variable_count)
        + ") → UCL = " + trace.result_value;
    trace.primary_url = "https://www.itl.nist.gov/div898/software/dataplot/refman1/auxillar/hotell.htm";
    page.computation_traces.push_back(std::move(trace));
}

StatisticTable segment_summary(const MeanShiftResult& result, std::size_t first)
{
    StatisticTable table;
    table.title = "各段统计";
    table.headers = {"段", "起始行", "结束行", "样本量", "均值", "样本标准差"};
    table.column_kinds = {"number", "row_id", "row_id", "number", "number", "number"};
    for (const auto& s : result.segments) {
        table.row_ids.push_back(first + s.begin);
        table.rows.push_back({to_string(table.rows.size() + 1), to_string(first + s.begin + 1),
            to_string(first + s.end), to_string(s.end - s.begin),
            location(s.mean), format_number(s.sample_sd, 10)});
    }
    table.footnotes = {"起始行和结束行都计入该段。样本标准差使用段内自由度 n−1。"};
    return table;
}

std::string annotation(const DataTable& table, std::size_t row, std::size_t col)
{
    if (col >= table.rows[row].size() || table.rows[row][col].empty()) return "—";
    return table.rows[row][col];
}

StatisticTable changes(const DataTable& table, const MeanShiftResult& result, std::size_t first,
                       std::optional<std::size_t> label)
{
    StatisticTable out;
    out.title = "变点前后对比";
    out.headers = {"前段末行", "新段首行", "前段均值", "新段均值", "均值变化"};
    if (label) out.headers.push_back("新段首行标签");
    for (std::size_t j = 1; j < result.segments.size(); ++j) {
        const auto& s = result.segments[j];
        const auto row = first + s.begin;
        const double old = result.segments[j - 1].mean;
        out.row_ids.push_back(row);
        out.rows.push_back({to_string(row), to_string(row + 1), location(old),
                            location(s.mean), format_number(s.change_from_previous, 10)});
        if (label) out.rows.back().push_back(annotation(table, row, *label));
    }
    return out;
}

PlotSpec shift_plot(const std::string& name, const MeanShiftResult& result,
                    std::vector<double> values, std::size_t first)
{
    PlotSpec plot;
    plot.kind = PlotKind::time_series;
    plot.title = "观测值与分段均值";
    plot.x_axis_title = "工作表行号";
    plot.y_axis_title = name;
    plot.value_style.color = "#3975AF";
    plot.value_style.line_width = 1.1;
    plot.value_style.point_size = 2.3;
    if (values.size() > 200) plot.value_style.point_style = PlotPointStyle::none;
    plot.source_rows.resize(values.size());
    plot.x_values.resize(values.size());
    std::iota(plot.source_rows.begin(), plot.source_rows.end(), first);
    std::iota(plot.x_values.begin(), plot.x_values.end(), static_cast<double>(first + 1));
    plot.x_min = plot.x_values.front() - 0.5;
    plot.x_max = plot.x_values.back() + 0.5;
    plot.values = std::move(values);

    PlotSeries fit;
    fit.label = "分段均值";
    fit.role = PlotSeriesRole::fitted;
    fit.style.color = "#CB510C";
    fit.line_width = fit.style.line_width = 2.5;
    // Two adjacent steps share an X coordinate halfway between actual readings.
    for (const auto& s : result.segments) {
        fit.x_values.push_back(first + s.begin + (s.begin ? 0.5 : 1.0));
        fit.x_values.push_back(first + s.end + (s.end < plot.values.size() ? 0.5 : 0.0));
        fit.values.insert(fit.values.end(), 2, s.mean);
    }
    plot.series.push_back(std::move(fit));
    return plot;
}

void add_cost_trace(OutputPage& page, const MeanShiftResult& result)
{
    ComputationTrace trace;
    trace.command_id = trace.formula_id = page.analysis_command_id;
    trace.title = "分段目标值";
    trace.plain_formula = "J = Σ SSE + β × K";
    const auto sse = format_number(result.residual_sse, 12);
    const auto penalty = format_number(result.penalty, 12);
    const auto changes = to_string(result.segments.size() - 1);
    trace.bindings = {{"Σ SSE", "段内平方和", sse, "intermediate"}, {"β", "惩罚", penalty, "input"},
                      {"K", "变点数", changes, "result"}};
    trace.result_symbol = "J";
    trace.result_value = format_number(result.objective, 12);
    trace.substituted_text = sse + " + " + penalty + " × " + changes + " = " + trace.result_value;
    trace.primary_url = "https://centre-borelli.github.io/ruptures-docs/user-guide/detection/pelt/";
    page.computation_traces.push_back(std::move(trace));
}

}  // namespace

OutputPage failed(const AnalysisConfiguration& c, bool historical, const std::string& code,
                  std::size_t row)
{
    auto page = page_for(c, historical);
    DiagnosticMessage diagnostic;
    diagnostic.severity = DiagnosticMessage::Severity::error;
    diagnostic.code = code;
    diagnostic.message = monitoring_message(code);
    if (row) {
        diagnostic.related_rows.push_back(row - 1);
        diagnostic.message = "第 " + to_string(row) + " 行，" + diagnostic.message;
    }
    page.method_metadata.not_computed_reason = code;
    page.diagnostics.push_back(std::move(diagnostic));
    return finish(std::move(page));
}

OutputPage scored(const AnalysisConfiguration& c, const T2Reference& reference,
                  const ObservationMatrix& current, HistoricalT2Result result,
                  std::vector<std::size_t> rows, std::size_t skipped)
{
    auto page = page_for(c, true);
    const auto peak = std::max_element(result.scores.begin(), result.scores.end());
    const auto index = static_cast<std::size_t>(peak - result.scores.begin());
    const auto first = std::find_if(result.scores.begin(), result.scores.end(),
        [&](double score) { return score > result.upper_limit; });
    const auto first_row = first == result.scores.end() ? 0 : rows[first - result.scores.begin()] + 1;
    HistoricalT2Facts f{reference.id, reference.model.count, reference.skipped,
        reference.columns.size(), rows.size(), skipped, result.alarms, first_row,
        c.historical_t2.alpha, result.upper_limit, *peak, !c.historical_t2.model_json.empty()};
    page.facts.historical_t2 = f;
    page.parameter_summary = "ID " + f.model_id + "    m = " + to_string(f.history_count)
        + "    p = " + to_string(f.variable_count) + "    α = " + format_number(f.alpha, 10)
        + "    UCL = " + format_number(f.upper_limit, 10)
        + (f.imported ? "    JSON" : "    1–" + to_string(c.historical_t2.history_end));
    page.method_metadata.parameter_source = f.imported ? "saved_baseline" : "history_prefix";
    page.method_metadata.missing_count = f.skipped_count;
    page.tables.push_back(baseline_summary(reference, f, rows[index] + 1));
    page.tables.push_back(profile(reference, current[index], result.peak_contributions));
    page.tables.push_back(point_scores(result, rows));
    page.plots.push_back(monitor_plot(std::move(result), std::move(rows)));
    if (f.history_skipped || f.skipped_count) warn(page, "monitor_skipped");
    if (f.history_count <= 2 * f.variable_count) warn(page, "baseline_small");
    add_limit_trace(page, f);
    return finish(std::move(page));
}

OutputPage segmented(const AnalysisConfiguration& c, const DataTable& table,
                     const MeanShiftResult& result, std::vector<double> values, std::size_t first)
{
    auto page = page_for(c, false);
    const auto& name = table.columns[c.selection.measurement_column];
    const auto label = c.selection.time_column;
    auto& f = page.facts.mean_shift.emplace();
    f.observation_count = values.size();
    f.minimum_length = c.mean_shift.minimum_length;
    f.penalty = result.penalty;
    f.automatic = !c.mean_shift.penalty;
    f.residual_sse = result.residual_sse;
    for (const auto& segment : result.segments)
        if (segment.begin) f.starts.push_back(first + segment.begin + 1);
    page.parameter_summary = name + "    n = " + to_string(values.size())
        + "    L = " + to_string(f.minimum_length) + "    β = " + format_number(f.penalty, 12)
        + (f.automatic ? " (auto)" : " (manual)") + "    J = " + format_number(result.objective, 12);
    if (label) page.parameter_summary += "    [" + table.columns[*label] + "]";
    page.method_metadata.parameter_source = f.automatic ? "auto_penalty" : "user_penalty";
    if (!f.starts.empty()) page.tables.push_back(changes(table, result, first, label));
    page.tables.push_back(segment_summary(result, first));
    page.plots.push_back(shift_plot(name, result, std::move(values), first));
    if (result.resolution_fallback) warn(page, "shift_resolution");
    add_cost_trace(page, result);
    return finish(std::move(page));
}

}  // namespace datalab::application::monitoring
