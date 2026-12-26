// Standalone reference probe for the simulated shift and qcc boiler fixtures.
#include "domain/statistics/multivariate_control.h"

#include <iomanip>
#include <iostream>
#include <numeric>
#include <string_view>
#include <vector>

int main(int argc, char** argv)
{
    const bool boiler = argc == 2 && std::string_view(argv[1]) == "--boiler";
    if (argc != 1 && !boiler) return 1;
    const std::size_t count = boiler ? 25 : 120;
    std::size_t size = 0;
    if (!(std::cin >> size) || size != count) return 1;
    std::vector<std::vector<double>> points(count, std::vector<double>(boiler ? 8 : 2));
    for (auto& row : points) {
        for (double& cell : row) {
            if (!(std::cin >> cell)) return 2;
        }
    }
    std::vector<std::size_t> rows(count);
    std::iota(rows.begin(), rows.end(), std::size_t{1});
    for (const auto* phase : {"phase1", "phase2"}) {
        if (!boiler && std::string_view(phase) == "phase1") continue;
        const auto result = datalab::domain::statistics::hotelling_t2_individuals(
            points, rows, {boiler ? 0.001 : 0.01, phase});
        if (result.t2.size() != count) return 3;
        std::cout << std::setprecision(17) << result.upper_control_limit;
        for (double value : result.t2) std::cout << ' ' << value;
        std::cout << '\n';
    }
}
