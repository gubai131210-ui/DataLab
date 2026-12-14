// Test-only adapter for the public reference checks and repeated workload.
#include "domain/statistics/classification_cv.h"
#include "domain/statistics/regression.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace stats = datalab::domain::statistics;

namespace {
using Matrix = std::vector<std::vector<double>>;
using Indices = std::vector<std::size_t>;
using Clock = std::chrono::steady_clock;
constexpr double missing = std::numeric_limits<double>::quiet_NaN();

void regression(std::size_t n, std::size_t p)
{
    Matrix x(n, std::vector<double>(p));
    std::vector<double> y(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::cin >> y[i];
        for (auto& value : x[i]) {
            std::cin >> value;
        }
    }
    const auto fit = stats::fit_linear_regression(y, x);
    std::cout << fit.coefficients.size();
    if (fit.coefficients.empty()) {
        return;
    }
    std::cout << ' ' << fit.r_squared << ' ' << fit.adjusted_r_squared
              << ' ' << fit.residual_standard_deviation << ' ' << fit.press
              << ' ' << fit.f_statistic << ' ' << fit.model_p_value.value_or(missing);
#ifndef DATALAB_BASELINE_PROBE
    std::cout << ' ' << fit.standardized_condition_number.value_or(missing);
#endif
    for (const auto& c : fit.coefficients) {
        std::cout << ' ' << c.coefficient << ' ' << c.standard_error << ' ' << c.t_statistic
                  << ' ' << c.p_value.value_or(missing) << ' ' << c.confidence_lower.value_or(missing)
                  << ' ' << c.confidence_upper.value_or(missing);
    }
    for (std::size_t j = 0; j < p; ++j) {
        const auto& effect = fit.anova_effects.at(j);
        std::cout << ' ' << fit.coefficients[j + 1].vif.value_or(missing)
                  << ' ' << effect.sequential_sum_of_squares.value_or(missing)
                  << ' ' << effect.adjusted_sum_of_squares.value_or(missing);
    }
    for (const auto& o : fit.observations) {
        std::cout << ' ' << o.fitted << ' ' << o.residual << ' ' << o.leverage;
    }
}

void classification(std::size_t n, std::size_t p)
{
    datalab::domain::DiscriminantConfiguration cfg;
    int grouped;
    std::cin >> cfg.method >> cfg.folds >> cfg.neighbors >> grouped;
    Matrix x(n, std::vector<double>(p));
    Indices y(n), groups(grouped ? n : 0);
    for (std::size_t i = 0; i < n; ++i) {
        std::cin >> y[i];
        if (grouped) {
            std::cin >> groups[i];
        }
        for (auto& value : x[i]) {
            std::cin >> value;
        }
    }
    const auto cv = stats::validate_classifiers(x, y, groups, cfg);
    if (cv.models.empty()) {
        std::cout << cv.diagnostics.at(0).code;
        return;
    }
    const auto& model = cv.models.front();
    std::cout << model.score.accuracy << ' ' << model.score.balanced_accuracy
              << ' ' << model.score.macro_f1;
#ifndef DATALAB_BASELINE_PROBE
    for (const auto k : cv.selected_neighbors) {
        std::cout << ' ' << k;
    }
#endif
    for (const auto i : cv.fold) {
        std::cout << ' ' << i;
    }
    for (const auto prediction : model.predictions) {
        std::cout << ' ' << prediction;
    }
}

double sign(std::size_t mask)
{
    bool odd = false;
    while (mask) {
        odd = !odd;
        mask &= mask - 1;
    }
    return odd ? -1.0 : 1.0;
}

// Different nonzero Walsh masks have zero cross product on each 128-row block.
bool regression_load(std::size_t n, std::size_t p)
{
    if (n % 128 || p > 126) {
        return false;
    }
    Matrix x(n, std::vector<double>(p));
    std::vector<double> y(n);
    for (std::size_t i = 0; i < n; ++i) {
        y[i] = 1000.0 + 0.125 * sign(i & (p + 1));
        for (std::size_t j = 0; j < p; ++j) {
            x[i][j] = sign(i & (j + 1));
            y[i] += (j + 1) * x[i][j];
        }
    }
    const auto start = Clock::now();
    const auto result = stats::fit_linear_regression(y, x);
    const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    std::cout << ms;
    const auto close = [](double a, double b) {
        return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b));
    };
    if (result.observations.size() != n || result.coefficients.size() != p + 1
        || !close(result.coefficients.front().coefficient, 1000)
        || !close(result.error_sum_of_squares, n / 64.0)) {
        return false;
    }
    for (std::size_t j = 1; j <= p; ++j) {
        const auto& c = result.coefficients[j];
        const auto& effect = result.anova_effects.at(j - 1);
        if (!close(c.coefficient, j) || !close(c.vif.value_or(missing), 1.0)
            || !close(effect.adjusted_sum_of_squares.value_or(missing), double(n) * j * j)
            || !close(effect.sequential_sum_of_squares.value_or(missing), double(n) * j * j)) {
            return false;
        }
    }
    const double leverage = double(p + 1) / n;
    return std::all_of(result.observations.begin(), result.observations.end(), [&](const auto& o) {
        return close(o.leverage, leverage) && close(std::abs(o.residual), 0.125);
    });
}

bool classification_load(std::size_t n, std::size_t p)
{
    Matrix x(n, std::vector<double>(p));
    Indices y(n), groups(n);
    for (std::size_t i = 0; i < n; ++i) {
        y[i] = i % 3;
        groups[i] = i % 40;
        for (std::size_t j = 0; j < p; ++j) {
            x[i][j] = 4.0 * y[i] + std::sin((i + 1) * (j + 1) * 1.2345);
        }
    }
    datalab::domain::DiscriminantConfiguration cfg;
    cfg.method = "knn_auto";
    const auto start = Clock::now();
    const auto cv = stats::validate_classifiers(x, y, groups, cfg);
    std::cout << std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    return cv.models.size() == 1 && cv.models.front().predictions == y;
}
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout << std::setprecision(17);
    std::string kind;
    std::size_t n, p;
    while (std::cin >> kind >> n >> p) {
        if (kind == "reg") {
            regression(n, p);
        } else if (kind == "cv") {
            classification(n, p);
        } else if (kind == "load" || kind == "classload") {
            const bool ok = kind == "load" ? regression_load(n, p) : classification_load(n, p);
            std::cout << (ok ? " PASS" : " FAIL");
        } else {
            return 2;
        }
        if (!std::cin) {
            return 1;
        }
        std::cout << std::endl;
    }
}
