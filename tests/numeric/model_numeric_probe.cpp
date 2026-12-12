// Line-oriented adapter for scripts/verify_model_numeric.py. No Qt dependency.
#include "domain/statistics/gage_rr.h"
#include "domain/statistics/hypothesis_tests.h"
#include "domain/statistics/inference_extensions.h"
#include "domain/statistics/regression.h"
#include "domain/statistics/variance_tests.h"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace datalab::domain::statistics;

namespace {
void emit(const std::string& key, std::optional<double> value)
{
    std::cout << key << '=' << value.value_or(std::numeric_limits<double>::quiet_NaN()) << ' ';
}

double read_value()
{
    std::string token;
    std::cin >> token;
    return token == "nan" ? std::numeric_limits<double>::quiet_NaN() : std::stod(token);
}

void anova(std::size_t count, bool compare)
{
    std::vector<std::vector<double>> groups(count);
    for (auto& group : groups) {
        std::size_t n;
        std::cin >> n;
        group.resize(n);
        for (auto& v : group) {
            v = read_value();
        }
    }
    if (compare) {
        const auto post = tukey_multiple_comparisons(groups, {}, 0.95);
        emit("pairs", post.comparisons.size());
        if (!post.comparisons.empty()) {
            const auto& c = post.comparisons.front();
            emit("diff", c.mean_difference);
            emit("se", c.standard_error);
            emit("q", c.q_statistic);
            emit("p", c.adjusted_p_value);
            emit("significant", c.significant);
            emit("lower", c.confidence_lower);
        }
        return;
    }
    const auto fit = one_way_anova(groups);
    emit("between", fit.between_sum_of_squares);
    emit("sse", fit.error_sum_of_squares);
    emit("sst", fit.total_sum_of_squares);
    emit("f", fit.f_statistic);
    emit("p", fit.p_value);
    emit("levene", fit.levene_p_value);
    if (groups.size() == 2) {
        const auto test = levene_mean_two_variances(groups[0], groups[1]);
        emit("lev_mean", test.p_value);
        emit("ratio_lower", test.confidence_lower);
    }
    if (!fit.residuals.empty()) {
        emit("residual", fit.residuals.front());
        emit("sd", fit.groups.front().sample_standard_deviation);
    }
    if (!fit.diagnostics.empty()) {
        emit(fit.diagnostics.front().code, 1);
    }
}

void gage(std::size_t n, bool full)
{
    const double tolerance = read_value();
    std::vector<std::string> parts(n), operators(n);
    std::vector<double> values(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::cin >> parts[i] >> operators[i];
        values[i] = read_value();
    }
    const auto fit = full ? crossed_gage_rr(values, parts, operators, tolerance, 1.0)
                          : crossed_gage_rr(values, parts, operators, tolerance);
    emit("balanced", fit.design_balanced);
    emit("retained", fit.interaction_retained);
    emit("ndc", fit.ndc_available ? fit.ndc : std::numeric_limits<double>::quiet_NaN());
    emit("p", fit.interaction_p_value);
    for (std::size_t i = 0; i < fit.anova_rows.size(); ++i) {
        const auto& row = fit.anova_rows[i];
        emit("ss" + std::to_string(i), row.sum_of_squares);
        emit("ms" + std::to_string(i), row.mean_square);
        emit("f" + std::to_string(i), row.f_statistic);
    }
    for (std::size_t i = 0; i < fit.variance_components.size(); ++i) {
        const auto& c = fit.variance_components[i];
        emit("raw" + std::to_string(i), c.raw_variance_component);
        emit("sd" + std::to_string(i), c.standard_deviation);
        emit("share" + std::to_string(i), c.percent_contribution);
        emit("study" + std::to_string(i), c.percent_study_variation);
        emit("tol" + std::to_string(i), c.percent_tolerance);
    }
}

void regression(std::size_t n)
{
    std::size_t k;
    std::cin >> k;
    std::vector<double> y(n);
    std::vector<std::vector<double>> x(n, std::vector<double>(k));
    for (std::size_t i = 0; i < n; ++i) {
        y[i] = read_value();
        for (auto& v : x[i]) {
            v = read_value();
        }
    }
    const auto fit = fit_linear_regression(y, x);
    emit("count", fit.coefficients.size());
    emit("partial", fit.coefficients.empty()
         && (!fit.observations.empty() || fit.model_p_value.has_value()));
    emit("sse", fit.error_sum_of_squares);
    emit("ssr", fit.regression_sum_of_squares);
    emit("s", fit.residual_standard_deviation);
    emit("r2", fit.r_squared);
    emit("press", fit.press);
    emit("dw", fit.durbin_watson);
    emit("f", fit.f_statistic);
    emit("p", fit.model_p_value);
    for (std::size_t i = 0; i < fit.coefficients.size(); ++i) {
        const auto& c = fit.coefficients[i];
        const std::string suffix = std::to_string(i);
        emit("b" + suffix, c.coefficient);
        emit("se" + suffix, c.standard_error);
        emit("prob" + suffix, c.p_value);
        emit("lower" + suffix, c.confidence_lower);
        emit("vif" + suffix, c.vif);
        emit("inv" + suffix, fit.xtx_inverse[0][i]);
        emit("diag" + suffix, fit.xtx_inverse[i][i]);
    }
    for (std::size_t i = 0; i < fit.anova_effects.size(); ++i) {
        emit("seq" + std::to_string(i), fit.anova_effects[i].sequential_sum_of_squares);
        emit("adj" + std::to_string(i), fit.anova_effects[i].adjusted_sum_of_squares);
    }
    if (!fit.observations.empty()) {
        const auto& first = fit.observations.front();
        emit("residual", first.residual);
        emit("standard", first.standardized_residual);
        emit("cook", first.cooks_distance);
        emit("leverage", first.leverage);
        if (!fit.diagnostics_summary.residual_vs_fitted_y.empty()) {
            emit("plot", fit.diagnostics_summary.residual_vs_fitted_y.front());
        }
    }
    const auto bands = fitted_line_bands(fit, 3);
    for (std::size_t i = 0; i < bands.size(); ++i) {
        emit("fit" + std::to_string(i), bands[i].fitted);
        emit("mean_se" + std::to_string(i), bands[i].se_fit);
        emit("pred_se" + std::to_string(i), bands[i].se_pred);
        emit("lpi" + std::to_string(i), bands[i].pi_lower);
    }
}
}  // namespace

int main()
{
    std::cout << std::setprecision(17);
    std::string method;
    std::size_t n;
    while (std::cin >> method >> n) {
        if (method == "anova" || method == "tukey") {
            anova(n, method == "tukey");
        } else if (method == "gage" || method == "gage_full") {
            gage(n, method == "gage_full");
        } else if (method == "reg") {
            regression(n);
        } else if (method == "tail") {
            const double denominator = read_value();
            emit("p", f_right_tail(read_value(), static_cast<double>(n), denominator));
        } else {
            return 1;
        }
        std::cout << '\n';
    }
    return std::cin.eof() ? 0 : 1;
}
