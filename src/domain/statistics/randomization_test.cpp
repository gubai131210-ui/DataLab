#include "domain/statistics/randomization_test.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>

namespace datalab::domain::statistics {
namespace {

std::vector<double> finite_values(const std::vector<double>& sample, std::size_t& missing_count)
{
    std::vector<double> values;
    for (double value : sample) {
        if (std::isfinite(value)) {
            values.push_back(value);
        } else {
            ++missing_count;
        }
    }
    return values;
}

double sample_mean(const std::vector<double>& values)
{
    return std::accumulate(values.cbegin(), values.cend(), 0.0)
        / static_cast<double>(values.size());
}

double mean_difference_for_group_mask(
    const std::vector<double>& pooled,
    const std::vector<bool>& group_first_mask)
{
    double sum_first = 0.0;
    double sum_second = 0.0;
    std::size_t count_first = 0;
    std::size_t count_second = 0;
    for (std::size_t index = 0; index < pooled.size(); ++index) {
        if (group_first_mask[index]) {
            sum_first += pooled[index];
            ++count_first;
        } else {
            sum_second += pooled[index];
            ++count_second;
        }
    }
    return sum_first / static_cast<double>(count_first)
        - sum_second / static_cast<double>(count_second);
}

// The mean difference is shift invariant, so permuted statistics are computed on
// centred values to keep a large common offset from eating the significant digits.
std::vector<double> centred_values(const std::vector<double>& pooled)
{
    const double centre = sample_mean(pooled);
    std::vector<double> centred;
    centred.reserve(pooled.size());
    for (const double value : pooled) {
        centred.push_back(value - centre);
    }
    return centred;
}

// Ties between |D*| and |D0| must count as extreme. The tolerance is the rounding
// bound of the two group sums, so it scales with the data instead of being a fixed
// absolute constant that is too loose for tiny values and too tight for large ones.
double tie_tolerance(const std::vector<double>& centred)
{
    double scale = 0.0;
    for (const double value : centred) {
        scale = std::max(scale, std::abs(value));
    }
    return 8.0 * static_cast<double>(centred.size())
        * std::numeric_limits<double>::epsilon() * scale;
}

}  // namespace

RandomizationTestResult randomization_test_two_sample_mean_difference(
    const std::vector<double>& first_sample,
    const std::vector<double>& second_sample,
    const RandomizationTestOptions& options)
{
    RandomizationTestResult result;
    result.exact_enumeration = options.exact_enumeration;

    std::size_t missing_first = 0;
    std::size_t missing_second = 0;
    const std::vector<double> first = finite_values(first_sample, missing_first);
    const std::vector<double> second = finite_values(second_sample, missing_second);
    result.n_first = first.size();
    result.n_second = second.size();
    result.missing_count = missing_first + missing_second;

    if (first.empty() || second.empty()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "randomization_invalid",
            "随机化检验需要两组均至少 1 个有限观测值。"});
        return result;
    }

    std::vector<double> pooled;
    pooled.reserve(first.size() + second.size());
    pooled.insert(pooled.end(), first.cbegin(), first.cend());
    pooled.insert(pooled.end(), second.cbegin(), second.cend());

    std::vector<bool> observed_mask(pooled.size(), false);
    std::fill(observed_mask.begin(),
              observed_mask.begin() + static_cast<std::ptrdiff_t>(first.size()),
              true);
    const double observed_difference = mean_difference_for_group_mask(pooled, observed_mask);
    result.mean_first = sample_mean(first);
    result.mean_second = sample_mean(second);
    result.mean_difference = observed_difference;
    const std::vector<double> centred = centred_values(pooled);
    const double tolerance = tie_tolerance(centred);
    const double observed_abs =
        std::abs(mean_difference_for_group_mask(centred, observed_mask));

    std::size_t replicate_count = 0;
    result.permuted_differences.clear();

    if (options.exact_enumeration) {
        const std::size_t group_size = first.size();
        const std::size_t total_size = pooled.size();
        long double state_count = 1.0L;
        for (std::size_t index = 1; index <= group_size; ++index) {
            state_count *= static_cast<long double>(total_size - group_size + index)
                / static_cast<long double>(index);
            if (state_count > static_cast<long double>(kMaxExactPermutationStates)) {
                result.diagnostics.push_back({
                    DiagnosticMessage::Severity::error, "randomization_resource_limit",
                    "精确置换状态数超过 2,000,000；请改用蒙特卡洛置换以避免耗尽内存和计算时间。"});
                return result;
            }
        }
        result.permuted_differences.reserve(static_cast<std::size_t>(state_count));
        std::vector<bool> mask(pooled.size(), false);
        std::fill(mask.end() - static_cast<std::ptrdiff_t>(first.size()), mask.end(), true);
        do {
            const double permuted = mean_difference_for_group_mask(centred, mask);
            result.permuted_differences.push_back(permuted);
            if (std::abs(permuted) + tolerance >= observed_abs) {
                ++result.extreme_count;
            }
            ++replicate_count;
        } while (std::next_permutation(mask.begin(), mask.end()));
    } else {
        if (options.permutations < 50) {
            result.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "randomization_invalid",
                "蒙特卡洛置换检验需要 B ≥ 50；小样本请启用精确枚举。"});
            return result;
        }
        if (options.permutations > kMaxMonteCarloPermutations) {
            result.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "randomization_resource_limit",
                "蒙特卡洛置换次数超过安全上限 1,000,000；已拒绝执行以避免结果向量耗尽内存。"});
            return result;
        }
        replicate_count = options.permutations;
        std::mt19937 rng(options.seed);
        std::vector<bool> mask(pooled.size(), false);
        result.permuted_differences.reserve(options.permutations);
        for (std::size_t replicate = 0; replicate < options.permutations; ++replicate) {
            std::fill(mask.begin(), mask.end(), false);
            std::vector<std::size_t> indices(pooled.size());
            std::iota(indices.begin(), indices.end(), 0);
            std::shuffle(indices.begin(), indices.end(), rng);
            for (std::size_t index = 0; index < first.size(); ++index) {
                mask[indices[index]] = true;
            }
            const double permuted = mean_difference_for_group_mask(centred, mask);
            result.permuted_differences.push_back(permuted);
            if (std::abs(permuted) + tolerance >= observed_abs) {
                ++result.extreme_count;
            }
        }
    }

    result.permutations = replicate_count;
    // Full enumeration already contains the observed labelling, so the exact p-value
    // is the plain proportion. The +1 correction only applies to Monte Carlo draws,
    // where the observed labelling is added to the random sample.
    result.p_value = options.exact_enumeration
        ? static_cast<double>(result.extreme_count)
            / static_cast<double>(replicate_count)
        : static_cast<double>(result.extreme_count + 1)
            / static_cast<double>(replicate_count + 1);
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "randomization_method",
        options.exact_enumeration
            ? "精确标签置换枚举；非 bootstrap 重抽样。"
            : "蒙特卡洛标签置换；非 bootstrap 重抽样。"});
    return result;
}

}  // namespace datalab::domain::statistics
