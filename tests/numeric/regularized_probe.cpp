// Adapter for scripts/verify_regularized_numeric.py. All fits use the desktop solver.
#include "domain/statistics/regularized_regression.h"

#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    using namespace datalab::domain;
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    RegularizedRegressionConfiguration cfg;
    std::size_t n, p;
    bool grouped;
    if (!(std::cin >> n >> p >> grouped >> cfg.method >> cfg.penalty >> cfg.l1_ratio >> cfg.folds)) {
        return 2;
    }
    std::vector<std::vector<double>> x(n, std::vector<double>(p));
    std::vector<double> y(n);
    std::vector<std::size_t> groups(grouped ? n : 0);
    for (std::size_t i = 0; i < n; ++i) {
        std::cin >> y[i];
        if (grouped) {
            std::cin >> groups[i];
        }
        for (auto& v : x[i]) {
            std::cin >> v;
        }
    }
    if (!std::cin) {
        return 2;
    }
    if (argc == 2) cfg.tuning = argv[1];
    const auto result = statistics::regularized_regression(x, y, groups, cfg);
    if (!result.error.empty()) {
        std::cerr << result.error;
        return 1;
    }
    std::cout << std::setprecision(17);
    const auto score = [](const auto& s) {
        std::cout << s.count << ' ' << s.rmse << ' ' << s.mae << ' '
                  << s.r_squared.value_or(std::numeric_limits<double>::quiet_NaN()) << '\n';
    };
    if (cfg.tuning != "fixed") {
        const auto choice = [](const auto& c) {
            std::cout << c.method << ' ' << c.penalty << ' ' << c.l1_ratio << ' '
                      << c.inner_rmse << ' ' << c.inner_folds << '\n';
        };
        choice(result.chosen);
        for (const auto& c : result.fold_choices) choice(c);
        for (const auto& c : result.comparison) {
            choice(c.full_data_choice);
            score(c.held_out);
        }
    }
    score(result.pooled);
    score(result.training);
    for (const auto& s : result.validation) {
        score(s);
    }
    std::cout << result.model.intercept << ' ' << result.model.iterations << ' '
              << result.model.kkt_error << '\n';
    for (std::size_t j = 0; j < p; ++j) {
        std::cout << result.model.coefficients[j] << ' ' << result.model.standardized[j] << ' '
                  << result.model.scales[j] << '\n';
    }
    for (std::size_t i = 0; i < n; ++i) {
        std::cout << result.fold[i] << ' ' << result.predictions[i] << '\n';
    }
}
