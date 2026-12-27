#include "ui/monitoring_commands.h"

#include "application/monitoring_analysis.h"
#include "domain/statistics/mean_shift.h"
#include "ui/app_ui_tr.h"
#include "ui/monitoring_task.h"

#include <QRegularExpression>

#include <cmath>
#include <numeric>

namespace analysis_commands {
namespace {

using datalab::application::AnalysisIntent;
using datalab::domain::AnalysisConfiguration;
using datalab::ui::ui_tr;

InputSpec input(const char* id, const char* label, InputKind kind, const char* initial,
                std::optional<double> min = {}, std::optional<double> max = {})
{
    InputSpec s;
    s.id = QString::fromUtf8(id);
    s.label = QString::fromUtf8(label);
    s.kind = kind;
    s.placeholder = QString::fromUtf8(initial);
    s.minimum = min;
    s.maximum = max;
    return s;
}

AnalysisApplyResult invalid(const char* id, const char* text)
{
    return {false, ui_tr("请检查设置"), ui_tr(text), QString::fromUtf8(id)};
}

int integer(const AnalysisIntent& intent, const char* id)
{
    bool ok = false;
    const int n = QString::fromStdString(intent.line_text(id)).toInt(&ok);
    return ok ? n : 0;
}

AnalysisApplyResult apply_history(AnalysisConfiguration& c, const AnalysisIntent& intent)
{
    const auto columns = intent.role_indices("variables");
    if (columns.size() < 2 || columns.size() > 32)
        return invalid("variables", "请选择 2 至 32 个数值变量。");
    const auto alpha = intent.line_number("monitor_alpha");
    if (!alpha || !(*alpha >= 1e-6 && *alpha <= 0.5))
        return invalid("monitor_alpha", "单点 α 必须在 0.000001 到 0.5 之间。");
    c.analysis_name = "历史基准监控 T²";
    c.chart_type = "historical_t2";
    c.variable_columns.assign(columns.begin(), columns.end());
    auto& options = c.historical_t2;
    options = {};
    options.alpha = *alpha;
    if (intent.line_text("baseline_source") == "saved") {
        options.model_json = intent.line_text("baseline_payload");
        auto reference = datalab::application::decode_t2_reference(options.model_json);
        if (!reference.error.empty()) return invalid("baseline_source", "请先载入有效的基准文件。");
        if (columns.size() != reference.columns.size() || intent.line_text("column_mismatch") == "1")
            return invalid("variables", "请按基准中的名称和顺序选择变量，并核对单位。");
        return {};
    }
    if (intent.line_text("baseline_source") != "prefix")
        return invalid("baseline_source", "请选择基准来源。");
    const int end = integer(intent, "history_end");
    if (end <= static_cast<int>(columns.size()))
        return invalid("history_end", "历史行数必须大于变量数。");
    if (intent.inputs.count("worksheet_rows") && end >= integer(intent, "worksheet_rows"))
        return invalid("history_end", "请至少留一行待测数据。整表建模可直接保存基准。");
    options.history_end = static_cast<std::size_t>(end);
    options.label = QString::fromStdString(intent.line_text("history_label")).trimmed().toStdString();
    return {};
}

AnalysisApplyResult apply_interval(AnalysisConfiguration& c, const AnalysisIntent& intent, int length)
{
    if (!intent.inputs.count("shift_rows")) return {};
    c.included_rows.clear();
    const auto text = QString::fromStdString(intent.line_text("shift_rows")).trimmed();
    if (text.isEmpty()) return {};
    static const QRegularExpression interval(QStringLiteral(R"(^([0-9]+)\s*[-–—:：至]\s*([0-9]+)$)"));
    const auto pair = interval.match(text);
    const auto first = pair.captured(1).toUInt();
    const auto last = pair.captured(2).toUInt();
    if (!first || last < first
        || (intent.inputs.count("worksheet_rows") && last > static_cast<unsigned>(integer(intent, "worksheet_rows"))))
        return invalid("shift_rows", "请输入表内的起止行号，例如 21-80。");
    const std::size_t count = last - first + 1;
    if (count > datalab::domain::statistics::max_shift_observations)
        return invalid("shift_rows", "单次最多分析 25 万个连续观测值。");
    if (count < 2 * static_cast<std::size_t>(length))
        return invalid("shift_rows", "行范围太短，请至少保留最短段长的两倍。");
    c.included_rows.resize(count);
    std::iota(c.included_rows.begin(), c.included_rows.end(), std::size_t(first - 1));
    return {};
}

AnalysisApplyResult apply_shift(AnalysisConfiguration& c, const AnalysisIntent& intent)
{
    const int value = intent.first_role_index("value");
    const int label = intent.first_role_index("row_label");
    if (value < 0 || value == label)
        return invalid("value", "请选择测量列，标签列不得与测量列相同。");
    const int length = integer(intent, "min_segment");
    if (length < 2 || length > 125000
        || (intent.inputs.count("worksheet_rows") && length > integer(intent, "worksheet_rows") / 2))
        return invalid("min_segment", "最短段长至少为 2，且需能容纳两段。");
    const auto interval = apply_interval(c, intent, length);
    if (!interval.valid) return interval;
    c.analysis_name = "均值变点检测";
    c.chart_type = "mean_shift_pelt";
    c.selection.measurement_column = static_cast<std::size_t>(value);
    c.selection.time_column.reset();
    if (label >= 0) c.selection.time_column = static_cast<std::size_t>(label);
    c.mean_shift.minimum_length = static_cast<std::size_t>(length);
    c.mean_shift.penalty.reset();
    const auto mode = intent.line_text("penalty_mode");
    if (mode == "auto") return {};
    if (mode != "manual") return invalid("penalty_mode", "请选择惩罚方式。");
    const auto penalty = intent.line_number("shift_penalty");
    if (!penalty || !std::isfinite(*penalty) || *penalty <= 0)
        return invalid("shift_penalty", "手动惩罚须为大于零的有限数。");
    c.mean_shift.penalty = penalty;
    return {};
}

}  // namespace

AnalysisCommand historical_t2_command()
{
    auto source = input("baseline_source", "基准来源", InputKind::choice, "prefix");
    source.choices = {{"prefix", "工作表前段"}, {"saved", "已保存的基准"}};
    RoleSpec variables{"variables", "监控变量", true, false,
                       {datalab::domain::ColumnType::numeric}, 2, 32};
    return {"historical_t2", "历史基准监控 T²", "历史基准监控 T²", "控制图", "hotelling_t2",
            false, true, {variables}, {source,
                input("history_end", "基准末行", InputKind::integer, "30", 1, 1000000),
                input("history_label", "批次或版本", InputKind::text, ""),
                input("monitor_alpha", "单点 α", InputKind::number, "0.01", 0.000001, 0.5)},
            apply_history, [](const auto& t, const auto& c) {
                return run_monitoring_work(t.rows.size(), [&] {
                    return datalab::application::historical_t2_page(t, c);
                });
            }, "多元 / 稀有事件"};
}

AnalysisCommand mean_shift_command()
{
    auto mode = input("penalty_mode", "惩罚方式", InputKind::choice, "auto");
    mode.choices = {{"auto", "自动估计"}, {"manual", "手动指定"}};
    return {"mean_shift_pelt", "均值变点检测", "均值变点检测 · PELT", "统计", "trend_analysis",
            false, true,
            {{"value", "测量列", false, false, {datalab::domain::ColumnType::numeric}},
             {"row_label", "行标签", false, true}},
            {input("shift_rows", "分析行范围", InputKind::text, ""),
             input("min_segment", "最短段长", InputKind::integer, "10", 2, 125000), mode,
             input("shift_penalty", "惩罚 β", InputKind::text, "")},
            apply_shift, [](const auto& t, const auto& c) {
                return run_monitoring_work(t.rows.size(), [&] {
                    return datalab::application::mean_shift_page(t, c);
                });
            }, "时间序列"};
}

}  // namespace analysis_commands
