#include "application/welch_page.h"

#include "application/output_builder.h"
#include "domain/quality_diagnostics.h"
#include "domain/statistics/welch_anova.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>

namespace datalab::application {
namespace {

using Rows = std::vector<std::size_t>;
using domain::statistics::WelchAnovaResult;

std::string probability(double p)
{
    return p < 0.001 ? "<0.001" : format_number(p, 6);
}

void append_means(domain::OutputPage& page, const WelchAnovaResult& fit,
                  const std::vector<Rows>& sources, const std::string& factor,
                  const std::string& response, const std::string& level)
{
    domain::StatisticTable means;
    means.title = "组均值与权重";
    means.headers = {"组", "N", "均值", "标准差", "均值标准误", "权重 (%)",
                     level + " 下限", level + " 上限"};
    domain::PlotSpec plot;
    plot.kind = domain::PlotKind::interval;
    plot.title = "组均值与 " + level + " 个体置信区间";
    plot.x_axis_title = factor;
    plot.y_axis_title = response;
    for (std::size_t i = 0; i < fit.groups.size(); ++i) {
        const auto& g = fit.groups[i];
        const auto& s = g.summary;
        means.rows.push_back({
            s.label, std::to_string(s.count), format_number(s.mean),
            format_number(s.sample_standard_deviation), format_number(g.standard_error),
            format_number(100.0 * g.weight_fraction), format_number(g.lower), format_number(g.upper)});
        if (std::isfinite(g.lower) && std::isfinite(g.upper)) {
            plot.categories.push_back(s.label);
            plot.values.push_back(s.mean);
            plot.interval_lower.push_back(g.lower);
            plot.interval_upper.push_back(g.upper);
            plot.interval_counts.push_back(s.count);
            plot.member_source_rows.push_back(sources[i]);
        }
    }
    page.tables.push_back(std::move(means));
    if (!plot.values.empty()) {
        page.plots.push_back(std::move(plot));
    }
}

void append_pairs(domain::OutputPage& page, const WelchAnovaResult& fit,
                  const std::vector<Rows>& sources, const std::string& level)
{
    domain::StatisticTable pairs;
    pairs.title = "Games–Howell 两两比较";
    pairs.headers = {"组 A", "组 B", "均值差 (A − B)", "标准误", "DF", "q",
                     level + " 下限", level + " 上限", "调整 P 值", "显著"};
    domain::PlotSpec plot;
    plot.kind = domain::PlotKind::interval;
    plot.title = "Games–Howell 差值同时区间 (" + level + ")";
    plot.x_axis_title = "组 A − 组 B";
    plot.y_axis_title = "均值差";
    plot.target = 0.0;
    // Keep every comparison in the table. Limit the chart to a readable
    // number of labels and avoid O(N*k) copies of worksheet row numbers.
    constexpr std::size_t max_labels = 24;
    const auto row_budget = std::max<std::size_t>(1000000, 2 * fit.evidence.valid_count);
    std::vector<const domain::statistics::GamesHowellPair*> visible;
    visible.reserve(fit.pairs.size());
    std::size_t significant = 0;
    for (const auto& pair : fit.pairs) {
        const auto& first = fit.groups[pair.first].summary.label;
        const auto& second = fit.groups[pair.second].summary.label;
        significant += pair.significant ? 1 : 0;
        pairs.rows.push_back({
            first, second, format_number(pair.difference), format_number(pair.standard_error),
            format_number(pair.df, 8), format_number(pair.q), format_number(pair.lower),
            format_number(pair.upper), probability(pair.adjusted_p), pair.significant ? "是" : "否"});
        if (std::isfinite(pair.difference) && std::isfinite(pair.lower) && std::isfinite(pair.upper)) {
            visible.push_back(&pair);
        }
    }
    if (visible.size() != fit.pairs.size()) {
        page.diagnostics.push_back({domain::DiagnosticMessage::Severity::warning,
            "welch_interval_range", "部分区间端点超出可显示范围，差值图仅绘制有限区间。"});
    }
    if (visible.size() > max_labels
        || fit.groups.size() - 1 > row_budget / fit.evidence.valid_count) {
        const auto count = std::min(max_labels, visible.size());
        std::partial_sort(visible.begin(), visible.begin() + count, visible.end(),
            [](const auto* a, const auto* b) {
                if (a->adjusted_p != b->adjusted_p) {
                    return a->adjusted_p < b->adjusted_p;
                }
                return a < b;  // same contiguous result vector, original pair order
            });
        visible.resize(count);
    }
    std::size_t row_count = 0;
    for (const auto* item : visible) {
        const auto& pair = *item;
        const auto rows_needed = sources[pair.first].size() + sources[pair.second].size();
        if (rows_needed > row_budget - row_count) {
            break;
        }
        row_count += rows_needed;
        const auto& first = fit.groups[pair.first].summary.label;
        const auto& second = fit.groups[pair.second].summary.label;
        plot.categories.push_back(first + " − " + second);
        plot.values.push_back(pair.difference);
        plot.interval_lower.push_back(pair.lower);
        plot.interval_upper.push_back(pair.upper);
        const auto& a = sources[pair.first];
        const auto& b = sources[pair.second];
        auto& rows = plot.member_source_rows.emplace_back();
        rows.reserve(a.size() + b.size());
        std::merge(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(rows));
    }
    page.facts.anova->games_howell_significant_pairs = significant;
    page.tables.push_back(std::move(pairs));
    if (!plot.values.empty()) {
        if (plot.values.size() < fit.pairs.size()) {
            plot.title += " · 显示 " + std::to_string(plot.values.size())
                + " / " + std::to_string(fit.pairs.size()) + " 对";
            page.diagnostics.push_back({domain::DiagnosticMessage::Severity::info,
                "welch_pair_preview", "差值图优先展示调整 P 值较小的组对，完整结果见两两比较表。"});
        }
        page.plots.push_back(std::move(plot));
    }
}

}  // namespace

void append_welch_analysis(
    domain::OutputPage& page, const std::vector<std::vector<double>>& groups,
    const std::vector<std::string>& names, const domain::ExtractedNumericColumn& response,
    const std::vector<std::string>& row_labels, const std::string& factor_name)
{
    const auto& settings = page.configuration.inference;
    const bool compare = settings.one_way_method == "welch_games_howell";
    page.title = compare ? "Welch 单因素分析与 Games–Howell 比较" : "Welch 单因素分析";
    page.method_name = "Welch One-Way ANOVA";
    page.analysis_command_id = "one_way_anova";
    const std::string level = format_number(settings.confidence_level * 100.0) + "%";
    page.parameter_summary += "    方法 = Welch";
    if (compare) {
        page.parameter_summary += " + Games–Howell";
    }
    page.parameter_summary += "    置信水平 = " + level;
    auto fit = domain::statistics::welch_anova(groups, names, settings.confidence_level, compare);
    fit.evidence.missing_count = response.missing_count + response.invalid_count;
    fit.evidence.omitted_count = response.excluded_count;
    domain::apply_evidence(page.method_metadata, fit.evidence);
    append_diagnostics(page.diagnostics, fit.diagnostics, "");
    auto& facts = page.facts.anova.emplace();
    facts.estimable = fit.p_value.has_value();
    if (!facts.estimable) {
        return;
    }
    facts.p_value = fit.p_value;
    facts.welch_f_statistic = fit.f_statistic;
    facts.welch_denominator_df = fit.denominator_df;
    if (*fit.p_value < 1.0 - settings.confidence_level) {
        facts.significant_terms.push_back("组间");
    }
    domain::StatisticTable overall;
    overall.title = "Welch 总体检验";
    overall.headers = {"N", "组数", "分子 DF", "分母 DF", "F", "P-Value", "显著"};
    overall.rows.push_back({
        std::to_string(fit.evidence.valid_count), std::to_string(groups.size()),
        format_number(fit.numerator_df), format_number(fit.denominator_df, 8),
        format_number(fit.f_statistic), probability(*fit.p_value),
        facts.significant_terms.empty() ? "否" : "是"});
    page.tables.push_back(std::move(overall));

    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < names.size(); ++i) {
        index.emplace(names[i], i);
    }
    std::vector<Rows> sources(groups.size());
    for (const auto row : response.source_rows) {
        sources[index.at(row_labels[row])].push_back(row);
    }
    append_means(page, fit, sources, factor_name, response.name, level);
    if (!fit.pairs.empty()) {
        facts.family_confidence_level = settings.confidence_level;
        append_pairs(page, fit, sources, level);
    }
}

}  // namespace datalab::application
