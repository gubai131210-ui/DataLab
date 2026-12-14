#include "domain/statistics/best_subsets_regression.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace datalab::domain::statistics {
namespace {

constexpr std::size_t kMaxCandidatePredictors = 15;

std::vector<std::vector<double>> subset_predictors(
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::size_t>& indices)
{
    std::vector<std::vector<double>> out;
    out.reserve(predictors.size());
    for (const auto& row : predictors) {
        std::vector<double> selected;
        selected.reserve(indices.size());
        for (std::size_t index : indices) {
            selected.push_back(row[index]);
        }
        out.push_back(std::move(selected));
    }
    return out;
}

std::vector<std::size_t> indices_from_mask(std::size_t mask, std::size_t candidate_count)
{
    std::vector<std::size_t> indices;
    for (std::size_t index = 0; index < candidate_count; ++index) {
        if ((mask >> index) & 1U) {
            indices.push_back(index);
        }
    }
    return indices;
}

double compute_mallows_cp(
    double sse, double full_mse, std::size_t n, std::size_t predictor_count)
{
    if (!(full_mse > 0.0) || n <= predictor_count + 1) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double p_terms = static_cast<double>(predictor_count + 1);
    return sse / full_mse - static_cast<double>(n) + 2.0 * p_terms;
}

}  // namespace

BestSubsetsRegressionResult fit_best_subsets_regression(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& predictor_labels,
    std::size_t min_predictors,
    std::size_t max_predictors,
    std::size_t models_per_size,
    double confidence_level,
    const std::vector<std::size_t>& source_rows)
{
    BestSubsetsRegressionResult result;
    result.min_predictors = min_predictors;
    result.models_per_size = std::max<std::size_t>(1, std::min<std::size_t>(models_per_size, 5));
    if (response.size() < 4 || predictors.size() != response.size()
        || predictors.empty() || predictors.front().size() < 1
        || predictor_labels.size() != predictors.front().size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "best_subsets_invalid",
            "Best Subsets 需要 ≥4 观测与 ≥1 候选预测变量。"});
        return result;
    }
    const std::size_t p = predictors.front().size();
    const auto finite = [](double value) { return std::isfinite(value); };
    if (!(confidence_level > 0.0 && confidence_level < 1.0)
        || !std::all_of(response.begin(), response.end(), finite)
        || std::any_of(predictors.begin(), predictors.end(), [&](const auto& row) {
            return row.size() != p || !std::all_of(row.begin(), row.end(), finite);
        })) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "best_subsets_invalid_data",
            "请检查置信水平、预测矩阵的列数和数值是否有效。"});
        return result;
    }
    if (std::all_of(response.begin(), response.end(),
                    [&](double y) { return y == response.front(); })) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "best_subsets_constant_response",
            "响应列没有变异，无法用 R² 比较候选模型。"});
        return result;
    }
    if (p > kMaxCandidatePredictors) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "best_subsets_too_many",
            "候选预测变量超过 15；请减少变量或改用逐步回归。"});
        return result;
    }
    if (min_predictors == 0) {
        min_predictors = 1;
    }
    if (max_predictors == 0 || max_predictors > p) {
        max_predictors = p;
    }
    if (min_predictors > max_predictors) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "best_subsets_range",
            "最小预测变量数不能大于最大预测变量数。"});
        return result;
    }
    if (max_predictors + 1 >= response.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "best_subsets_df",
            "观测数不足以拟合最大规模模型。"});
        return result;
    }

    result.observation_count = response.size();
    result.candidate_count = p;
    result.max_predictors = max_predictors;

    result.min_predictors = min_predictors;
    const auto usable = [&](const RegressionResult& fit) {
        return fit.observations.size() == response.size()
            && fit.coefficients.size() == fit.predictor_count + 1
            && std::isfinite(fit.r_squared) && std::isfinite(fit.adjusted_r_squared)
            && std::isfinite(fit.residual_standard_deviation)
            && std::isfinite(fit.error_sum_of_squares)
            && std::none_of(fit.diagnostics.begin(), fit.diagnostics.end(), [](const auto& msg) {
                return msg.severity == DiagnosticMessage::Severity::error;
            });
    };
    const RegressionResult full_model = fit_linear_regression(
        response, predictors, predictor_labels, confidence_level, source_rows);
    // Mallows' Cp requires a valid independent estimate of error variance.
    const double noise_floor = 64.0 * std::numeric_limits<double>::epsilon();
    if (response.size() > p + 1 && usable(full_model)
        && full_model.error_mean_square > 0.0 && std::isfinite(full_model.error_mean_square)
        && full_model.error_sum_of_squares > noise_floor * noise_floor * full_model.total_sum_of_squares) {
        result.full_model_mse = full_model.error_mean_square;
    } else {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "best_subsets_cp_unavailable",
            "全模型秩亏、误差自由度不足或残差接近零，无法可靠计算 Mallows Cp。"});
    }
    std::size_t skipped = 0;
    std::vector<std::vector<BestSubsetsModelSummary>> by_size(max_predictors + 1);
    const std::size_t subset_count = (1U << p) - 1U;
    for (std::size_t mask = 1; mask <= subset_count; ++mask) {
        const std::vector<std::size_t> indices = indices_from_mask(mask, p);
        if (indices.size() < min_predictors || indices.size() > max_predictors) {
            continue;
        }
        if (indices.size() + 1 >= response.size()) {
            continue;
        }
        std::vector<std::string> labels;
        for (std::size_t index : indices) {
            labels.push_back(predictor_labels[index]);
        }
        RegressionResult subset;
        if (indices.size() < p) {
            subset = fit_linear_regression(response, subset_predictors(predictors, indices),
                                           labels, confidence_level, source_rows);
        }
        const auto& fit = indices.size() == p ? full_model : subset;
        if (!usable(fit)) {
            ++skipped;
            continue;
        }
        BestSubsetsModelSummary summary;
        summary.predictor_count = indices.size();
        summary.predictors_in_model.assign(p, false);
        summary.term_labels = labels;
        for (std::size_t index : indices) {
            summary.predictors_in_model[index] = true;
        }
        summary.r_squared = fit.r_squared;
        summary.adjusted_r_squared = fit.adjusted_r_squared;
        summary.s = fit.residual_standard_deviation;
        summary.predicted_r_squared = fit.predicted_r_squared;
        summary.mallows_cp = compute_mallows_cp(
            fit.error_sum_of_squares, result.full_model_mse.value_or(0.0),
            response.size(), indices.size());
        // Keep at most five models per size. Equal scores retain enumeration order.
        auto& bucket = by_size[indices.size()];
        const auto position = std::find_if(bucket.begin(), bucket.end(), [&](const auto& other) {
            return summary.r_squared > other.r_squared;
        });
        if (position != bucket.end() || bucket.size() < result.models_per_size) {
            bucket.insert(position, std::move(summary));
            if (bucket.size() > result.models_per_size) {
                bucket.pop_back();
            }
        }
    }
    if (skipped > 0) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "best_subsets_skipped",
            "已跳过 " + std::to_string(skipped) + " 个秩亏或无法估计的子集模型。"});
    }
    for (auto& bucket : by_size) {
        for (auto& model : bucket) {
            result.model_summaries.push_back(std::move(model));
        }
    }

    if (result.model_summaries.empty()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "best_subsets_empty",
            "未找到满足条件的子集模型。"});
        return result;
    }

    result.best_overall = *std::max_element(
        result.model_summaries.begin(), result.model_summaries.end(),
        [](const BestSubsetsModelSummary& left, const BestSubsetsModelSummary& right) {
            return left.r_squared < right.r_squared;
        });
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "best_subsets_scope",
        "子集枚举（非 Hamiltonian Walk）；formula_reference；非 Minitab golden。"});
    return result;
}

}  // namespace datalab::domain::statistics
