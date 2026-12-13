#include "domain/statistics/ordinal_logistic.h"

#include "domain/statistics/likelihood_newton.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace datalab::domain::statistics {
namespace {

double logistic(double eta)
{
    if (eta >= 0.0) {
        return 1.0 / (1.0 + std::exp(-eta));
    }
    const double e = std::exp(eta);
    return e / (1.0 + e);
}

using likelihood::Vector;

double log_logistic(double eta)
{
    return std::min(eta, 0.0) - std::log1p(std::exp(-std::abs(eta)));
}

// logit P(Y <= j) = theta[j] + x'beta. For an interior category,
// F(hi)-F(lo) = F(hi) F(-lo) (1-exp(theta[lo]-theta[hi])).
// The last factor depends only on cutpoints, even in the tails.
double ordinal_likelihood(const std::vector<std::size_t>& response,
    const likelihood::Matrix& rows, const Vector& params,
    std::size_t cuts, likelihood::Derivatives* d)
{
    for (std::size_t j = 1; j < cuts; ++j) {
        if (!(params[j] > params[j - 1])) {
            return likelihood::invalid;
        }
    }
    double ll = 0.0;
    for (std::size_t i = 0; i < response.size(); ++i) {
        const auto& x = rows[i];
        const double xb = std::inner_product(x.begin(), x.end(), params.begin() + cuts, 0.0);
        const std::size_t y = response[i];
        const auto add_boundary = [&](std::size_t cut, double sign) {
            const double eta = sign * (params[cut] + xb);
            ll += log_logistic(eta);
            if (!d) {
                return;
            }
            const double score = sign * logistic(-eta);
            const double w = logistic(eta) * logistic(-eta);
            d->score[cut] += score;
            d->information[cut][cut] += w;
            for (std::size_t j = 0; j < x.size(); ++j) {
                d->score[cuts + j] += x[j] * score;
                d->information[cuts + j][cut] += w * x[j];
                for (std::size_t l = 0; l <= j; ++l) {
                    d->information[cuts + j][cuts + l] += w * x[j] * x[l];
                }
            }
        };
        if (y < cuts) {
            add_boundary(y, 1.0);
        }
        if (y > 0) {
            add_boundary(y - 1, -1.0);
        }
        if (y > 0 && y < cuts) {
            const double gap = params[y - 1] - params[y];
            const double mass = -std::expm1(gap);
            ll += std::log(mass);
            if (d) {
                const double q = std::exp(gap) / mass;
                const double w = q * (1.0 + q);
                d->score[y] += q;
                d->score[y - 1] -= q;
                d->information[y][y] += w;
                d->information[y - 1][y - 1] += w;
                d->information[y][y - 1] -= w;
            }
        }
    }
    return ll;
}

}  // namespace

OrdinalLogisticResult fit_ordinal_logistic(
    const std::vector<std::size_t>& response,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& category_labels,
    const std::vector<std::string>& predictor_labels,
    std::size_t max_iterations,
    double tolerance)
{
    OrdinalLogisticResult result;
    result.category_labels = category_labels;
    if (response.size() < 10 || predictors.size() != response.size()
        || predictors.empty() || predictors.front().empty()
        || category_labels.size() < 3 || category_labels.size() > response.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "ordinal_invalid",
            "有序 Logistic 需要 ≥10 观测、≥3 有序水平与 ≥1 预测变量。"});
        return result;
    }
    const std::size_t k = category_labels.size();
    const std::size_t p = predictors.front().size();
    result.category_count = k;
    result.predictor_count = p;
    result.observation_count = response.size();
    if (p >= likelihood::max_parameters || k - 1 > likelihood::max_parameters - p) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "ordinal_too_large",
            "参数个数超过 512，请检查是否误选了流水号列，或减少类别和预测变量。"});
        return result;
    }
    Vector counts(k);
    for (std::size_t y : response) {
        if (y >= k) {
            result.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "ordinal_bad_code",
                "响应类别编码越界。"});
            return result;
        }
        ++counts[y];
    }

    likelihood::Design design;
    if (*std::min_element(counts.begin(), counts.end()) == 0.0 || !design.prepare(predictors)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "ordinal_design",
            "请确认各等级均有观测，预测列等长、数值有限且有变化。"});
        return result;
    }
    const std::size_t cuts = k - 1;
    const std::size_t dim = cuts + p;
    Vector params(dim);
    double cumulative = 0.0;
    for (std::size_t cut = 0; cut < cuts; ++cut) {
        cumulative += counts[cut];
        params[cut] = std::log(cumulative / (static_cast<double>(response.size()) - cumulative));
    }

    likelihood::Fit fit;
    result.converged = likelihood::maximize(params, fit, max_iterations, tolerance,
        [&](const Vector& v, likelihood::Derivatives* d) {
            return ordinal_likelihood(response, design.rows, v, cuts, d);
        });
    result.iteration_count = fit.iterations;
    if (!result.converged) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "ordinal_no_converge",
            "有序 Logistic 未收敛，请检查等级分离、预测列共线性和迭代次数。"});
        return result;
    }

    const auto coefficient = [&](const std::string& term, const Vector& g) {
        OrdinalCoefficient c;
        c.term = term;
        c.estimate = std::inner_product(g.begin(), g.end(), params.begin(), 0.0);
        c.standard_error = fit.standard_error(g);
        c.z_statistic = c.estimate / c.standard_error;
        c.p_value = std::erfc(std::abs(c.z_statistic) / std::sqrt(2.0));
        return c;
    };
    for (std::size_t cut = 0; cut < cuts; ++cut) {
        result.thresholds.push_back(coefficient("Const(" + std::to_string(cut + 1) + ")",
            design.intercept_gradient(dim, cut, cuts)));
    }
    for (std::size_t j = 0; j < p; ++j) {
        const std::string name = j < predictor_labels.size()
            ? predictor_labels[j] : "X" + std::to_string(j + 1);
        result.slopes.push_back(coefficient(name, design.slope_gradient(dim, cuts + j, j)));
    }
    result.log_likelihood = fit.log_likelihood;
    result.aic = -2.0 * fit.log_likelihood + 2.0 * static_cast<double>(dim);
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "ordinal_link",
        "采用 logit P(Y≤j) = θⱼ + xβ。其余变量固定时，负系数表示响应倾向更高等级。"});
    return result;
}

}  // namespace datalab::domain::statistics
