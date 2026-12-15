#include "application/regularized_regression_page.h"

#include "application/output_builder.h"
#include "domain/column_extract.h"
#include "domain/statistics/analysis_cancellation.h"
#include "domain/statistics/regularized_regression.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace datalab::application {
namespace {

using domain::DataTable;
using domain::DiagnosticMessage;
using domain::OutputPage;
using domain::StatisticTable;
using domain::column_label;
using domain::statistics::RegularizedRegressionResult;
using domain::statistics::check_analysis_cancellation;

struct Samples {
    std::vector<std::vector<double>> x;
    std::vector<double> y;
    std::vector<std::size_t> batches;
    std::vector<std::size_t> rows;
    std::size_t missing = 0;
    std::size_t group_count = 0;
};

bool valid_columns(const DataTable& table, const domain::RegularizedRegressionConfiguration& cfg)
{
    std::set<std::size_t> used;
    const auto add = [&](std::size_t c) {
        return c < table.columns.size() && used.insert(c).second;
    };
    return cfg.response_column && add(*cfg.response_column)
        && (!cfg.batch_column || add(*cfg.batch_column)) && !cfg.predictor_columns.empty()
        && std::all_of(cfg.predictor_columns.begin(), cfg.predictor_columns.end(), add);
}

Samples collect(const DataTable& table, const domain::AnalysisConfiguration& configuration)
{
    const auto& cfg = configuration.regularized_regression;
    std::vector<bool> excluded(table.rows.size());
    for (const auto index : configuration.excluded_rows) {
        if (index < excluded.size()) {
            excluded[index] = true;
        }
    }
    Samples data;
    std::map<std::string, std::size_t> groups;
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        if (i % 1024 == 0) {
            check_analysis_cancellation();
        }
        if (excluded[i]) {
            continue;
        }
        const auto& row = table.rows[i];
        const auto present = [&](std::size_t col) {
            return col < row.size() && !domain::is_missing_cell(row[col]);
        };
        double y;
        const auto response = *cfg.response_column;
        if (!present(response) || !domain::parse_finite_number(row[response], y)
            || (cfg.batch_column && !present(*cfg.batch_column))) {
            ++data.missing;
            continue;
        }
        std::vector<double> features;
        features.reserve(cfg.predictor_columns.size());
        for (const auto col : cfg.predictor_columns) {
            double value;
            if (!present(col) || !domain::parse_finite_number(row[col], value)) {
                break;
            }
            features.push_back(value);
        }
        if (features.size() != cfg.predictor_columns.size()) {
            ++data.missing;
            continue;
        }
        if (cfg.batch_column) {
            data.batches.push_back(groups.emplace(row[*cfg.batch_column], groups.size()).first->second);
        }
        data.rows.push_back(i);
        data.x.push_back(std::move(features));
        data.y.push_back(y);
    }
    data.group_count = groups.size();
    return data;
}

void append_scores(OutputPage& page, const RegularizedRegressionResult& result)
{
    StatisticTable scores;
    scores.title = "预测误差";
    scores.headers = {"数据", "行数", "RMSE", "MAE", "R²"};
    const auto add = [&](const std::string& label, const auto& s) {
        scores.rows.push_back({label, std::to_string(s.count), format_number(s.rmse, 9),
                               format_number(s.mae, 9), s.r_squared ? format_number(*s.r_squared, 9) : "*"});
    };
    add("折外验证合计", result.pooled);
    add("全量拟合", result.training);
    for (std::size_t f = 0; f < result.validation.size(); ++f) {
        add("验证折 " + std::to_string(f + 1), result.validation[f]);
    }
    scores.footnotes.push_back("折外验证合并每行唯一的留出预测。R² 以当前行集的响应均值为基准，响应无变异时显示 *。");
    page.tables.push_back(std::move(scores));

    domain::ComputationTrace tr;
    tr.command_id = page.analysis_command_id;
    tr.formula_id = "regularized_oof_rmse";
    tr.title = "折外验证 · 均方根误差";
    tr.plain_formula = "RMSE = √[Σ (nᵢ / N) × RMSEᵢ²]";
    tr.primary_url = "https://scikit-learn.org/stable/modules/generated/sklearn.metrics.root_mean_squared_error.html";
    tr.result_symbol = "RMSE";
    tr.result_value = format_number(result.pooled.rmse, 10);
    const auto n = std::to_string(result.pooled.count);
    tr.bindings.push_back({"N", "有效行数", n, "input"});
    tr.substituted_text = "√[";
    for (std::size_t i = 0; i < result.validation.size(); ++i) {
        const auto& score = result.validation[i];
        const auto rmse = format_number(score.rmse, 10);
        tr.bindings.push_back({"RMSE" + std::to_string(i + 1), "单折留出误差", rmse, "intermediate"});
        if (i > 0) {
            tr.substituted_text += " + ";
        }
        tr.substituted_text += "(" + std::to_string(score.count) + "/" + n + ") × (" + rmse + ")²";
    }
    tr.substituted_text += "] ≈ " + tr.result_value;
    page.computation_traces.push_back(std::move(tr));
}

std::string method_label(const std::string& method)
{
    return method == "ridge" ? "Ridge" : method == "lasso" ? "Lasso" : "Elastic Net";
}

void append_selection(OutputPage& page, const RegularizedRegressionResult& result)
{
    if (result.comparison.empty()) return;
    StatisticTable comparison;
    comparison.title = "模型对比与最终参数";
    comparison.headers = {"方法", "外层 RMSE", "外层 MAE", "外层 R²", "最终 λ", "L1 占比", "导出"};
    for (const auto& entry : result.comparison) {
        const auto& point = entry.full_data_choice;
        const auto& score = entry.held_out;
        comparison.rows.push_back({method_label(point.method), format_number(score.rmse, 9),
            format_number(score.mae, 9), score.r_squared ? format_number(*score.r_squared, 9) : "*",
            format_number(point.penalty, 12), format_number(point.l1_ratio, 4),
            point.method == result.chosen.method ? "选中" : ""});
    }
    comparison.footnotes = {
        "各方法共用外层留出行。每折独立调参，外层误差评价该方法的调参流程。",
        "导出模型由全量数据的内层验证选定，可能与外层误差最低的方法不同。"};
    page.tables.push_back(std::move(comparison));

    StatisticTable choices;
    choices.title = "分折选参记录";
    choices.headers = {"训练范围", "内层折数", "方法", "λ", "L1 占比", "内层 RMSE"};
    const auto add = [&](const std::string& name, const auto& point) {
        choices.rows.push_back({name, std::to_string(point.inner_folds), method_label(point.method),
            format_number(point.penalty, 12), format_number(point.l1_ratio, 4),
            format_number(point.inner_rmse, 9)});
    };
    for (std::size_t i = 0; i < result.fold_choices.size(); ++i) {
        add("外层训练折 " + std::to_string(i + 1), result.fold_choices[i]);
    }
    add("全部有效行", result.chosen);
    choices.footnotes = {
        "候选 λ 为输入值的 0.01、0.1、1、10、100 倍。弹性网络另试 L1 占比 0.25、0.5、0.75。",
        "内层合并每行留出误差，选择 RMSE 最低的组合。外层验证行不参与选参。"};
    page.tables.push_back(std::move(choices));
}

void append_coefficients(OutputPage& page, const DataTable& table,
                         const RegularizedRegressionResult& result)
{
    const auto& cfg = page.configuration.regularized_regression;
    const auto& fit = result.model;
    StatisticTable coefficients;
    coefficients.title = "全量拟合系数";
    coefficients.headers = {"变量", "原单位系数", "每个标准差的系数", "标准差", "状态"};
    coefficients.rows.push_back({"截距", format_number(fit.intercept, 15), "", "", "不惩罚"});
    for (std::size_t j = 0; j < cfg.predictor_columns.size(); ++j) {
        coefficients.rows.push_back({column_label(table, cfg.predictor_columns[j]),
            format_number(fit.coefficients[j], 15), format_number(fit.standardized[j], 12),
            format_number(fit.scales[j], 12),
            fit.scales[j] == 0 ? "常数列" : fit.standardized[j] == 0 ? "零系数" : "保留"});
    }
    coefficients.footnotes.push_back("每个训练折单独中心化并按总体标准差缩放预测列。响应保留原单位。常数列系数固定为 0。");
    coefficients.footnotes.push_back("全量求解轮数 " + std::to_string(fit.iterations)
        + "，最大 KKT 残差 " + format_number(fit.kkt_error) + "。");
    page.tables.push_back(std::move(coefficients));
}

void append_predictions(OutputPage& page, const DataTable& table, Samples& data,
                        RegularizedRegressionResult& result)
{
    const auto batch = page.configuration.regularized_regression.batch_column;
    StatisticTable errors;
    errors.title = "绝对误差最大的留出记录（最多 50 行）";
    errors.headers = {"工作表行", "验证折", "实测", "折外预测", "实测 − 预测"};
    errors.column_kinds = {"row_id", "number", "number", "number", "number"};
    if (batch) {
        errors.headers.push_back(column_label(table, *batch));
        errors.column_kinds.push_back("text");
    }
    std::vector<std::size_t> order(data.y.size());
    std::iota(order.begin(), order.end(), 0);
    const auto limit = std::min<std::size_t>(order.size(), 50);
    const auto& residuals = result.residuals;
    std::partial_sort(order.begin(), order.begin() + limit, order.end(), [&](auto i, auto j) {
        const auto a = std::abs(residuals[i]), b = std::abs(residuals[j]);
        return a == b ? i < j : a > b;
    });
    for (std::size_t rank = 0; rank < limit; ++rank) {
        const auto i = order[rank], row = data.rows[i];
        const auto id = row < table.row_ids.size() ? table.row_ids[row] : row + 1;
        // The selection callback takes zero-based source indices, not worksheet labels.
        errors.row_ids.push_back(row);
        errors.rows.push_back({std::to_string(id), std::to_string(result.fold[i] + 1),
            format_number(data.y[i], 17), format_number(result.predictions[i], 17),
            format_number(residuals[i], 10)});
        if (batch) {
            errors.rows.back().push_back(table.rows[row][*batch]);
        }
    }
    errors.footnotes.push_back("残差用中心化后的响应计算，显示值经舍入，直接相减可能略有差异。");
    page.tables.push_back(std::move(errors));
    auto& plot = page.plots.emplace_back();
    plot.kind = domain::PlotKind::scatter;
    plot.title = "实测与折外预测 · RMSE = " + format_number(result.pooled.rmse, 6);
    plot.x_axis_title = column_label(table, *page.configuration.regularized_regression.response_column);
    plot.y_axis_title = "折外预测";
    plot.x_values = std::move(data.y);
    plot.values = std::move(result.predictions);
    plot.source_rows = std::move(data.rows);
    const auto actual = std::minmax_element(plot.x_values.begin(), plot.x_values.end());
    const auto predicted = std::minmax_element(plot.values.begin(), plot.values.end());
    const auto low = std::min(*actual.first, *predicted.first);
    const auto high = std::max(*actual.second, *predicted.second);
    if (low < high) {
        auto& identity = plot.series.emplace_back();
        identity.label = "预测等于实测";
        identity.values = identity.x_values = {low, high};
        identity.style.color = "#b45309";
        identity.style.line_style = domain::PlotLineStyle::dash;
        plot.title += " · 虚线为预测等于实测";
    }
}

}  // namespace

domain::OutputPage make_regularized_regression_page(
    const DataTable& table, const domain::AnalysisConfiguration& configuration)
{
    OutputPage page;
    page.id = new_id("regularized_regression");
    page.analysis_command_id = "regularized_regression";
    page.title = "正则化回归";
    page.method_name = "Regularized Regression";
    page.configuration = configuration;
    const auto& cfg = configuration.regularized_regression;
    if (!valid_columns(table, cfg)) {
        page.diagnostics.push_back({DiagnosticMessage::Severity::error, "regularized_roles",
            "请选择响应和至少一个预测变量，列必须存在且与批次列互不重复。"});
        return page;
    }
    auto data = collect(table, configuration);
    page.method_metadata.valid_count = data.rows.size();
    page.method_metadata.missing_count = data.missing;
    if (data.missing > 0) {
        page.diagnostics.push_back({DiagnosticMessage::Severity::warning, "regularized_missing",
            "已跳过 " + std::to_string(data.missing) + " 行响应、预测值或批次缺失或无效的记录。"});
    }
    auto result = domain::statistics::regularized_regression(data.x, data.y, data.batches, cfg);
    if (!result.error.empty()) {
        page.diagnostics.push_back({DiagnosticMessage::Severity::error, "regularized_fit", result.error});
        return page;
    }
    page.method_name = method_label(result.chosen.method);
    page.title += " · " + page.method_name + " · " + column_label(table, *cfg.response_column);
    const auto mode = cfg.tuning == "compare" ? "三模型对比" : cfg.tuning == "auto" ? "单模型自动调参" : "固定参数";
    page.parameter_summary = page.method_name + "    " + mode + "    响应 " + column_label(table, *cfg.response_column)
        + "    λ = " + format_number(result.chosen.penalty, 12) + "    L1 占比 = " + format_number(result.l1_ratio)
        + "    " + std::to_string(cfg.folds) + " 折"
        + (cfg.batch_column ? " · 按 " + column_label(table, *cfg.batch_column) + " 留出 "
              + std::to_string(data.group_count) + " 个批次" : " · 固定种子打乱行");
    if (cfg.tuning != "fixed") {
        page.parameter_summary += "    中心 λ = " + format_number(cfg.penalty, 12);
    }
    auto& facts = page.facts.regularized_regression.emplace();
    facts.n = data.rows.size();
    facts.batches = data.group_count;
    facts.nonzero = std::count_if(result.model.standardized.begin(), result.model.standardized.end(),
                                  [](double value) { return value != 0; });
    facts.training_rmse = result.training.rmse;
    facts.validation_rmse = result.pooled.rmse;
    facts.validation_mae = result.pooled.mae;
    facts.validation_r_squared = result.pooled.r_squared;
    auto& model = facts.fitted_model.emplace();
    model.method = result.chosen.method;
    model.response = table.columns[*cfg.response_column];
    model.training_rows = facts.n;
    model.penalty = result.chosen.penalty;
    model.l1_ratio = result.l1_ratio;
    model.response_center = result.model.response_center;
    model.features.reserve(cfg.predictor_columns.size());
    for (std::size_t j = 0; j < cfg.predictor_columns.size(); ++j) {
        model.features.push_back({table.columns[cfg.predictor_columns[j]],
                                  result.model.feature_centers[j], result.model.coefficients[j]});
    }
    append_scores(page, result);
    append_selection(page, result);
    append_coefficients(page, table, result);
    append_predictions(page, table, data, result);
    return page;
}

}  // namespace datalab::application
