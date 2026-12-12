#include "domain/statistics/studentized_range.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace datalab::domain::statistics {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double sqrt_two = 1.41421356237309504880;

struct GaussLegendreRule {
    std::vector<double> nodes;
    std::vector<double> weights;
};

GaussLegendreRule make_rule(int order)
{
    GaussLegendreRule rule;
    rule.nodes.resize(static_cast<std::size_t>(order));
    rule.weights.resize(static_cast<std::size_t>(order));
    for (int index = 0; index < order; ++index) {
        double x = std::cos(pi * (static_cast<double>(index) + 0.75)
                            / (static_cast<double>(order) + 0.5));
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
        rule.nodes[static_cast<std::size_t>(index)] = x;
        rule.weights[static_cast<std::size_t>(index)] =
            2.0 / ((1.0 - x * x) * derivative * derivative);
    }
    return rule;
}

const GaussLegendreRule& inner_rule()
{
    static const GaussLegendreRule rule = make_rule(12);
    return rule;
}

const GaussLegendreRule& outer_rule()
{
    static const GaussLegendreRule rule = make_rule(16);
    return rule;
}

double upper_normal_tail(double z)
{
    return 0.5 * std::erfc(z / sqrt_two);
}

// k 个独立标准正态的极差的分布函数：
// W(w) = k ∫ φ(z) [Φ(z) − Φ(z − w)]^(k−1) dz。
double normal_range_cdf(double width, double group_count)
{
    if (!(width > 0.0)) {
        return 0.0;
    }
    constexpr double lower_limit = -8.5;
    constexpr double panel_width = 0.5;
    constexpr int panel_count = 34;
    const GaussLegendreRule& rule = inner_rule();
    double total = 0.0;
    for (int panel = 0; panel < panel_count; ++panel) {
        const double left = lower_limit + panel_width * panel;
        for (std::size_t node = 0; node < rule.nodes.size(); ++node) {
            const double z = left + 0.5 * panel_width * (rule.nodes[node] + 1.0);
            // z − w > 0 时两个 Φ 都接近 1，改用右尾相减避免抵消。
            const double mass = z - width > 0.0
                ? upper_normal_tail(z - width) - upper_normal_tail(z)
                : upper_normal_tail(-z) - upper_normal_tail(width - z);
            if (!(mass > 0.0)) {
                continue;
            }
            const double density = std::exp(-0.5 * z * z) / std::sqrt(2.0 * pi);
            total += 0.5 * panel_width * rule.weights[node] * group_count * density
                * std::pow(mass, group_count - 1.0);
        }
    }
    return std::clamp(total, 0.0, 1.0);
}

bool valid_parameters(double group_count, double degrees_of_freedom)
{
    return std::isfinite(group_count) && group_count >= 2.0
        && degrees_of_freedom > 0.0 && !std::isnan(degrees_of_freedom);
}

}  // namespace

double studentized_range_cdf(double q, double group_count, double degrees_of_freedom)
{
    if (!valid_parameters(group_count, degrees_of_freedom) || std::isnan(q)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (!(q > 0.0)) {
        return 0.0;
    }
    if (!std::isfinite(q)) {
        return 1.0;
    }
    if (degrees_of_freedom > 1.0e7) {
        return normal_range_cdf(q, group_count);
    }
    // s = sqrt(χ²_df / df) 的密度：2 (df/2)^(df/2) / Γ(df/2) · s^(df−1) · exp(−df s² / 2)。
    // s 的标准差约为 1 / sqrt(2 df)，在均值两侧各取 9 个标准差积分。
    const double half_width = 9.0 / std::sqrt(2.0 * degrees_of_freedom);
    const double lower = std::max(0.0, 1.0 - half_width);
    const double upper = 1.0 + half_width;
    constexpr int panel_count = 32;
    const double step = (upper - lower) / panel_count;
    const double log_constant = std::log(2.0)
        + 0.5 * degrees_of_freedom * std::log(0.5 * degrees_of_freedom)
        - std::lgamma(0.5 * degrees_of_freedom);
    const GaussLegendreRule& rule = outer_rule();
    double total = 0.0;
    for (int panel = 0; panel < panel_count; ++panel) {
        const double left = lower + step * panel;
        for (std::size_t node = 0; node < rule.nodes.size(); ++node) {
            const double s = left + 0.5 * step * (rule.nodes[node] + 1.0);
            if (!(s > 0.0)) {
                continue;
            }
            const double density = std::exp(
                log_constant + (degrees_of_freedom - 1.0) * std::log(s)
                - 0.5 * degrees_of_freedom * s * s);
            if (!(density > 0.0)) {
                continue;
            }
            total += 0.5 * step * rule.weights[node] * density
                * normal_range_cdf(q * s, group_count);
        }
    }
    return std::clamp(total, 0.0, 1.0);
}

double studentized_range_upper_tail(double q, double group_count, double degrees_of_freedom)
{
    const double cdf = studentized_range_cdf(q, group_count, degrees_of_freedom);
    if (std::isnan(cdf)) {
        return cdf;
    }
    return std::clamp(1.0 - cdf, 0.0, 1.0);
}

double studentized_range_quantile(
    double probability, double group_count, double degrees_of_freedom)
{
    if (!valid_parameters(group_count, degrees_of_freedom)
        || !(probability > 0.0 && probability < 1.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double lower = 0.0;
    double upper = 4.0;
    double lower_value = -probability;
    double upper_value =
        studentized_range_cdf(upper, group_count, degrees_of_freedom) - probability;
    while (upper_value < 0.0) {
        lower = upper;
        lower_value = upper_value;
        upper *= 2.0;
        if (upper > 1.0e12) {
            return std::numeric_limits<double>::infinity();
        }
        upper_value =
            studentized_range_cdf(upper, group_count, degrees_of_freedom) - probability;
    }
    // Illinois 法（带保护的割线法），退化时等同二分。
    int last_side = 0;
    for (int iteration = 0; iteration < 80; ++iteration) {
        if (upper - lower < 1.0e-10 * std::max(1.0, upper)) {
            break;
        }
        double candidate = (lower * upper_value - upper * lower_value)
            / (upper_value - lower_value);
        if (!std::isfinite(candidate) || candidate <= lower || candidate >= upper) {
            candidate = 0.5 * (lower + upper);
        }
        const double value =
            studentized_range_cdf(candidate, group_count, degrees_of_freedom) - probability;
        if (value == 0.0) {
            return candidate;
        }
        if (value < 0.0) {
            lower = candidate;
            lower_value = value;
            if (last_side == -1) {
                upper_value *= 0.5;
            }
            last_side = -1;
        } else {
            upper = candidate;
            upper_value = value;
            if (last_side == 1) {
                lower_value *= 0.5;
            }
            last_side = 1;
        }
    }
    return 0.5 * (lower + upper);
}

}  // namespace datalab::domain::statistics
