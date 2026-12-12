#include "domain/statistics/oc_curves.h"

#include "domain/statistics/discrete_probability.h"
#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace datalab::domain::statistics {
namespace {

constexpr std::size_t kMaximumSeries = 6;
constexpr std::size_t kMaximumSubgroupSize = 100000;
// 判断 n·UCL、n·LCL 是不是整数时容许的浮点误差。
constexpr double kBoundaryTolerance = 1.0e-9;

void add_error(OcCurveResult& result, const char* code, const std::string& message)
{
    result.diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

double run_length(double signal_probability)
{
    return signal_probability > 0.0
        ? 1.0 / signal_probability : std::numeric_limits<double>::infinity();
}

bool valid_sizes(OcCurveResult& result, const std::vector<std::size_t>& sizes)
{
    if (sizes.empty()) {
        add_error(result, "oc_no_subgroup_size", "请至少给出一个子组大小。");
        return false;
    }
    if (sizes.size() > kMaximumSeries) {
        add_error(result, "oc_too_many_sizes",
                  "一次最多比较 " + std::to_string(kMaximumSeries) + " 个子组大小。");
        return false;
    }
    for (const std::size_t size : sizes) {
        if (size == 0 || size > kMaximumSubgroupSize) {
            add_error(result, "oc_bad_subgroup_size",
                      "子组大小必须在 1 到 " + std::to_string(kMaximumSubgroupSize) + " 之间。");
            return false;
        }
    }
    return true;
}

bool valid_multiplier(OcCurveResult& result, double sigma_multiplier, std::size_t step_count)
{
    if (!(sigma_multiplier > 0.0) || !std::isfinite(sigma_multiplier)) {
        add_error(result, "oc_bad_multiplier", "控制限的 Sigma 倍数必须大于 0。");
        return false;
    }
    if (step_count == 0) {
        add_error(result, "oc_bad_grid", "曲线至少要有两个点。");
        return false;
    }
    return true;
}

}  // namespace

OcCurveResult oc_curve_xbar(
    const std::vector<std::size_t>& subgroup_sizes,
    double sigma_multiplier,
    double max_shift,
    std::size_t step_count)
{
    OcCurveResult result;
    result.kind = "xbar";
    result.sigma_multiplier = sigma_multiplier;
    if (!valid_sizes(result, subgroup_sizes) || !valid_multiplier(result, sigma_multiplier, step_count)) {
        return result;
    }
    if (!(max_shift > 0.0) || !std::isfinite(max_shift)) {
        add_error(result, "oc_bad_shift", "最大偏移量必须大于 0。");
        return result;
    }
    for (const std::size_t size : subgroup_sizes) {
        OcCurveSeries series;
        series.label = "n = " + std::to_string(size);
        series.subgroup_size = size;
        series.lower_limit = -sigma_multiplier;
        series.upper_limit = sigma_multiplier;
        const double root = std::sqrt(static_cast<double>(size));
        for (std::size_t step = 0; step <= step_count; ++step) {
            OcCurvePoint point;
            point.x = max_shift * static_cast<double>(step) / static_cast<double>(step_count);
            // 直接算两侧的尾部概率，β 接近 1 时 1 − β 不丢精度。
            const double upper_edge = sigma_multiplier - point.x * root;
            const double lower_edge = -sigma_multiplier - point.x * root;
            const double signal = standard_normal_upper_tail(upper_edge)
                + standard_normal_cdf(lower_edge);
            // 偏移大到上控制限落在均值左侧时 β 很小，改成两个左尾相减，不经过 1 − 报警概率。
            point.beta = upper_edge < 0.0
                ? std::clamp(standard_normal_cdf(upper_edge) - standard_normal_cdf(lower_edge), 0.0, 1.0)
                : std::clamp(1.0 - signal, 0.0, 1.0);
            point.arl = run_length(signal);
            series.points.push_back(point);
        }
        series.false_alarm_probability = 1.0 - series.points.front().beta;
        series.in_control_arl = series.points.front().arl;
        result.series.push_back(std::move(series));
    }
    return result;
}

OcCurveResult oc_curve_p(
    double in_control_proportion,
    const std::vector<std::size_t>& subgroup_sizes,
    double sigma_multiplier,
    std::size_t step_count)
{
    OcCurveResult result;
    result.kind = "p";
    result.sigma_multiplier = sigma_multiplier;
    result.in_control_value = in_control_proportion;
    if (!valid_sizes(result, subgroup_sizes) || !valid_multiplier(result, sigma_multiplier, step_count)) {
        return result;
    }
    if (!(in_control_proportion > 0.0) || !(in_control_proportion < 1.0)) {
        add_error(result, "oc_bad_proportion", "受控时的不合格品率 p0 必须在 0 和 1 之间（不含两端）。");
        return result;
    }
    for (const std::size_t size : subgroup_sizes) {
        const double count = static_cast<double>(size);
        const double half_width = sigma_multiplier
            * std::sqrt(in_control_proportion * (1.0 - in_control_proportion) / count);
        OcCurveSeries series;
        series.label = "n = " + std::to_string(size);
        series.subgroup_size = size;
        series.lower_limit = std::max(0.0, in_control_proportion - half_width);
        series.upper_limit = std::min(1.0, in_control_proportion + half_width);
        // 不报警：LCL ≤ D/n ≤ UCL，即 ⌈n·LCL⌉ ≤ D ≤ ⌊n·UCL⌋。
        const long long first =
            static_cast<long long>(std::ceil(count * series.lower_limit - kBoundaryTolerance));
        const long long last =
            static_cast<long long>(std::floor(count * series.upper_limit + kBoundaryTolerance));
        // β 和报警概率各自直接求和，两边都不经过 1 − x：β 很小或报警概率很小时都保留有效数字。
        const auto signal_probability = [size, first, last](const double p) {
            return std::clamp(
                binomial_range_probability(size, p, 0, first - 1)
                    + binomial_range_probability(size, p, last + 1, static_cast<long long>(size)),
                0.0, 1.0);
        };
        for (std::size_t step = 0; step <= step_count; ++step) {
            OcCurvePoint point;
            point.x = static_cast<double>(step) / static_cast<double>(step_count);
            const double signal = signal_probability(point.x);
            point.beta = binomial_range_probability(size, point.x, first, last);
            point.arl = run_length(signal);
            series.points.push_back(point);
        }
        series.false_alarm_probability = signal_probability(in_control_proportion);
        series.in_control_arl = run_length(series.false_alarm_probability);
        result.series.push_back(std::move(series));
    }
    return result;
}

OcCurveResult oc_curve_c(
    double in_control_mean,
    double sigma_multiplier,
    std::size_t step_count)
{
    OcCurveResult result;
    result.kind = "c";
    result.sigma_multiplier = sigma_multiplier;
    result.in_control_value = in_control_mean;
    if (!valid_multiplier(result, sigma_multiplier, step_count)) {
        return result;
    }
    if (!(in_control_mean > 0.0) || !(in_control_mean <= 1.0e6)) {
        add_error(result, "oc_bad_mean", "受控时的缺陷数均值 c0 必须大于 0，且不超过 100 万。");
        return result;
    }
    const double half_width = sigma_multiplier * std::sqrt(in_control_mean);
    OcCurveSeries series;
    series.label = "C 图";
    series.lower_limit = std::max(0.0, in_control_mean - half_width);
    series.upper_limit = in_control_mean + half_width;
    const long long first =
        static_cast<long long>(std::ceil(series.lower_limit - kBoundaryTolerance));
    const long long last =
        static_cast<long long>(std::floor(series.upper_limit + kBoundaryTolerance));
    const auto signal_probability = [first, last](const double mean) {
        return std::clamp(
            poisson_range_probability(mean, 0, first - 1)
                + poisson_upper_tail_probability(mean, last + 1),
            0.0, 1.0);
    };
    // 横轴画到上控制限之外再多一倍的宽度，曲线能降到接近 0。
    const double maximum_mean = series.upper_limit + half_width;
    for (std::size_t step = 0; step <= step_count; ++step) {
        OcCurvePoint point;
        point.x = maximum_mean * static_cast<double>(step) / static_cast<double>(step_count);
        const double signal = signal_probability(point.x);
        point.beta = poisson_range_probability(point.x, first, last);
        point.arl = run_length(signal);
        series.points.push_back(point);
    }
    series.false_alarm_probability = signal_probability(in_control_mean);
    series.in_control_arl = run_length(series.false_alarm_probability);
    result.series.push_back(std::move(series));
    return result;
}

}  // namespace datalab::domain::statistics
