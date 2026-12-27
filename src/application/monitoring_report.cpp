#include "application/monitoring_report.h"

#include "application/output_builder.h"

#include <algorithm>
#include <map>
#include <utility>

namespace datalab::application {
namespace {

using namespace domain;
using Severity = DiagnosticMessage::Severity;
using Sections = std::vector<InterpretationSection>;
using std::to_string;

constexpr char score_preview[] = "明细只显示部分行。优先保留峰值和超限行，按工作表行号排列。完整结果见逐行监控表。";
constexpr char segment_preview[] = "表格只列首尾部分。请按工作表行号核对，跨越省略区间的两行不相邻。";

struct Text {
    const char* zh;
    const char* en;
};

const std::map<std::string, Text> messages{
    {"baseline_dimensions", {"请选择 2 至 32 个数值变量。", "Select 2 to 32 numeric variables."}},
    {"baseline_count", {"有效历史行数必须大于变量数。请增加稳定的历史样本或减少变量。", "Use more complete historical rows than variables. Add stable observations or select fewer variables."}},
    {"baseline_invalid", {"基准的数值、相关矩阵或维度不正确。请重新建立基准。", "Invalid baseline values, correlation matrix or dimensions. Rebuild the baseline."}},
    {"baseline_singular", {"历史变量共线或近似共线。请移除重复或可由其他列推算的变量。", "The historical columns are singular or nearly collinear. Remove redundant variables."}},
    {"baseline_variation", {"历史列没有波动或数值超出范围。请检查单位、常数列和量程。", "A historical variable has zero variation or is out of range. Check units and constant columns."}},
    {"baseline_data", {"历史数据需要完整的有限数值。", "The baseline requires complete finite observations."}},
    {"baseline_alpha", {"单点 α 必须在 0.000001 到 0.5 之间。", "Use a per-observation alpha from 0.000001 to 0.5."}},
    {"baseline_small", {"有效历史行数不超过变量数的两倍，估计可能不稳。建议补充历史样本。", "There are at most two historical rows per variable. Collect more baseline data to improve precision."}},
    {"reference_range", {"请将基准末行设在工作表的有效行号内。", "Choose a baseline end row in the worksheet."}},
    {"reference_size", {"历史部分最多 100 万行、400 万个选中单元格。请缩小建模范围。", "Use at most one million historical rows and four million selected cells."}},
    {"reference_split", {"请在基准之后至少保留一行待测数据。整表建模请点“保存基准”。", "Leave at least one new row after the baseline. Use Save baseline to fit all rows."}},
    {"reference_conflict", {"载入基准时不再使用当前表的历史行。请重新选择基准方式。", "Select a saved baseline or a worksheet prefix. Only one source can be used."}},
    {"reference_label", {"批次或版本最多 64 个字符，请使用单行文字。", "Use a single line of at most 64 characters for the batch or version."}},
    {"reference_columns", {"请检查列名，每个变量需有唯一的名称，最长 128 个字符。", "Use a unique name of up to 128 characters for every selected variable."}},
    {"reference_order", {"当前变量与基准列名或顺序不符。请按基准顺序选择，核对单位。", "Match the baseline names and order, then verify the measurement units."}},
    {"reference_file", {"请选择有效的 DataLab T² 基准文件（版本 1，最多 128 KB）。", "Select a DataLab T² baseline file (version 1, at most 128 KB)."}},
    {"reference_checksum", {"基准内容已更改或损坏。请重新选择原文件或建立新基准。", "The saved baseline has changed or is damaged. Load the original file or fit a new baseline."}},
    {"monitor_data", {"待测区没有完整的数值行。请检查缺失值、无效值和排除设置。", "No complete numeric rows to monitor. Check missing values, invalid data and exclusions."}},
    {"monitor_size", {"单次最多监控 10 万行。可保存同一基准并分批监控。", "Monitor at most 100,000 rows per run. Save the baseline and reuse it across batches."}},
    {"monitor_range", {"T² 或上限超出可表示范围，请检查输入量程和历史波动。", "T² or the upper limit is out of range. Check measurement scale and historical variation."}},
    {"monitor_skipped", {"已分别跳过两部分中的排除行和不完整行，历史截止行保持不变。", "Excluded and incomplete rows were omitted within each partition. The historical cutoff did not move."}},
    {"shift_column", {"请选择一个测量列。可选的标签列应与测量列不同。", "Choose a measurement and, optionally, a different label column."}},
    {"shift_interval", {"指定的行范围超出了工作表，请重新设置起止行。", "The selected range exceeds the worksheet. Check the first and last rows."}},
    {"shift_length", {"最短段长至少为 2。连续有效行数需达到最短段长的两倍。", "Use at least two readings per segment and enough consecutive rows to fit two segments."}},
    {"shift_penalty", {"手动惩罚需为大于零的有限数，单位为测量单位的平方。", "Enter a finite positive penalty in squared measurement units."}},
    {"shift_missing", {"测量值缺失或无效。请核实数据或选择连续有效区间。", "A measurement is missing or invalid. Check the value or choose a continuous range."}},
    {"shift_gap", {"序列中间存在排除行。请分段运行，避免把缺口两侧拼接起来。", "An excluded row interrupts the sequence. Analyze each continuous interval separately."}},
    {"shift_size", {"单次最多分析 25 万个连续观测值。", "Use at most 250,000 consecutive observations."}},
    {"shift_range", {"段内平方和或惩罚超出可表示范围，请调整测量单位后重试。", "The residual sum of squares or penalty is out of range. Rescale the measurements."}},
    {"shift_precision", {"段内残差相对惩罚过大，无法可靠比较分段代价。请核对异常量级、最短段长和惩罚。", "Residual variation is too large relative to the penalty for reliable cost comparisons. Check extreme values, minimum length and penalty."}},
    {"shift_budget", {"候选分段计算已到保护上限，本次未输出结论。请缩小连续分析区间。", "The work limit was reached. No segmentation was reported. Use a shorter continuous interval."}},
    {"shift_resolution", {"相邻绝对差的中位数为零。已用最小非零差估计分辨率，请用手动惩罚复核。", "The median absolute increment is zero. The smallest nonzero increment estimates resolution. Check sensitivity with a manual penalty."}},
};

std::string boundaries(const MeanShiftFacts& f)
{
    std::string rows;
    for (std::size_t i = 0; i < std::min<std::size_t>(f.starts.size(), 5); ++i) {
        if (i) rows += ", ";
        rows += to_string(f.starts[i] - 1) + " → " + to_string(f.starts[i]);
    }
    if (f.starts.size() > 5) rows += " …";
    return rows;
}

Sections t2_text(const HistoricalT2Facts& f, bool en)
{
    const auto alarms = to_string(f.alarm_count) + " / " + to_string(f.monitored_count);
    const auto first = to_string(f.first_alarm_row);
    const auto ucl = format_number(f.upper_limit, 10);
    std::string summary = en ? alarms + " observations exceeded UCL = " + ucl + "."
                             : alarms + " 行超过控制上限 " + ucl + "。";
    if (f.alarm_count) summary += en ? " First alarm at worksheet row " + first + "."
                                    : " 首次超限在工作表第 " + first + " 行。";
    const std::string source = f.imported
        ? (en ? "Saved baseline " : "载入的基准 ") : (en ? "Historical prefix " : "表内历史基准 ");
    const auto details = source + f.model_id + "    m = " + to_string(f.history_count)
        + "    p = " + to_string(f.variable_count) + "    α = " + format_number(f.alpha, 10);
    const char* next = f.alarm_count
        ? (en ? "Check the peak row against the historical profile and review changes in equipment or material."
              : "将峰值行与历史均值逐列对比，核对设备状态和来料批次。")
        : (en ? "No upper-limit alarm was observed. Check the baseline before using it on another batch."
              : "本批没有上限报警。用于其他批次前，请确认历史条件仍适用。");
    return {{en ? "Monitoring result" : "监控结果", {summary},
              f.alarm_count ? Severity::warning : Severity::info},
            {en ? "Baseline" : "历史基准", {details}},
            {en ? "Review" : "复核建议", {next}},
            {en ? "Assumptions" : "适用条件",
             {en ? "Phase II assumes a stable, fixed baseline and independent, approximately multivariate normal observations. The nominal false alarm probability is α per point. The chance of at least one false alarm is usually higher per batch."
                 : "第二阶段假设历史过程稳定、观测独立且近似多元正态。待测行不更新基准。α 为单点名义误报概率，整批至少一次误报的概率通常更高。"}}};
}

Sections shift_text(const MeanShiftFacts& f, bool en)
{
    const auto k = to_string(f.starts.size());
    const auto rows = boundaries(f);
    const auto summary = rows.empty()
        ? std::string(en ? "No mean change detected at these settings." : "当前设置下未检出均值变点。")
        : (en ? k + (f.starts.size() == 1 ? " mean shift." : " mean shifts.")
                    + " Worksheet boundaries (last → first) " + rows
              : "检出 " + k + " 个均值变点。前段末行 → 新段首行为 " + rows);
    const auto setting = "n = " + to_string(f.observation_count)
        + "    L = " + to_string(f.minimum_length) + "    β = " + format_number(f.penalty, 10)
        + (f.automatic ? (en ? " (automatic)" : "（自动）") : (en ? " (manual)" : "（手动）"));
    return {{en ? "Detected shifts" : "分段结论", {summary, setting}},
            {en ? "Review" : "复核建议",
             {en ? "Check maintenance and changeover logs. Check autocorrelation in a stable period. Vary the penalty or minimum length to test sensitivity."
                 : "对应换型、换刀或维修记录进行核实。调整惩罚或最短段长，复核位置是否稳定。"}},
            {en ? "Scope" : "适用范围",
             {en ? "Offline analysis in worksheet order. Trends, outliers and positive autocorrelation can cause extra splits. Check stability within each segment."
                 : "按工作表顺序离线检测。趋势、离群值也可能产生分段。请在稳定时段检查自相关，正自相关可能导致过多分段。段内稳定性需另行检验。"}}};
}

Sections narrative(const OutputPage& page, bool en)
{
    Sections sections;
    if (page.facts.historical_t2) sections = t2_text(*page.facts.historical_t2, en);
    if (page.facts.mean_shift) sections = shift_text(*page.facts.mean_shift, en);
    if (page.facts.mean_shift && !page.configuration.included_rows.empty()
        && !page.plots.empty() && !page.plots.front().source_rows.empty()) {
        const auto& rows = page.plots.front().source_rows;
        sections.front().bullets.push_back((en ? "Worksheet rows analyzed " : "实际分析的工作表行号 ")
                                          + to_string(rows.front() + 1) + "–" + to_string(rows.back() + 1));
    }
    if (sections.empty()) {
        sections.push_back({en ? "Analysis unavailable" : "分析未完成", {}, Severity::error});
        if (!page.configuration.hidden_rows.empty() || !page.configuration.excluded_rows.empty())
            sections.push_back({en ? "Row selection" : "行选择", {}, Severity::info});
    }
    auto& last = sections.back();
    if (const auto& f = page.facts.historical_t2; f && (f->history_skipped || f->skipped_count)) {
        last.bullets.push_back((en ? "Omitted rows (baseline / monitored) " : "跳过行数（历史 / 监控） ")
                               + to_string(f->history_skipped) + " / " + to_string(f->skipped_count));
    }
    if (!page.configuration.hidden_rows.empty())
        last.bullets.push_back(en ? "Hidden rows remain eligible for analysis and plotting."
                                  : "隐藏行仍按相同规则参与分析和绘图。");
    if (!page.configuration.excluded_rows.empty())
        last.bullets.push_back(en ? "Excluded rows were omitted." : "分析未计入排除行。");
    for (const auto& d : page.diagnostics) {
        auto message = monitoring_message(d.code, en);
        if (!d.related_rows.empty()) {
            const auto row = to_string(d.related_rows.front() + 1);
            message = (en ? "Row " + row + ". " : "第 " + row + " 行，") + message;
        }
        if (page.facts.historical_t2 || page.facts.mean_shift)
            sections.push_back({en ? "Data quality" : "数据质量", {message}, d.severity});
        else
            sections.front().bullets.push_back(message);
    }
    return sections;
}

void translate(std::string& generated)
{
    static const std::map<std::string, std::string> text{
        {"历史基准监控 T²", "Historical T² monitoring"}, {"均值变点检测", "Mean shift detection"},
        {"基准与监控结果", "Baseline and monitoring results"}, {"项目", "Item"}, {"结果", "Result"},
        {"基准编号", "Baseline ID"}, {"批次或版本", "Batch or version"},
        {"历史有效行数", "Baseline rows"}, {"历史跳过行数", "Omitted baseline rows"},
        {"监控有效行数", "Monitored rows"}, {"监控跳过行数", "Omitted new rows"},
        {"单点 α", "Per-observation alpha"}, {"控制上限 UCL", "Upper limit (UCL)"},
        {"超限行数", "Alarms"}, {"峰值所在行", "Peak row"}, {"最大 T²", "Maximum T²"},
        {"最大 T² 行与历史基准对比", "Peak T² observation vs baseline"},
        {"变量", "Variable"}, {"基准均值", "Baseline mean"}, {"基准标准差", "Baseline SD"},
        {"峰值行实测", "Peak row value"}, {"偏离量 (σ)", "Deviation (SD)"},
        {"逐行监控", "Observation scores"}, {"工作表行号", "Worksheet row"}, {"判定", "Status"},
        {"超限", "Above UCL"}, {"限内", "Within limit"}, {"固定基准 T² 监控图", "Fixed-baseline T² chart"},
        {"各段统计", "Segment statistics"}, {"段", "Segment"}, {"起始行", "Start row"},
        {"结束行", "End row"}, {"样本量", "Count"}, {"均值", "Mean"}, {"样本标准差", "Sample SD"},
        {"变点前后对比", "Changes between segments"}, {"前段末行", "Previous end"},
        {"新段首行", "New start"}, {"前段均值", "Previous mean"}, {"新段均值", "New mean"},
        {"均值变化", "Mean shift"}, {"新段首行标签", "New start label"},
        {"观测值与分段均值", "Observations and segment means"}, {"分段均值", "Segment mean"},
        {"T² 有符号贡献", "Signed T² contribution"},
        {"贡献按 zᵢ(R⁻¹z)ᵢ 计算，未取整的贡献之和为峰值 T²。相关性可产生负贡献，不能据此认定根因。",
         "Unrounded zᵢ(R⁻¹z)ᵢ contributions sum to peak T². Correlation can yield negative terms. These do not establish causality."},
        {"按未取整的 T² 严格大于 UCL 判定超限。", "An alarm requires unrounded T² strictly above the UCL."},
        {score_preview, "Partial detail in worksheet order. The peak and alarms take priority. See Observation scores for all rows."},
        {segment_preview, "Only the beginning and end are shown. Rows across an omitted interval are not adjacent."},
        {"起始行和结束行都计入该段。样本标准差使用段内自由度 n−1。", "Both endpoints are inclusive. Each sample SD uses n−1 degrees of freedom."}
    };
    const auto it = text.find(generated);
    if (it != text.end()) generated = it->second;
}

void translate_table(StatisticTable& t)
{
    // Variable names, user labels and measurement values must remain verbatim.
    for (auto& row : t.rows) {
        if (t.title == "基准与监控结果" && row.size() == 2) translate(row[0]);
        if (t.title == "逐行监控" && row.size() == 4) translate(row[3]);
    }
    for (auto& h : t.headers) translate(h);
    for (auto& note : t.footnotes) translate(note);
    translate(t.title);
}

bool monitoring_page(const OutputPage& page)
{
    return page.analysis_command_id == "historical_t2" || page.analysis_command_id == "mean_shift_pelt";
}

std::vector<std::size_t> priority_rows(const std::vector<double>& scores, double upper,
                                       std::size_t limit)
{
    // A long in-control prefix must not hide the alarms reported on the cover.
    const auto peak = std::size_t(std::max_element(scores.begin(), scores.end()) - scores.begin());
    std::vector<std::size_t> rows{peak};
    rows.reserve(limit);
    for (std::size_t i = 0; i < scores.size() && rows.size() < limit; ++i) {
        if (i != peak && scores[i] > upper) rows.push_back(i);
    }
    for (std::size_t i = 0; i < scores.size() && rows.size() < limit; ++i) {
        if (i != peak && scores[i] <= upper) rows.push_back(i);
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

}  // namespace

std::optional<StatisticTable> monitoring_preview(const OutputPage& page, const StatisticTable& table,
                                                 std::size_t limit)
{
    const auto n = table.rows.size();
    if (!limit || n <= limit) return {};
    std::vector<std::size_t> indices;
    const char* note = nullptr;
    if (page.facts.historical_t2 && table.title == "逐行监控" && !page.plots.empty()) {
        const auto& plot = page.plots.front();
        if (plot.values.size() != n || plot.source_rows.size() != n || table.row_ids.size() != n
            || !std::equal(plot.source_rows.begin(), plot.source_rows.end(), table.row_ids.begin())) return {};
        indices = priority_rows(plot.values, page.facts.historical_t2->upper_limit, limit);
        note = score_preview;
    } else if (page.facts.mean_shift && (table.title == "变点前后对比" || table.title == "各段统计")
               && limit >= 2) {
        for (std::size_t i = 0; i < limit; ++i)
            indices.push_back(i < (limit + 1) / 2 ? i : n - limit + i);
        note = segment_preview;
    } else {
        return {};
    }
    StatisticTable out;
    out.title = table.title;
    out.headers = table.headers;
    out.column_kinds = table.column_kinds;
    out.footnotes = table.footnotes;
    out.footnotes.push_back(note);
    for (auto i : indices) {
        out.rows.push_back(table.rows[i]);
        if (i < table.row_ids.size()) out.row_ids.push_back(table.row_ids[i]);
        if (i < table.rule_ids.size()) out.rule_ids.push_back(table.rule_ids[i]);
    }
    return out;
}

std::string monitoring_message(const std::string& code, bool english)
{
    const auto it = messages.find(code);
    if (it == messages.end()) return code;
    return english ? it->second.en : it->second.zh;
}

bool describe_monitoring(OutputPage& page)
{
    if (!monitoring_page(page)) return false;
    page.interpretation = narrative(page, false);
    return true;
}

bool localize_monitoring(ReportPageView& view)
{
    if (!monitoring_page(view.source_page)) return false;
    translate(view.source_page.title);
    if (!view.visible_interpretation.empty()) view.visible_interpretation = narrative(view.source_page, true);
    for (auto& d : view.visible_diagnostics) {
        d.message = monitoring_message(d.code, true);
        if (!d.related_rows.empty()) d.message = "Row " + to_string(d.related_rows.front() + 1)
            + ". " + d.message;
    }
    for (auto& t : view.visible_tables) translate_table(t);
    for (auto& plot : view.visible_plots) {
        translate(plot.title);
        translate(plot.x_axis_title);
        for (auto& s : plot.series) translate(s.label);
    }
    return true;
}

}  // namespace datalab::application
