#include "domain/statistics/proportion_test.h"

#include "domain/statistics/attribute_capability.h"
#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace datalab::domain::statistics {
namespace {

void add_error(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

void add_warning(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::warning, code, message});
}

// ln C(n, k)。用 lgamma 是 O(1)；逐项累加在 n 达到 1e5 以上时会让精确检验卡住界面。
double log_combination(std::size_t n, std::size_t k)
{
    if (k > n) {
        return -std::numeric_limits<double>::infinity();
    }
    return std::lgamma(static_cast<double>(n) + 1.0)
        - std::lgamma(static_cast<double>(k) + 1.0)
        - std::lgamma(static_cast<double>(n - k) + 1.0);
}

double binomial_pmf(std::size_t x, std::size_t n, double p)
{
    if (p == 0.0) {
        return x == 0 ? 1.0 : 0.0;
    }
    if (p == 1.0) {
        return x == n ? 1.0 : 0.0;
    }
    return std::exp(log_combination(n, x)
        + static_cast<double>(x) * std::log(p)
        + static_cast<double>(n - x) * std::log(1.0 - p));
}

double binomial_cdf_le(std::size_t x, std::size_t n, double p)
{
    if (x >= n) {
        return 1.0;
    }
    if (p == 0.0) {
        return 1.0;
    }
    if (p == 1.0) {
        return 0.0;
    }
    // 总是累加“远离均值”的那一侧尾部：项值单调递减，可用 O(1) 的递推逐项得到，
    // 并在项值对总和不再有贡献时提前结束。另一侧用 1 减去它。
    const double mean = static_cast<double>(n) * p;
    if (static_cast<double>(x) <= mean) {
        // 下尾：P(k−1) = P(k) · k(1−p) / ((n−k+1)p)
        double term = binomial_pmf(x, n, p);
        double sum = term;
        const double ratio = (1.0 - p) / p;
        for (std::size_t index = x; index > 0; --index) {
            term *= static_cast<double>(index) / static_cast<double>(n - index + 1) * ratio;
            sum += term;
            if (term < sum * 1.0e-17) {
                break;
            }
        }
        return std::clamp(sum, 0.0, 1.0);
    }
    // 上尾 P(X ≥ x+1)：P(k+1) = P(k) · (n−k)p / ((k+1)(1−p))
    double term = binomial_pmf(x + 1, n, p);
    double upper = term;
    const double ratio = p / (1.0 - p);
    for (std::size_t index = x + 1; index < n; ++index) {
        term *= static_cast<double>(n - index) / static_cast<double>(index + 1) * ratio;
        upper += term;
        if (term < upper * 1.0e-17) {
            break;
        }
    }
    return std::clamp(1.0 - upper, 0.0, 1.0);
}

double binomial_cdf_ge(std::size_t x, std::size_t n, double p)
{
    if (x == 0) {
        return 1.0;
    }
    if (x > n) {
        return 0.0;
    }
    return std::clamp(1.0 - binomial_cdf_le(x - 1, n, p), 0.0, 1.0);
}

// 比较两个尾部概率时允许的相对误差，避免恰好相等的情形被舍入误差翻转。
constexpr double kTailTolerance = 1.0e-10;

// 调整的 Blaker P 值函数在“下侧”的取值：要求 P(X ≥ x | p) < P(X ≤ x | p)。
// Blaker 的原始函数 f(p) = P(X ≥ x) + P(X ≤ q)，q 是满足 P(X ≤ q) ≤ P(X ≥ x) 的最大整数。
// f 在 q 不变的每一段内先降后升，在 q 增大的断点 b_q 处向上跳到 2·P(X ≥ x | b_q)，
// 所以它的最小单峰上界（Klaschka & Reiczigel 2021）是
//   f*(p) = max( f(p), 2·P(X ≥ x | b_q) )，b_q 是 P(X ≤ q | b) = P(X ≥ x | b) 的根。
double adjusted_blaker_lower_side(std::size_t x, std::size_t n, double p)
{
    if (x == 0) {
        return 1.0;
    }
    const double upper_tail = binomial_cdf_ge(x, n, p);
    const double limit = upper_tail * (1.0 + kTailTolerance);
    if (binomial_cdf_le(0, n, p) > limit) {
        return std::min(1.0, upper_tail);
    }
    std::size_t low = 0;
    std::size_t high = x - 1;
    while (low < high) {
        const std::size_t middle = low + (high - low + 1) / 2;
        if (binomial_cdf_le(middle, n, p) <= limit) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    const std::size_t q = low;
    const double opposite_tail = binomial_cdf_le(q, n, p);
    const double value = upper_tail + opposite_tail;
    double breakpoint = p;
    if (opposite_tail < upper_tail * (1.0 - kTailTolerance)) {
        double left = 0.0;
        double right = p;
        for (int iteration = 0; iteration < 100; ++iteration) {
            const double middle = 0.5 * (left + right);
            if (binomial_cdf_le(q, n, middle) > binomial_cdf_ge(x, n, middle)) {
                left = middle;
            } else {
                right = middle;
            }
        }
        breakpoint = right;
    }
    return std::min(1.0, std::max(value, 2.0 * binomial_cdf_ge(x, n, breakpoint)));
}

double adjusted_blaker_p_value(std::size_t x, std::size_t n, double p)
{
    const double upper_tail = binomial_cdf_ge(x, n, p);
    const double lower_tail = binomial_cdf_le(x, n, p);
    if (upper_tail < lower_tail * (1.0 - kTailTolerance)) {
        return adjusted_blaker_lower_side(x, n, p);
    }
    if (lower_tail < upper_tail * (1.0 - kTailTolerance)) {
        return adjusted_blaker_lower_side(n - x, n, 1.0 - p);
    }
    return 1.0;
}

// 置信下限：f*(p) > α 的最小 p。f* 在下侧单调不减，可以直接二分。
double adjusted_blaker_lower_limit(std::size_t x, std::size_t n, double alpha)
{
    if (x == 0) {
        return 0.0;
    }
    double left = 0.0;
    double right = static_cast<double>(x) / static_cast<double>(n);
    for (int iteration = 0; iteration < 100; ++iteration) {
        const double middle = 0.5 * (left + right);
        const bool lower_side = binomial_cdf_ge(x, n, middle)
            < binomial_cdf_le(x, n, middle) * (1.0 - kTailTolerance);
        const double value = lower_side ? adjusted_blaker_lower_side(x, n, middle) : 1.0;
        if (value > alpha) {
            right = middle;
        } else {
            left = middle;
        }
    }
    return 0.5 * (left + right);
}

}  // namespace

OneProportionResult one_proportion_test(
    std::size_t events,
    std::size_t trials,
    double hypothesized,
    double confidence_level,
    TestAlternative alternative,
    ProportionMethod method,
    std::size_t row_count,
    std::size_t missing_count)
{
    OneProportionResult result;
    result.events = events;
    result.trials = trials;
    result.row_count = row_count;
    result.missing_count = missing_count;
    result.hypothesized = hypothesized;
    result.confidence_level = confidence_level;
    result.alternative = alternative;
    if (method == ProportionMethod::normal) {
        result.method = "normal";
        result.ci_method = "wald";
    } else if (method == ProportionMethod::wilson) {
        result.method = "wilson";
        result.ci_method = "wilson_score";
    } else if (method == ProportionMethod::agresti_coull) {
        result.method = "agresti_coull";
        result.ci_method = "agresti_coull";
    } else if (method == ProportionMethod::blaker) {
        // 单侧备择时 Minitab 仍用 Clopper-Pearson。
        result.method = "blaker";
        result.ci_method = alternative == TestAlternative::two_sided
            ? "adjusted_blaker" : "clopper_pearson";
    } else {
        result.method = "exact";
        result.ci_method = "clopper_pearson";
    }
    if (!(confidence_level > 0.0 && confidence_level < 1.0)) {
        add_error(result.diagnostics, "invalid_confidence_level",
                  "置信水平必须大于 0 且小于 1。");
        return result;
    }
    if (trials == 0 || events > trials) {
        add_error(result.diagnostics, "invalid_proportion_counts",
                  "单比例检验要求试验数大于 0，且事件数不能超过试验数。");
        return result;
    }
    if (!(hypothesized > 0.0 && hypothesized < 1.0)) {
        add_error(result.diagnostics, "invalid_hypothesized_proportion",
                  "假设比例必须位于 (0, 1) 内。");
        return result;
    }
    result.proportion = static_cast<double>(events) / static_cast<double>(trials);
    if (row_count > 1) {
        add_warning(result.diagnostics, "summarized_from_multiple_rows",
                    "已将多行事件数/试验数求和后再做单比例检验。");
    }
    if (missing_count > 0) {
        add_warning(result.diagnostics, "missing_values",
                    "跳过了缺失或非法单元格。");
    }
    const double alpha = 1.0 - confidence_level;
    const double interval_alpha = alternative == TestAlternative::two_sided
        ? alpha : std::min(0.999999, 2.0 * alpha);
    if (method == ProportionMethod::blaker && alternative == TestAlternative::two_sided) {
        result.confidence_lower = adjusted_blaker_lower_limit(events, trials, alpha);
        result.confidence_upper =
            1.0 - adjusted_blaker_lower_limit(trials - events, trials, alpha);
        result.p_value = adjusted_blaker_p_value(events, trials, hypothesized);
        return result;
    }
    if (method == ProportionMethod::exact || method == ProportionMethod::blaker) {
        const auto interval = clopper_pearson_interval(
            static_cast<double>(events), static_cast<double>(trials), interval_alpha);
        if (alternative == TestAlternative::less) {
            result.confidence_upper = interval.upper;
        } else if (alternative == TestAlternative::greater) {
            result.confidence_lower = interval.lower;
        } else {
            result.confidence_lower = interval.lower;
            result.confidence_upper = interval.upper;
        }
        const double lower_tail = binomial_cdf_le(events, trials, hypothesized);
        const double upper_tail = binomial_cdf_ge(events, trials, hypothesized);
        if (alternative == TestAlternative::less) {
            result.p_value = lower_tail;
        } else if (alternative == TestAlternative::greater) {
            result.p_value = upper_tail;
        } else {
            result.p_value = std::min(1.0, 2.0 * std::min(lower_tail, upper_tail));
        }
        return result;
    }

    const double n = static_cast<double>(trials);
    const double null_variance = hypothesized * (1.0 - hypothesized) / n;
    if (!(null_variance > 0.0)) {
        add_error(result.diagnostics, "zero_proportion_variance",
                  "假设比例标准误为 0，无法计算正态近似检验。");
        return result;
    }
    result.z_statistic = (result.proportion - hypothesized) / std::sqrt(null_variance);
    const double cdf = standard_normal_cdf(*result.z_statistic);
    result.p_value = alternative == TestAlternative::less
        ? cdf
        : alternative == TestAlternative::greater
            ? 1.0 - cdf
            : std::clamp(2.0 * (standard_normal_upper_tail(std::abs(*result.z_statistic))),
                         0.0, 1.0);

    const double critical = alternative == TestAlternative::two_sided
        ? standard_normal_quantile(0.5 + confidence_level / 2.0)
        : standard_normal_quantile(confidence_level);

    if (method == ProportionMethod::wilson) {
        const double z2 = critical * critical;
        const double denom = 1.0 + z2 / n;
        const double center = (result.proportion + z2 / (2.0 * n)) / denom;
        const double half = critical
            * std::sqrt(result.proportion * (1.0 - result.proportion) / n
                        + z2 / (4.0 * n * n))
            / denom;
        double lower = center - half;
        double upper = center + half;
        if (events == 0) {
            lower = 0.0;
        }
        if (events == trials) {
            upper = 1.0;
        }
        lower = std::clamp(lower, 0.0, 1.0);
        upper = std::clamp(upper, 0.0, 1.0);
        if (alternative == TestAlternative::less) {
            result.confidence_upper = upper;
        } else if (alternative == TestAlternative::greater) {
            result.confidence_lower = lower;
        } else {
            result.confidence_lower = lower;
            result.confidence_upper = upper;
        }
        return result;
    }

    if (method == ProportionMethod::agresti_coull) {
        const double z2 = critical * critical;
        const double n_tilde = n + z2;
        const double p_tilde = (static_cast<double>(events) + z2 / 2.0) / n_tilde;
        const double se_tilde = std::sqrt(p_tilde * (1.0 - p_tilde) / n_tilde);
        double lower = p_tilde - critical * se_tilde;
        double upper = p_tilde + critical * se_tilde;
        if (events == 0) {
            lower = 0.0;
        }
        if (events == trials) {
            upper = 1.0;
        }
        lower = std::clamp(lower, 0.0, 1.0);
        upper = std::clamp(upper, 0.0, 1.0);
        if (alternative == TestAlternative::less) {
            result.confidence_upper = upper;
        } else if (alternative == TestAlternative::greater) {
            result.confidence_lower = lower;
        } else {
            result.confidence_lower = lower;
            result.confidence_upper = upper;
        }
        return result;
    }

    const double sample_variance =
        result.proportion * (1.0 - result.proportion) / n;
    if (!(sample_variance > 0.0)) {
        add_error(result.diagnostics, "zero_proportion_variance",
                  "样本比例为 0 或 1，无法计算 Wald 置信区间。");
        return result;
    }
    const double se = std::sqrt(sample_variance);
    if (alternative == TestAlternative::less) {
        result.confidence_upper = result.proportion + critical * se;
    } else if (alternative == TestAlternative::greater) {
        result.confidence_lower = result.proportion - critical * se;
    } else {
        result.confidence_lower = result.proportion - critical * se;
        result.confidence_upper = result.proportion + critical * se;
    }
    const double expected_events = n * hypothesized;
    const double expected_nonevents = n * (1.0 - hypothesized);
    // The test uses the null proportion; the Wald interval uses the sample proportion.
    if (expected_events < 5.0 || expected_nonevents < 5.0
        || events < 5 || trials - events < 5) {
        add_warning(result.diagnostics, "small_count_normal_approximation",
                    "实际或原假设下的事件数或非事件数小于 5，正态近似可能不准确。");
    }
    return result;
}

}  // namespace datalab::domain::statistics
