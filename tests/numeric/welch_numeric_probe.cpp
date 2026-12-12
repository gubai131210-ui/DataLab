// Adapter for scripts/verify_welch_numeric.py. All inputs are test fixtures.
#include "domain/statistics/welch_anova.h"
#include "domain/statistics/welch_range.h"

#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace datalab::domain::statistics;

int main()
{
    std::cout << std::setprecision(17);
    std::string mode;
    std::size_t k;
    double confidence;
    std::size_t previous_k = 0;
    std::optional<detail::WelchRange> range;
    while (std::cin >> mode >> k >> confidence) {
        if (mode == "range") {
            double q, df;
            std::cin >> q >> df;
            if (!range || k != previous_k) {
                range.emplace(k);
                previous_k = k;
            }
            std::cout << range->survival(q, df) << ' '
                      << range->critical(1.0 - confidence, df) << '\n';
            continue;
        }
        std::vector<std::vector<double>> groups(k);
        for (auto& group : groups) {
            std::size_t n;
            std::cin >> n;
            group.resize(n);
            for (auto& x : group) {
                std::string value;
                std::cin >> value;
                x = value == "nan" ? std::numeric_limits<double>::quiet_NaN() : std::stod(value);
            }
        }
        const auto result = welch_anova(groups, {}, confidence, mode == "pairs");
        if (!result.p_value) {
            if (result.diagnostics.empty() || !result.pairs.empty()) {
                return 1;
            }
            std::cout << result.diagnostics.front().code << '\n';
            continue;
        }
        std::cout << result.f_statistic << ' ' << *result.p_value << ' '
                  << result.numerator_df << ' ' << result.denominator_df << ' '
                  << result.pairs.size();
        for (const auto& g : result.groups) {
            std::cout << ' ' << g.summary.mean << ' ' << g.summary.sample_standard_deviation
                      << ' ' << g.weight_fraction << ' ' << g.standard_error
                      << ' ' << g.lower << ' ' << g.upper;
        }
        for (const auto& p : result.pairs) {
            std::cout << ' ' << p.first << ' ' << p.second << ' ' << p.difference
                      << ' ' << p.standard_error << ' ' << p.df << ' ' << p.q
                      << ' ' << p.adjusted_p << ' ' << p.lower << ' ' << p.upper
                      << ' ' << p.significant;
        }
        std::cout << '\n';
    }
    return std::cin.eof() ? 0 : 1;
}
