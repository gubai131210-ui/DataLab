#include "domain/statistics/discrete_probability.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace datalab::domain::statistics {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kHalfLogTwoPi = 0.91893853320467274178032973640562;
// 累加时每隔这么多项重新算一次质量函数，递推的舍入误差不会一路累积。
constexpr long long kReanchorInterval = 128;
// 一项不到当前和的这个比例时，它和它之后的项都改变不了结果。
constexpr double kNegligibleTerm = 1.0e-17;

// ln(n!) 与 Stirling 近似之差：ln(n!) − [ (n + ½)ln n − n + ½ln(2π) ]。
double stirling_error(double n)
{
    if (n <= 15.0) {
        return std::lgamma(n + 1.0) - (n + 0.5) * std::log(n) + n - kHalfLogTwoPi;
    }
    constexpr double s0 = 1.0 / 12.0;
    constexpr double s1 = 1.0 / 360.0;
    constexpr double s2 = 1.0 / 1260.0;
    constexpr double s3 = 1.0 / 1680.0;
    constexpr double s4 = 1.0 / 1188.0;
    const double nn = n * n;
    if (n > 500.0) {
        return (s0 - s1 / nn) / n;
    }
    if (n > 80.0) {
        return (s0 - (s1 - s2 / nn) / nn) / n;
    }
    if (n > 35.0) {
        return (s0 - (s1 - (s2 - s3 / nn) / nn) / nn) / n;
    }
    return (s0 - (s1 - (s2 - (s3 - s4 / nn) / nn) / nn) / nn) / n;
}

// 偏差项 x·ln(x / np) + np − x。直接算时 x·ln(x / np) 和 np − x 相消，改用
// v = (x − np) / (x + np) 的级数。Loader 原文只在 |v| < 0.1 时用级数；这里放宽到 0.5
//（级数最多三十项左右），|v| 在 0.1–0.5 之间的尾部也不相消。
double deviance_term(double x, double np)
{
    if (std::abs(x - np) < 0.5 * (x + np)) {
        double v = (x - np) / (x + np);
        double sum = (x - np) * v;
        double term = 2.0 * x * v;
        v *= v;
        for (int j = 1; j < 1000; ++j) {
            term *= v;
            const double next = sum + term / static_cast<double>(2 * j + 1);
            if (next == sum) {
                return next;
            }
            sum = next;
        }
        return sum;
    }
    return x * std::log(x / np) + np - x;
}

// 从 [first, last] 里离众数最近的一项出发向两侧累加。pmf(k) 给出第 k 项，
// ratio_up(k) 给出 pmf(k + 1) / pmf(k)。分布单峰，所以离开出发点后各项单调下降。
template <typename Pmf, typename RatioUp>
double sum_unimodal_range(long long first, long long last, long long mode,
                          const Pmf& pmf, const RatioUp& ratio_up)
{
    if (first > last) {
        return 0.0;
    }
    const long long anchor = std::clamp(mode, first, last);
    const double anchor_value = pmf(anchor);
    double sum = anchor_value;

    double term = anchor_value;
    long long steps = 0;
    for (long long k = anchor; k < last; ++k) {
        ++steps;
        term = steps % kReanchorInterval == 0 ? pmf(k + 1) : term * ratio_up(k);
        sum += term;
        if (term <= sum * kNegligibleTerm) {
            break;
        }
    }

    term = anchor_value;
    steps = 0;
    for (long long k = anchor; k > first; --k) {
        ++steps;
        term = steps % kReanchorInterval == 0 ? pmf(k - 1) : term / ratio_up(k - 1);
        sum += term;
        if (term <= sum * kNegligibleTerm) {
            break;
        }
    }
    return std::clamp(sum, 0.0, 1.0);
}

double poisson_range_impl(double mean, long long first, long long last)
{
    first = std::max<long long>(first, 0);
    if (first > last) {
        return 0.0;
    }
    if (!(mean > 0.0)) {
        return first == 0 ? 1.0 : 0.0;
    }
    const long long mode = static_cast<long long>(std::floor(mean));
    return sum_unimodal_range(
        first, last, mode,
        [mean](const long long k) {
            return poisson_pmf_accurate(static_cast<std::size_t>(k), mean);
        },
        [mean](const long long k) { return mean / (static_cast<double>(k) + 1.0); });
}

}  // namespace

double binomial_pmf_accurate(std::size_t k, std::size_t n, double p)
{
    if (k > n || !(p >= 0.0) || !(p <= 1.0)) {
        return 0.0;
    }
    if (p == 0.0) {
        return k == 0 ? 1.0 : 0.0;
    }
    if (p == 1.0) {
        return k == n ? 1.0 : 0.0;
    }
    const double size = static_cast<double>(n);
    if (k == 0) {
        return std::exp(size * std::log1p(-p));
    }
    if (k == n) {
        return std::exp(size * std::log(p));
    }
    const double x = static_cast<double>(k);
    const double rest = size - x;
    const double q = 1.0 - p;
    const double log_core = stirling_error(size) - stirling_error(x) - stirling_error(rest)
        - deviance_term(x, size * p) - deviance_term(rest, size * q);
    return std::exp(log_core) * std::sqrt(size / (kTwoPi * x * rest));
}

double poisson_pmf_accurate(std::size_t k, double mean)
{
    if (!(mean > 0.0)) {
        return k == 0 ? 1.0 : 0.0;
    }
    if (k == 0) {
        return std::exp(-mean);
    }
    const double x = static_cast<double>(k);
    return std::exp(-stirling_error(x) - deviance_term(x, mean)) / std::sqrt(kTwoPi * x);
}

double binomial_range_probability(std::size_t n, double p, long long first, long long last)
{
    const long long size = static_cast<long long>(n);
    first = std::max<long long>(first, 0);
    last = std::min(last, size);
    if (first > last || !(p >= 0.0) || !(p <= 1.0)) {
        return 0.0;
    }
    if (p == 0.0) {
        return first == 0 ? 1.0 : 0.0;
    }
    if (p == 1.0) {
        return last == size ? 1.0 : 0.0;
    }
    const double count = static_cast<double>(n);
    const long long mode = std::clamp<long long>(
        static_cast<long long>(std::floor((count + 1.0) * p)), 0, size);
    const double odds = p / (1.0 - p);
    return sum_unimodal_range(
        first, last, mode,
        [n, p](const long long k) {
            return binomial_pmf_accurate(static_cast<std::size_t>(k), n, p);
        },
        [count, odds](const long long k) {
            const double x = static_cast<double>(k);
            return (count - x) / (x + 1.0) * odds;
        });
}

double binomial_cdf_accurate(std::size_t k, std::size_t n, double p)
{
    if (k >= n) {
        return 1.0;
    }
    const long long upper = static_cast<long long>(k);
    const double mode = (static_cast<double>(n) + 1.0) * p;
    if (static_cast<double>(k) >= mode) {
        return std::clamp(
            1.0 - binomial_range_probability(n, p, upper + 1, static_cast<long long>(n)), 0.0, 1.0);
    }
    return binomial_range_probability(n, p, 0, upper);
}

double poisson_range_probability(double mean, long long first, long long last)
{
    return poisson_range_impl(mean, first, last);
}

double poisson_upper_tail_probability(double mean, long long first)
{
    return poisson_range_impl(mean, first, std::numeric_limits<long long>::max());
}

}  // namespace datalab::domain::statistics
