#include "domain/statistics/tolerance_intervals.h"

#include "domain/statistics/special_functions.h"

#include "domain/statistics/hypothesis_tests.h"
#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace datalab::domain::statistics {
namespace {

constexpr double kEpsilon = 1.0e-12;

void add_error(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

void add_info(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::info, code, message});
}

void add_warning(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::warning, code, message});
}

double regularized_gamma_q(double shape, double value)
{
    return upper_regularized_gamma(shape, value);
}

// 返回 cdf[k] = P(Bin(n, p) ≤ k)，k = 0..n。一次 O(n) 计算，供秩搜索复用。
std::vector<double> binomial_cdf_table(std::size_t n, double probability)
{
    const double count = static_cast<double>(n);
    const double log_p = std::log(probability);
    const double log_q = std::log1p(-probability);
    const double log_n_factorial = std::lgamma(count + 1.0);
    std::vector<double> cdf(n + 1, 0.0);
    double cumulative = 0.0;
    for (std::size_t k = 0; k <= n; ++k) {
        const double successes = static_cast<double>(k);
        const double log_pmf = log_n_factorial - std::lgamma(successes + 1.0)
            - std::lgamma(count - successes + 1.0)
            + successes * log_p + (count - successes) * log_q;
        cumulative += std::exp(log_pmf);
        cdf[k] = std::min(cumulative, 1.0);
    }
    return cdf;
}

// 在 1..max_rank 中找满足 confidence_of(rank) ≥ target 的最大秩；
// confidence_of 随秩单调不增。全部不满足时返回 1（区间取样本极值）。
template <typename ConfidenceOfRank>
std::size_t largest_rank_meeting_confidence(
    std::size_t max_rank, double target, ConfidenceOfRank confidence_of)
{
    std::size_t rank = 1;
    for (std::size_t candidate = 2; candidate <= max_rank; ++candidate) {
        if (confidence_of(candidate) + kEpsilon < target) {
            break;
        }
        rank = candidate;
    }
    return rank;
}

struct QuadratureRule {
    std::vector<double> nodes;
    std::vector<double> weights;
};

// 16 点 Gauss-Legendre 求积节点，[-1, 1] 上。
const QuadratureRule& gauss_legendre_16()
{
    static const QuadratureRule rule = [] {
        constexpr int order = 16;
        constexpr double pi = 3.14159265358979323846;
        QuadratureRule built;
        for (int index = 0; index < order; ++index) {
            double x = std::cos(pi * (index + 0.75) / (order + 0.5));
            double derivative = 1.0;
            for (int iteration = 0; iteration < 100; ++iteration) {
                double previous = 1.0;
                double current = x;
                for (int degree = 2; degree <= order; ++degree) {
                    const double next = ((2.0 * degree - 1.0) * x * current
                                         - (degree - 1.0) * previous) / degree;
                    previous = current;
                    current = next;
                }
                derivative = order * (x * current - previous) / (x * x - 1.0);
                const double step = current / derivative;
                x -= step;
                if (std::abs(step) < 1.0e-15) {
                    break;
                }
            }
            built.nodes.push_back(x);
            built.weights.push_back(2.0 / ((1.0 - x * x) * derivative * derivative));
        }
        return built;
    }();
    return rule;
}

// 把 [lower, upper] 分成 panels 段，返回各求积点和权重。
QuadratureRule composite_rule(double lower, double upper, int panels)
{
    const QuadratureRule& base = gauss_legendre_16();
    QuadratureRule rule;
    const double width = (upper - lower) / static_cast<double>(panels);
    for (int panel = 0; panel < panels; ++panel) {
        const double centre = lower + (static_cast<double>(panel) + 0.5) * width;
        for (std::size_t index = 0; index < base.nodes.size(); ++index) {
            rule.nodes.push_back(centre + 0.5 * width * base.nodes[index]);
            rule.weights.push_back(0.5 * width * base.weights[index]);
        }
    }
    return rule;
}

// 在 confidence_of 单调不减的前提下求 confidence_of(k) = target。
template <typename ConfidenceOfFactor>
double solve_increasing(double lower, double upper, double target, ConfidenceOfFactor confidence_of)
{
    int guard = 0;
    while (confidence_of(upper) < target) {
        lower = upper;
        upper *= 2.0;
        if (++guard > 60) {
            return std::numeric_limits<double>::quiet_NaN();
        }
    }
    for (int iteration = 0; iteration < 200; ++iteration) {
        const double middle = 0.5 * (lower + upper);
        if (confidence_of(middle) < target) {
            lower = middle;
        } else {
            upper = middle;
        }
        if (upper - lower <= 1.0e-14 * std::max(1.0, std::abs(upper))) {
            break;
        }
    }
    return 0.5 * (lower + upper);
}

}  // namespace

double normal_tolerance_factor_one_sided(
    const std::size_t n, const double coverage, const double confidence_level)
{
    if (n < 2 || !(coverage > 0.0 && coverage < 1.0)
        || !(confidence_level > 0.0 && confidence_level < 1.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double count = static_cast<double>(n);
    const double nu = count - 1.0;
    const double root_n = std::sqrt(count);
    const double delta = standard_normal_quantile(coverage) * root_n;
    // U = √(χ²_ν/ν) 的密度集中在 1 附近，宽度约 1/√(2ν)。
    const double spread = 9.0 / std::sqrt(2.0 * nu);
    const QuadratureRule rule = composite_rule(std::max(0.0, 1.0 - spread), 1.0 + spread, 48);
    const double log_constant = std::log(2.0) + 0.5 * nu * std::log(0.5 * nu)
        - std::lgamma(0.5 * nu);
    std::vector<double> density(rule.nodes.size(), 0.0);
    for (std::size_t index = 0; index < rule.nodes.size(); ++index) {
        const double u = rule.nodes[index];
        density[index] = rule.weights[index]
            * std::exp(log_constant + (nu - 1.0) * std::log(u) - 0.5 * nu * u * u);
    }
    // P(T' ≤ k√n) = E[Φ(k√n·U − δ)]。
    const auto confidence_of = [&](const double factor) {
        double sum = 0.0;
        for (std::size_t index = 0; index < rule.nodes.size(); ++index) {
            sum += density[index]
                * standard_normal_cdf(factor * root_n * rule.nodes[index] - delta);
        }
        return sum;
    };
    const double start = std::max(1.0, std::abs(delta) / root_n + 1.0);
    if (confidence_of(-start) >= confidence_level) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // 把求解区间平移到正半轴，便于倍增上界。
    const double shifted = solve_increasing(
        0.0, 2.0 * start, confidence_level,
        [&](const double value) { return confidence_of(value - start); });
    return shifted - start;
}

double normal_tolerance_factor_two_sided(
    const std::size_t n, const double coverage, const double confidence_level)
{
    if (n < 2 || !(coverage > 0.0 && coverage < 1.0)
        || !(confidence_level > 0.0 && confidence_level < 1.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    constexpr double pi = 3.14159265358979323846;
    constexpr double sqrt_two = 1.41421356237309504880;
    const double count = static_cast<double>(n);
    const double nu = count - 1.0;
    const QuadratureRule rule = composite_rule(0.0, 10.0 / std::sqrt(count), 16);
    std::vector<double> radius_squared(rule.nodes.size(), 0.0);
    std::vector<double> weight(rule.nodes.size(), 0.0);
    for (std::size_t index = 0; index < rule.nodes.size(); ++index) {
        const double z = rule.nodes[index];
        const auto content = [z](const double radius) {
            return 0.5 * (std::erfc((z - radius) / sqrt_two)
                          - std::erfc((z + radius) / sqrt_two));
        };
        double lower = 0.0;
        double upper = z + 12.0;
        for (int iteration = 0; iteration < 200; ++iteration) {
            const double middle = 0.5 * (lower + upper);
            if (content(middle) < coverage) {
                lower = middle;
            } else {
                upper = middle;
            }
            if (upper - lower <= 1.0e-15 * std::max(1.0, upper)) {
                break;
            }
        }
        const double radius = 0.5 * (lower + upper);
        radius_squared[index] = radius * radius;
        weight[index] = rule.weights[index] * 2.0 * std::sqrt(count / (2.0 * pi))
            * std::exp(-0.5 * count * z * z);
    }
    const auto confidence_of = [&](const double factor) {
        double sum = 0.0;
        for (std::size_t index = 0; index < rule.nodes.size(); ++index) {
            sum += weight[index] * regularized_gamma_q(
                0.5 * nu, 0.5 * nu * radius_squared[index] / (factor * factor));
        }
        return sum;
    };
    return solve_increasing(1.0e-6, 4.0, confidence_level, confidence_of);
}

ToleranceIntervalResult normal_tolerance_interval(
    const std::vector<double>& values,
    const std::vector<std::size_t>& source_rows,
    double coverage,
    double confidence_level,
    const std::string& interval_type)
{
    ToleranceIntervalResult result;
    result.coverage = coverage;
    result.confidence_level = confidence_level;
    result.interval_type = interval_type.empty() ? "two_sided" : interval_type;
    result.assumption_status = "not_verified";
    std::vector<double> finite;
    finite.reserve(values.size());
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (std::isfinite(values[index])) {
            finite.push_back(values[index]);
            if (index < source_rows.size()) {
                result.source_rows.push_back(source_rows[index]);
            } else {
                result.source_rows.push_back(index);
            }
        } else {
            ++result.missing_count;
        }
    }
    result.valid_count = finite.size();
    if (!(coverage > 0.0 && coverage < 1.0)
        || !(confidence_level > 0.0 && confidence_level < 1.0)) {
        add_error(result.diagnostics, "invalid_tolerance_parameters",
                  "覆盖率与置信水平必须为 (0,1) 内的有限数。");
        return result;
    }
    if (finite.size() < 2) {
        add_error(result.diagnostics, "insufficient_data",
                  "正态容差区间至少需要两个有限观测。");
        return result;
    }
    result.mean = std::accumulate(finite.cbegin(), finite.cend(), 0.0)
        / static_cast<double>(finite.size());
    double sum_sq = 0.0;
    for (const double value : finite) {
        const double difference = value - result.mean;
        sum_sq += difference * difference;
    }
    result.sample_standard_deviation = std::sqrt(
        sum_sq / static_cast<double>(finite.size() - 1));
    if (!(result.sample_standard_deviation > 0.0)) {
        add_error(result.diagnostics, "zero_variance",
                  "样本标准差为 0，无法计算容差区间。");
        return result;
    }

    const std::string type = result.interval_type;
    if (type == "lower" || type == "less" || type == "upper" || type == "greater") {
        const double factor = normal_tolerance_factor_one_sided(
            finite.size(), coverage, confidence_level);
        if (!std::isfinite(factor)) {
            add_error(result.diagnostics, "tolerance_factor_not_computed",
                      "单侧容差因子无法计算。");
            return result;
        }
        result.k_factor = factor;
        result.method = "noncentral_t_one_sided";
        if (type == "lower" || type == "less") {
            result.lower = result.mean - *result.k_factor * result.sample_standard_deviation;
        } else {
            result.upper = result.mean + *result.k_factor * result.sample_standard_deviation;
        }
        return result;
    }

    const double factor = normal_tolerance_factor_two_sided(
        finite.size(), coverage, confidence_level);
    if (!std::isfinite(factor)) {
        add_error(result.diagnostics, "tolerance_factor_not_computed",
                  "双侧容差因子无法计算。");
        return result;
    }
    result.k_factor = factor;
    result.method = "exact_two_sided";
    result.lower = result.mean - *result.k_factor * result.sample_standard_deviation;
    result.upper = result.mean + *result.k_factor * result.sample_standard_deviation;
    return result;
}

ToleranceIntervalResult nonparametric_tolerance_interval(
    const std::vector<double>& values,
    const std::vector<std::size_t>& source_rows,
    double coverage,
    double confidence_level,
    const std::string& interval_type)
{
    ToleranceIntervalResult result;
    result.coverage = coverage;
    result.confidence_level = confidence_level;
    result.interval_type = interval_type.empty() ? "two_sided" : interval_type;
    result.assumption_status = "not_verified";
    result.method = "order_statistic_nonparametric";
    result.method_family = "nonparametric";
    std::vector<double> finite;
    finite.reserve(values.size());
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (std::isfinite(values[index])) {
            finite.push_back(values[index]);
            result.source_rows.push_back(index < source_rows.size() ? source_rows[index] : index);
        } else {
            ++result.missing_count;
        }
    }
    result.valid_count = finite.size();
    if (!(coverage > 0.0 && coverage < 1.0)
        || !(confidence_level > 0.0 && confidence_level < 1.0)) {
        add_error(result.diagnostics, "invalid_tolerance_parameters",
                  "覆盖率与置信水平必须为 (0,1) 内的有限数。");
        return result;
    }
    if (finite.size() < 2) {
        add_error(result.diagnostics, "insufficient_data",
                  "非参数容差区间至少需要两个有限观测。");
        return result;
    }
    std::sort(finite.begin(), finite.end());
    result.mean = std::accumulate(finite.cbegin(), finite.cend(), 0.0)
        / static_cast<double>(finite.size());
    double sum_sq = 0.0;
    for (const double value : finite) {
        const double difference = value - result.mean;
        sum_sq += difference * difference;
    }
    result.sample_standard_deviation = std::sqrt(
        sum_sq / static_cast<double>(finite.size() - 1));

    // 顺序统计量的覆盖率服从 Beta 分布，置信度可写成二项累积概率（Y ~ Bin(n, p)）：
    //   单侧 x(r) 或 x(n-r+1)：P(覆盖率 ≥ p) = P(Y ≤ n - r)
    //   双侧 [x(r), x(n-r+1)]：P(覆盖率 ≥ p) = P(Y ≤ n - 2r)
    // 取满足目标置信水平的最大 r（最窄区间）；r = 1 仍不满足时如实报告达到的置信水平。
    const std::size_t n = finite.size();
    const std::vector<double> cdf = binomial_cdf_table(n, coverage);
    const std::string type = result.interval_type;
    const bool one_sided_lower = type == "lower" || type == "less";
    const bool one_sided_upper = type == "upper" || type == "greater";
    std::size_t rank = 1;
    if (one_sided_lower || one_sided_upper) {
        const auto confidence_of = [&cdf, n](std::size_t r) { return cdf[n - r]; };
        rank = largest_rank_meeting_confidence(n, confidence_level, confidence_of);
        result.achieved_confidence = confidence_of(rank);
        if (one_sided_lower) {
            result.lower = finite[rank - 1];
        } else {
            result.upper = finite[n - rank];
        }
    } else {
        const auto confidence_of = [&cdf, n](std::size_t r) { return cdf[n - 2 * r]; };
        rank = largest_rank_meeting_confidence(n / 2, confidence_level, confidence_of);
        result.achieved_confidence = confidence_of(rank);
        result.lower = finite[rank - 1];
        result.upper = finite[n - rank];
    }

    if (*result.achieved_confidence + kEpsilon < confidence_level) {
        add_warning(result.diagnostics, "nonparametric_sample_size_limited",
                    "样本量不足以达到目标置信水平：区间已取样本极值，"
                    "实际达到的置信水平低于要求（见 Achieved 列）。");
    }
    return result;
}

}  // namespace datalab::domain::statistics
