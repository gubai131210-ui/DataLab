#include "domain/statistics/nominal_logistic.h"

#include "domain/statistics/likelihood_newton.h"
#include "domain/statistics/normal_distribution.h"
#include "domain/statistics/special_functions.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace datalab::domain::statistics {
namespace {

using likelihood::Vector;

// Last category has zero linear predictor. Subtract the maximum including
// that baseline so large logits do not overflow or get clipped.
double nominal_likelihood(
    const std::vector<std::size_t>& response, const likelihood::Matrix& rows,
    const Vector& params, std::size_t k, likelihood::Derivatives* d)
{
    const std::size_t width = rows.front().size() + 1;
    Vector x(width, 1.0), logits(k), weights(k);
    double ll = 0.0;
    for (std::size_t i = 0; i < response.size(); ++i) {
        std::copy(rows[i].begin(), rows[i].end(), x.begin() + 1);
        for (std::size_t a = 0; a < k - 1; ++a) {
            logits[a] = std::inner_product(x.begin(), x.end(), params.begin() + a * width, 0.0);
        }
        const double shift = *std::max_element(logits.begin(), logits.end());
        double sum = 0.0;
        for (std::size_t a = 0; a < k; ++a) {
            weights[a] = std::exp(logits[a] - shift);
            sum += weights[a];
        }
        ll += (logits[response[i]] - shift) - std::log(sum);
        if (!d) {
            continue;
        }
        for (double& w : weights) {
            w /= sum;
        }
        for (std::size_t a = 0; a < k - 1; ++a) {
            const double residual = (response[i] == a ? 1.0 : 0.0) - weights[a];
            for (std::size_t j = 0; j < width; ++j) {
                const std::size_t row = a * width + j;
                d->score[row] += x[j] * residual;
                for (std::size_t b = 0; b <= a; ++b) {
                    const double w = weights[a] * ((a == b ? 1.0 : 0.0) - weights[b]);
                    for (std::size_t l = 0; l < width; ++l) {
                        d->information[row][b * width + l] += x[j] * w * x[l];
                    }
                }
            }
        }
    }
    return ll;
}

}  // namespace

NominalLogisticResult fit_nominal_logistic(
    const std::vector<std::size_t>& response,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& category_labels,
    const std::vector<std::string>& predictor_labels,
    std::size_t max_iterations,
    double tolerance,
    double confidence_level)
{
    NominalLogisticResult result;
    result.category_labels = category_labels;
    if (response.size() < 10 || predictors.size() != response.size()
        || predictors.empty() || predictors.front().empty()
        || category_labels.size() < 3 || category_labels.size() > response.size()
        || !(confidence_level > 0.0 && confidence_level < 1.0)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "nominal_invalid",
            "名义 Logistic 需要 ≥10 观测、≥3 名义水平与 ≥1 预测变量。"});
        return result;
    }
    const std::size_t k = category_labels.size();
    const std::size_t p = predictors.front().size();
    const std::size_t k_minus = k - 1;
    result.category_count = k;
    result.predictor_count = p;
    result.logit_count = k_minus;
    result.observation_count = response.size();
    result.reference_category = category_labels.back();
    if (p >= likelihood::max_parameters || k_minus > likelihood::max_parameters / (p + 1)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "nominal_too_large",
            "参数个数超过 512，请检查是否误选了流水号列，或减少类别和预测变量。"});
        return result;
    }
    Vector counts(k);
    for (std::size_t y : response) {
        if (y >= k) {
            result.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "nominal_bad_code",
                "响应类别编码越界。"});
            return result;
        }
        ++counts[y];
    }
    likelihood::Design design;
    if (*std::min_element(counts.begin(), counts.end()) == 0.0 || !design.prepare(predictors)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "nominal_design",
            "请确认各类别均有观测，预测列等长、数值有限且有变化。"});
        return result;
    }

    const std::size_t width = p + 1;
    const std::size_t dim = k_minus * width;
    Vector params(dim);
    // Intercept-only MLE uses the observed class frequencies.
    for (std::size_t a = 0; a < k_minus; ++a) {
        params[a * width] = std::log(counts[a] / counts.back());
    }
    const auto evaluate = [&](const Vector& v, likelihood::Derivatives* d) {
        return nominal_likelihood(response, design.rows, v, k, d);
    };
    const double ll_null = evaluate(params, nullptr);
    likelihood::Fit fit;
    result.converged = likelihood::maximize(params, fit, max_iterations, tolerance, evaluate);
    result.iteration_count = fit.iterations;
    if (!result.converged) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "nominal_no_converge",
            "名义 Logistic 未收敛，请检查类别分离、预测列共线性和迭代次数。"});
        return result;
    }
    result.log_likelihood = fit.log_likelihood;
    result.aic = -2.0 * fit.log_likelihood + 2.0 * static_cast<double>(dim);
    result.g_statistic = std::max(0.0, 2.0 * (fit.log_likelihood - ll_null));
    result.g_df = static_cast<double>(k_minus * p);
    result.g_p_value = chi_square_survival(result.g_statistic, result.g_df);

    bool odds_unavailable = false;
    const double z_crit = -standard_normal_quantile((1.0 - confidence_level) / 2.0);
    for (std::size_t a = 0; a < k_minus; ++a) {
        const std::size_t offset = a * width;
        for (std::size_t t = 0; t <= p; ++t) {
            const auto g = t == 0 ? design.intercept_gradient(dim, offset, offset + 1)
                                  : design.slope_gradient(dim, offset + t, t - 1);
            NominalCoefficient coef;
            coef.logit_label = category_labels[a] + "/" + result.reference_category;
            coef.term = t == 0 ? "Constant" : (t <= predictor_labels.size()
                ? predictor_labels[t - 1] : "X" + std::to_string(t));
            coef.estimate = std::inner_product(g.begin(), g.end(), params.begin(), 0.0);
            coef.standard_error = fit.standard_error(g);
            coef.z_statistic = coef.estimate / coef.standard_error;
            coef.p_value = std::erfc(std::abs(coef.z_statistic) / std::sqrt(2.0));
            coef.odds_ratio = likelihood::odds_ratio(coef.estimate);
            odds_unavailable |= t > 0 && !std::isfinite(coef.odds_ratio);
            coef.confidence_lower = coef.estimate - z_crit * coef.standard_error;
            coef.confidence_upper = coef.estimate + z_crit * coef.standard_error;
            result.coefficients.push_back(coef);
        }
    }
    if (odds_unavailable) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "nominal_or_range",
            "部分优势比超出数值范围，请查看对数尺度的系数和区间。"});
    }
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "nominal_method",
        "基线类别 multinomial logit IRLS（解析得分/信息矩阵）。"});
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "nominal_scope",
        "广义 logit（基线=末水平）；非有序 Logistic；非 Minitab golden。"});
    return result;
}

}  // namespace datalab::domain::statistics
