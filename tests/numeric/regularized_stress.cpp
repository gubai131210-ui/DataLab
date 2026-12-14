#include "domain/statistics/regularized_regression.h"

#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace {
using namespace datalab::domain;

struct Signature {
    std::vector<double> coefficients;
    std::vector<double> predictions;
    double rmse = 0;
};

std::size_t private_kib()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                             sizeof(memory))) {
        return memory.PrivateUsage / 1024;
    }
#endif
    return 0;
}

int run(std::size_t n, std::size_t cycles)
{
    std::mt19937_64 rng(20261215);
    std::vector<std::vector<double>> x(n, std::vector<double>(8));
    std::vector<double> y(n);
    std::vector<std::size_t> group(n);
    for (std::size_t i = 0; i < n; ++i) {
        for (auto& v : x[i]) {
            v = static_cast<double>(rng() % 10001) / 1000;
        }
        x[i][7] = 2 * x[i][2]; // exact collinearity
        group[i] = i / 10;
        y[i] = 100 + 2 * x[i][0] - 3 * x[i][2] + x[i][6] * 0.1 + (rng() % 1001) / 500.0;
    }
    const std::array<const char*, 3> methods{"ridge", "lasso", "elastic_net"};
    std::array<Signature, 3> baseline;
    RegularizedRegressionConfiguration cfg;
    std::cout << "cycle,method,n,ms,rmse,mae,r2,kkt,iterations,private_kib\n" << std::setprecision(17);
    for (std::size_t i = 0; i < cycles; ++i) {
        const auto m = i % methods.size();
        cfg.method = methods[m];
        const auto start = std::chrono::steady_clock::now();
        auto result = statistics::regularized_regression(x, y, group, cfg);
        const auto ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        if (!result.error.empty() || result.predictions.size() != n || result.pooled.count != n
            || !result.pooled.r_squared || !std::isfinite(result.pooled.rmse)) {
            std::cerr << "Invalid fit: " << result.error;
            return 1;
        }
        for (std::size_t j = 0; j < n; ++j) {
            if (result.fold[j] != result.fold[(j / 10) * 10]
                || !std::isfinite(result.predictions[j]) || !std::isfinite(result.residuals[j])) {
                return 2;
            }
        }
        auto& reference = baseline[m];
        if (i < methods.size()) {
            reference = {result.model.coefficients, std::move(result.predictions), result.pooled.rmse};
        } else if (result.model.coefficients != reference.coefficients
                   || result.predictions != reference.predictions || result.pooled.rmse != reference.rmse) {
            std::cerr << "Non-reproducible result at " << i;
            return 3;
        }
        std::cout << i + 1 << ',' << cfg.method << ',' << n << ',' << ms << ','
                  << result.pooled.rmse << ',' << result.pooled.mae << ',' << *result.pooled.r_squared
                  << ',' << result.model.kkt_error << ',' << result.model.iterations << ','
                  << private_kib() << std::endl;
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv)
{
    if (argc != 3) {
        return 4;
    }
    return run(std::stoull(argv[1]), std::stoull(argv[2]));
}
