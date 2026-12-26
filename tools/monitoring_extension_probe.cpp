// Optional two-variable reference probe used by monitoring_extension_reference.py.
// Build separately from the application. The reference data always has 120 rows.
#include "domain/statistics/multivariate_control.h"

#include <iomanip>
#include <iostream>
#include <numeric>
#include <vector>

int main()
{
    constexpr std::size_t count = 120;
    std::size_t size = 0;
    if (!(std::cin >> size) || size != count) return 1;
    std::vector<std::vector<double>> points(count, std::vector<double>(2));
    for (auto& row : points) {
        if (!(std::cin >> row[0] >> row[1])) return 2;
    }
    std::vector<std::size_t> rows(count);
    std::iota(rows.begin(), rows.end(), std::size_t{1});
    const auto result = datalab::domain::statistics::hotelling_t2_individuals(
        points, rows, {0.01, "phase2"});
    if (result.t2.size() != count) return 3;
    std::cout << std::setprecision(17) << result.upper_control_limit;
    for (double value : result.t2) std::cout << ' ' << value;
    std::cout << '\n';
}
