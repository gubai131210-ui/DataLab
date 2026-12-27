// Batch bridge for verify_monitoring.py. Only the production kernels do estimation.
#include "domain/statistics/historical_t2.h"
#include "domain/statistics/mean_shift.h"
#include "domain/statistics/multivariate_control.h"

#include <iomanip>
#include <iostream>
#include <string>

namespace {
using namespace datalab::domain::statistics;

bool monitor(bool components)
{
    std::size_t m, n, p;
    double alpha;
    if (!(std::cin >> m >> n >> p >> alpha) || m > max_baseline_rows
        || n > max_baseline_rows || p > max_baseline_variables) return false;
    ObservationMatrix history(m, std::vector<double>(p)), current(n, std::vector<double>(p));
    for (auto* batch : {&history, &current})
        for (auto& row : *batch)
            for (double& x : row)
                if (!(std::cin >> x)) return false;

    const auto fit = fit_t2_baseline(history);
    if (!fit.error.empty()) {
        std::cout << fit.error;
        return true;
    }
    const auto result = monitor_t2(fit.model, current, alpha);
    if (!result.error.empty()) std::cout << result.error;
    else {
        std::cout << result.upper_limit << ' ' << result.alarms;
        for (double x : components ? result.peak_contributions : result.scores) std::cout << ' ' << x;
    }
    return true;
}

bool segment()
{
    MeanShiftOptions options;
    std::size_t n;
    double penalty;
    if (!(std::cin >> n >> options.minimum_length >> penalty) || n > max_shift_observations)
        return false;
    if (penalty != 0) options.penalty = penalty;
    std::vector<double> y(n);
    for (double& x : y) if (!(std::cin >> x)) return false;
    const auto result = detect_mean_shifts(y, options);
    if (!result.error.empty()) std::cout << result.error;
    else {
        std::cout << result.penalty << ' ' << result.residual_sse << ' '
                  << result.objective << ' ' << result.work;
        for (const auto& s : result.segments)
            std::cout << ' ' << s.end << ' ' << s.mean << ' ' << s.sample_sd;
    }
    return true;
}
}  // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout << std::setprecision(17);
    std::string mode;
    while (std::cin >> mode) {
        if (mode == "limit") {
            std::size_t m, p;
            double alpha;
            if (!(std::cin >> m >> p >> alpha)) return 2;
            std::cout << hotelling_prediction_limit(m, p, alpha);
        } else if (mode == "t2" || mode == "parts") {
            if (!monitor(mode == "parts")) return 2;
        } else if (mode != "pelt" || !segment()) return 2;
        std::cout << '\n';
    }
    return 0;
}
