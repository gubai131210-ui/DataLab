#include "domain/statistics/analyze_definitive_screening.h"

#include "domain/statistics/regression.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace datalab::domain::statistics {
namespace {

std::vector<double> fit_no_intercept_fitted(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& predictors)
{
    const std::size_t n = response.size();
    const std::size_t p = predictors.empty() ? 0 : predictors[0].size();
    std::vector<double> fitted(n, 0.0);
    if (n == 0 || p == 0) {
        return fitted;
    }
    // OLS without intercept: beta = (X'X)^{-1} X'y (narrow toy implementation).
    std::vector<std::vector<double>> xtx(p, std::vector<double>(p, 0.0));
    std::vector<double> xty(p, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < p; ++j) {
            xty[j] += predictors[i][j] * response[i];
            for (std::size_t k = 0; k < p; ++k) {
                xtx[j][k] += predictors[i][j] * predictors[i][k];
            }
        }
    }
    // Gaussian elimination for beta.
    std::vector<std::vector<double>> aug(p, std::vector<double>(p + 1, 0.0));
    for (std::size_t i = 0; i < p; ++i) {
        for (std::size_t j = 0; j < p; ++j) {
            aug[i][j] = xtx[i][j];
        }
        aug[i][p] = xty[i];
    }
    for (std::size_t col = 0; col < p; ++col) {
        std::size_t pivot = col;
        for (std::size_t row = col + 1; row < p; ++row) {
            if (std::abs(aug[row][col]) > std::abs(aug[pivot][col])) {
                pivot = row;
            }
        }
        if (std::abs(aug[pivot][col]) < 1e-12) {
            return fitted;
        }
        if (pivot != col) {
            std::swap(aug[pivot], aug[col]);
        }
        const double div = aug[col][col];
        for (std::size_t j = col; j <= p; ++j) {
            aug[col][j] /= div;
        }
        for (std::size_t row = 0; row < p; ++row) {
            if (row == col) {
                continue;
            }
            const double factor = aug[row][col];
            for (std::size_t j = col; j <= p; ++j) {
                aug[row][j] -= factor * aug[col][j];
            }
        }
    }
    std::vector<double> beta(p, 0.0);
    for (std::size_t i = 0; i < p; ++i) {
        beta[i] = aug[i][p];
    }
    for (std::size_t i = 0; i < n; ++i) {
        double sum = 0.0;
        for (std::size_t j = 0; j < p; ++j) {
            sum += predictors[i][j] * beta[j];
        }
        fitted[i] = sum;
    }
    return fitted;
}

std::vector<std::vector<double>> build_second_order_predictors(
    const std::vector<std::vector<double>>& factors,
    const std::vector<std::string>& factor_labels,
    const std::vector<std::string>& active_main,
    bool strong_heredity,
    std::vector<std::string>& term_labels)
{
    std::vector<std::size_t> active_idx;
    for (std::size_t i = 0; i < factor_labels.size(); ++i) {
        if (std::find(active_main.begin(), active_main.end(), factor_labels[i])
            != active_main.end()) {
            active_idx.push_back(i);
        }
    }
    term_labels.clear();
    std::vector<std::vector<double>> columns;
    const std::size_t n = factors.size();
    for (std::size_t ai = 0; ai < active_idx.size(); ++ai) {
        const std::size_t i = active_idx[ai];
        const std::string quad = factor_labels[i] + "^2";
        term_labels.push_back(quad);
        std::vector<double> col(n);
        for (std::size_t r = 0; r < n; ++r) {
            col[r] = factors[r][i] * factors[r][i];
        }
        columns.push_back(std::move(col));
        for (std::size_t aj = ai + 1; aj < active_idx.size(); ++aj) {
            if (strong_heredity) {
                const std::size_t j = active_idx[aj];
                const std::string inter = factor_labels[i] + "*" + factor_labels[j];
                term_labels.push_back(inter);
                std::vector<double> col2(n);
                for (std::size_t r = 0; r < n; ++r) {
                    col2[r] = factors[r][i] * factors[r][j];
                }
                columns.push_back(std::move(col2));
            }
        }
    }
    std::vector<std::vector<double>> predictors(n);
    for (std::size_t r = 0; r < n; ++r) {
        predictors[r].resize(columns.size());
        for (std::size_t c = 0; c < columns.size(); ++c) {
            predictors[r][c] = columns[c][r];
        }
    }
    return predictors;
}

}  // namespace

AnalyzeDefinitiveScreeningResult fit_analyze_definitive_screening(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& factors,
    const std::vector<std::string>& factor_labels,
    const AnalyzeDefinitiveScreeningOptions& options)
{
    AnalyzeDefinitiveScreeningResult result;
    result.observation_count = response.size();
    result.factor_count = factor_labels.size();

    if (factor_labels.size() < 4 || factor_labels.size() > 12) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "dsd_factor_count",
            "确定性筛选分析需要 4～12 个因子列。"});
        return result;
    }
    if (response.size() < factor_labels.size() + 2) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "insufficient_observations",
            "观测数不足以拟合 DSD 分析模型。"});
        return result;
    }

    result.yme = fit_no_intercept_fitted(response, factors);
    result.y2nd.resize(response.size());
    for (std::size_t i = 0; i < response.size(); ++i) {
        result.y2nd[i] = response[i] - result.yme[i];
    }

    // In a DSD, main effects are orthogonal to second-order effects. Screen active
    // main effects on the observed response (not noiseless yme, which would drive
    // SSE -> 0 and AICc -> -inf for the full main-effects model).
    result.stage1_main_effects = fit_stepwise_regression(
        response, factors, factor_labels, "forward_aicc");
    result.active_main_effects = result.stage1_main_effects.selected_terms;

    std::vector<std::string> second_labels;
    const auto second_predictors = build_second_order_predictors(
        factors, factor_labels, result.active_main_effects, options.strong_heredity,
        second_labels);
    if (!second_predictors.empty() && !second_labels.empty()) {
        const auto stage2 = fit_stepwise_regression(
            result.y2nd, second_predictors, second_labels, "forward_aicc");
        for (const auto& term : second_labels) {
            SecondOrderTermResult row;
            row.term = term;
            row.active = std::find(stage2.selected_terms.begin(),
                                   stage2.selected_terms.end(), term)
                != stage2.selected_terms.end();
            for (const auto& coef : stage2.final_model.coefficients) {
                if (coef.term == term) {
                    row.coefficient = coef.coefficient;
                    row.p_value = coef.p_value;
                }
            }
            result.second_order_terms.push_back(row);
        }
    }

    if (result.active_main_effects.empty() && result.second_order_terms.empty()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "no_active_terms",
            "YME/Y2nd 逐步回归未识别活跃项。"});
    }
    return result;
}

}  // namespace datalab::domain::statistics
