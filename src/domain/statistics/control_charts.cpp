#include "domain/statistics/control_charts.h"

#include "domain/statistics/measurement_moments.h"
#include "domain/statistics/reliability.h"
#include "domain/statistics/special_cause_rule_catalog.h"
#include "domain/statistics/spc_constants.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <unordered_map>

namespace datalab::domain::statistics {
namespace {

void add_error(std::vector<DiagnosticMessage>& diagnostics, const char* code, const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

void add_warning(
    std::vector<DiagnosticMessage>& diagnostics,
    const std::string& code,
    const std::string& message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::warning, code, message});
}

void add_info(
    std::vector<DiagnosticMessage>& diagnostics,
    const std::string& code,
    const std::string& message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::info, code, message});
}

double mean(const std::vector<double>& values)
{
    return detail::measurement_mean(values);
}

double median_of(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const std::size_t count = values.size();
    if (count % 2 == 1) {
        return values[count / 2];
    }
    return values[count / 2 - 1] + 0.5 * (values[count / 2] - values[count / 2 - 1]);
}

double c4(std::size_t subgroup_size)
{
    if (subgroup_size < 2) {
        return 0.0;
    }
    const double df = static_cast<double>(subgroup_size - 1);
    // Asymptotic expansion of the gamma ratio. Avoid subtracting two
    // nearly equal log-gammas at high pooled degrees of freedom.
    if (df >= 512.0) {
        const double t = 1.0 / df;
        return 1.0 + t * (-0.25 + t * (1.0 / 32.0
            + t * (5.0 / 128.0 - t * 21.0 / 2048.0)));
    }
    return std::sqrt(2.0 / df)
        * std::exp(std::lgamma((df + 1.0) / 2.0) - std::lgamma(df / 2.0));
}

// Minitab I-MR, Methods and formulas for Individuals Chart, c4'(N).
// N is the number of readings, not the number of successive differences.
constexpr double kMssdCorrection[] = {
    0.797850, 0.871530, 0.905763, 0.925222, 0.937892, 0.946837, 0.953503, 0.958669,
    0.962793, 0.966163, 0.968968, 0.971341, 0.973375, 0.975137, 0.976679, 0.978039,
    0.979249, 0.980331, 0.981305, 0.982187, 0.982988, 0.983720, 0.984391, 0.985009,
    0.985579, 0.986107, 0.986597, 0.987054, 0.987480, 0.987878, 0.988252, 0.988603,
    0.988934, 0.989246, 0.989540, 0.989819, 0.990083, 0.990333, 0.990571, 0.990797,
    0.991013, 0.991218, 0.991415, 0.991602, 0.991782, 0.991953, 0.992118, 0.992276,
    0.992427, 0.992573, 0.992713, 0.992848, 0.992978, 0.993103, 0.993224, 0.993340,
    0.993452, 0.993561, 0.993666, 0.993767, 0.993866, 0.993961, 0.994053, 0.994142,
    0.994229, 0.994313, 0.994395, 0.994474, 0.994551, 0.994626, 0.994699, 0.994769,
    0.994838, 0.994905, 0.994970, 0.995034, 0.995096, 0.995156, 0.995215, 0.995272,
    0.995328, 0.995383, 0.995436, 0.995489, 0.995539, 0.995589, 0.995638, 0.995685,
    0.995732, 0.995777, 0.995822, 0.995865, 0.995908, 0.995949, 0.995990, 0.996030,
    0.996069, 0.996108, 0.996145
};

double mssd_correction(std::size_t pairs, std::size_t overlaps, bool& approximate)
{
    // An interruption removes the correlation between adjacent differences.
    // Disjoint pairs yield an ordinary chi variate with "pairs" degrees of freedom.
    if (pairs > 1 && overlaps == 0) {
        approximate = false;
        return c4(pairs + 1);
    }
    approximate = overlaps + 1 != pairs
        || pairs > sizeof(kMssdCorrection) / sizeof(kMssdCorrection[0]);
    if (!approximate) {
        return kMssdCorrection[pairs - 1];
    }
    // On longer uninterrupted runs the tabulated correction is nearly
    // linear in 1/N. Use 20-reading knots and flag interpolated values.
    constexpr double knots[] = {
        0.996145, 0.996765, 0.997209, 0.997541, 0.997800, 0.998007, 0.998176,
        0.998317, 0.998436, 0.998539, 0.998627, 0.998705, 0.998774, 0.998835,
        0.998889, 0.998938, 0.998982, 0.999023, 0.999060, 0.999093, 0.999124
    };
    if (overlaps + 1 == pairs && pairs < 500) {
        const auto n = pairs + 1;
        const auto index = (n - 100) / 20;
        if (n % 20 == 0) {
            approximate = false;
            return knots[index];
        }
        const double left = 100.0 + 20.0 * index;
        const double right = left + 20.0;
        const double weight = (1.0 / n - 1.0 / left) / (1.0 / right - 1.0 / left);
        return knots[index] + weight * (knots[index + 1] - knots[index]);
    }
    // Each overlapping pair of differences contributes one extra unit
    // to Var(MSSD / sigma²) * m², in addition to the independent term 2m.
    // First-order bias of the square root is minus one eighth of that variance.
    const double m = static_cast<double>(pairs);
    return 1.0 - (2.0 + overlaps / m) / (8.0 * m);
}

std::vector<char> omit_mask_of(const std::vector<std::size_t>& omit, std::size_t count)
{
    std::vector<char> mask(count, 0);
    for (const std::size_t index : omit) {
        if (index < count) {
            mask[index] = 1;
        }
    }
    return mask;
}

bool omitted(const std::vector<char>& mask, std::size_t index)
{
    return index < mask.size() && mask[index] != 0;
}

bool usable_point(const ControlChartResult& result, std::size_t index)
{
    return index < result.plotted_values.size()
        && index < result.center_line.size()
        && std::isfinite(result.plotted_values[index])
        && std::isfinite(result.center_line[index]);
}

bool same_segment(const ControlChartResult& result, std::size_t left, std::size_t right)
{
    if (!usable_point(result, left) || !usable_point(result, right)) {
        return false;
    }
    if (!result.phase_labels.empty()) {
        if (left >= result.phase_labels.size() || right >= result.phase_labels.size()
            || result.phase_labels[left] != result.phase_labels[right]) {
            return false;
        }
    }
    return true;
}

bool contiguous_window(const ControlChartResult& result, std::size_t start, std::size_t count)
{
    if (start + count > result.plotted_values.size()) {
        return false;
    }
    for (std::size_t index = start; index < start + count; ++index) {
        if (!usable_point(result, index)) {
            return false;
        }
        if (index > start && !same_segment(result, index - 1, index)) {
            return false;
        }
    }
    return true;
}

double sigma_at(const ControlChartResult& result, std::size_t index)
{
    if (index < result.point_sigma.size() && result.point_sigma[index] > 0.0
        && std::isfinite(result.point_sigma[index])) {
        return result.point_sigma[index];
    }
    if (index >= result.center_line.size() || index >= result.upper_control_limit.size()) {
        return 0.0;
    }
    const double sigma = (result.upper_control_limit[index] - result.center_line[index]) / 3.0;
    return std::isfinite(sigma) && sigma > 0.0 ? sigma : 0.0;
}

int side_at(const ControlChartResult& result, std::size_t index)
{
    const double difference = result.plotted_values[index] - result.center_line[index];
    return difference > 0.0 ? 1 : (difference < 0.0 ? -1 : 0);
}

void record_window(ControlChartResult& result, int test, std::size_t start, std::size_t count)
{
    if (test < 1 || test > 8 || count == 0) {
        return;
    }
    // Minitab 口径：只标记“完成该模式”的那个点（窗口最后一点）。
    // 窗口内其余点另存为关联点，供图上高亮，不计入失控点数。
    const std::size_t slot = static_cast<std::size_t>(test - 1);
    result.special_cause_points[slot].push_back(start + count - 1);
    // Each test visits endpoints in order. Only append the newly covered suffix.
    auto& points = result.special_cause_window_points[slot];
    const auto first = points.empty() ? start : std::max(start, points.back() + 1);
    for (std::size_t index = first; index < start + count; ++index) {
        points.push_back(index);
    }
}

// 检验 5 / 6：最近 window 个点里至少 required 个在同侧超出 multiple·σ，
// 且当前点自身也是超出点时，标记当前点。
void mark_k_of_n_beyond(
    ControlChartResult& result,
    int test,
    std::size_t window,
    std::size_t required,
    double multiple)
{
    const std::size_t count = result.plotted_values.size();
    for (std::size_t index = 0; index < count; ++index) {
        if (!usable_point(result, index)) {
            continue;
        }
        const int side = side_at(result, index);
        const double sigma = sigma_at(result, index);
        if (side == 0 || !(sigma > 0.0)
            || !(side * (result.plotted_values[index] - result.center_line[index])
                 > multiple * sigma)) {
            continue;
        }
        std::size_t beyond = 1;
        std::size_t start = index;
        for (std::size_t back = 1; back < window && back <= index; ++back) {
            const std::size_t previous = index - back;
            if (!same_segment(result, previous, previous + 1)) {
                break;
            }
            start = previous;
            const double previous_sigma = sigma_at(result, previous);
            beyond += side_at(result, previous) == side && previous_sigma > 0.0
                && side * (result.plotted_values[previous] - result.center_line[previous])
                    > multiple * previous_sigma;
        }
        if (beyond >= required) {
            record_window(result, test, start, index - start + 1);
        }
    }
}

bool enabled_test(const std::vector<int>& tests, int test)
{
    return std::find(tests.cbegin(), tests.cend(), test) != tests.cend();
}

void mark_special_cause_tests(
    ControlChartResult& result,
    const std::vector<int>& enabled_tests)
{
    result.special_cause_points.assign(8, {});
    result.special_cause_window_points.assign(8, {});
    result.test1_points.clear();
    const std::size_t count = result.plotted_values.size();
    if (enabled_test(enabled_tests, 1)) {
        for (std::size_t index = 0; index < count; ++index) {
            if (!usable_point(result, index)
                || index >= result.lower_control_limit.size()
                || index >= result.upper_control_limit.size()
                || !std::isfinite(result.lower_control_limit[index])
                || !std::isfinite(result.upper_control_limit[index])) {
                continue;
            }
            if (result.plotted_values[index] < result.lower_control_limit[index]
                || result.plotted_values[index] > result.upper_control_limit[index]) {
                result.special_cause_points[0].push_back(index);
                result.special_cause_window_points[0].push_back(index);
                result.test1_points.push_back(index);
            }
        }
    }
    if (enabled_test(enabled_tests, 2)) {
        int side = 0;
        std::size_t run_start = 0;
        for (std::size_t index = 0; index < count; ++index) {
            if (!usable_point(result, index)) {
                side = 0;
                continue;
            }
            if (index > 0 && !same_segment(result, index - 1, index)) {
                side = 0;
            }
            const int current_side = side_at(result, index);
            if (current_side == 0) {
                side = 0;
                continue;
            }
            if (current_side != side) {
                side = current_side;
                run_start = index;
            }
            const std::size_t run_length = index - run_start + 1;
            if (run_length >= 9) {
                record_window(result, 2, index - 8, 9);
            }
        }
    }
    if (enabled_test(enabled_tests, 3) && count >= 6) {
        for (std::size_t start = 0; start + 6 <= count; ++start) {
            if (!contiguous_window(result, start, 6)) {
                continue;
            }
            bool increasing = true;
            bool decreasing = true;
            for (std::size_t index = start + 1; index < start + 6; ++index) {
                increasing = increasing
                    && result.plotted_values[index] > result.plotted_values[index - 1];
                decreasing = decreasing
                    && result.plotted_values[index] < result.plotted_values[index - 1];
            }
            if (increasing || decreasing) {
                record_window(result, 3, start, 6);
            }
        }
    }
    if (enabled_test(enabled_tests, 4) && count >= 14) {
        for (std::size_t start = 0; start + 14 <= count; ++start) {
            if (!contiguous_window(result, start, 14)) {
                continue;
            }
            // Comparing the three levels avoids underflow of the step product.
            bool alternating = true;
            for (std::size_t index = start + 2; index < start + 14; ++index) {
                const double left = result.plotted_values[index - 2];
                const double middle = result.plotted_values[index - 1];
                const double right = result.plotted_values[index];
                if (!((middle > left && middle > right) || (middle < left && middle < right))) {
                    alternating = false;
                    break;
                }
            }
            if (alternating) {
                record_window(result, 4, start, 14);
            }
        }
    }
    if (enabled_test(enabled_tests, 5)) {
        mark_k_of_n_beyond(result, 5, 3, 2, 2.0);
    }
    if (enabled_test(enabled_tests, 6)) {
        mark_k_of_n_beyond(result, 6, 5, 4, 1.0);
    }
    if (enabled_test(enabled_tests, 7) && count >= 15) {
        for (std::size_t start = 0; start + 15 <= count; ++start) {
            if (!contiguous_window(result, start, 15)) {
                continue;
            }
            bool inside = true;
            for (std::size_t index = start; index < start + 15; ++index) {
                const double sigma = sigma_at(result, index);
                inside = inside && sigma > 0.0
                    && std::abs(result.plotted_values[index]
                        - result.center_line[index]) < sigma;
            }
            if (inside) {
                record_window(result, 7, start, 15);
            }
        }
    }
    if (enabled_test(enabled_tests, 8) && count >= 8) {
        for (std::size_t start = 0; start + 8 <= count; ++start) {
            if (!contiguous_window(result, start, 8)) {
                continue;
            }
            bool outside = true;
            for (std::size_t index = start; index < start + 8; ++index) {
                const double sigma = sigma_at(result, index);
                outside = outside && sigma > 0.0 && side_at(result, index) != 0
                    && std::abs(result.plotted_values[index]
                        - result.center_line[index]) > sigma;
            }
            if (outside) {
                record_window(result, 8, start, 8);
            }
        }
    }
    result.triggered_tests.assign(result.plotted_values.size(), {});
    result.primary_test_by_point.assign(result.plotted_values.size(), 0);
    for (std::size_t test = 0; test < result.special_cause_points.size(); ++test) {
        for (const std::size_t point : result.special_cause_points[test]) {
            if (point >= result.triggered_tests.size()) {
                continue;
            }
            result.triggered_tests[point].push_back(static_cast<int>(test + 1));
            if (result.primary_test_by_point[point] == 0) {
                result.primary_test_by_point[point] = static_cast<int>(test + 1);
            }
        }
    }
    static const char* messages[] = {
        "检测到 1 点超出 3σ 控制限，建议复核该观测、测量和记录过程。",
        "检测到连续 9 点位于中心线同侧，建议复核阶段、设备或批次因素。",
        "检测到连续 6 点单调上升或下降，建议复核趋势、刀具磨损或过程漂移。",
        "检测到连续 14 点上下交替，建议复核系统性周期或两台设备交替影响。",
        "检测到 3 点中有 2 点同侧超过 2σ，提示可能存在较小的过程偏移。",
        "检测到 5 点中有 4 点同侧超过 1σ，提示可能存在较小的过程偏移。",
        "检测到连续 15 点落在 1σ 以内，控制限可能过宽或数据存在分层。",
        "检测到连续 8 点落在 1σ 以外，提示可能存在混合总体或双群模式。"
    };
    for (std::size_t test = 0; test < result.special_cause_points.size(); ++test) {
        if (result.special_cause_points[test].empty()) {
            continue;
        }
        add_warning(
            result.diagnostics,
            "test" + std::to_string(test + 1),
            messages[test]);
    }
}

ControlChartResult laney_chart(
    const std::vector<std::size_t>& counts,
    const std::vector<std::size_t>& denominators,
    const LaneyChartOptions& options,
    bool proportion_chart)
{
    ControlChartResult result;
    if (counts.empty() || counts.size() != denominators.size()) {
        add_error(result.diagnostics, "invalid_counts",
                  "Laney chart count arrays must have equal non-zero length.");
        return result;
    }
    if (!options.phase_labels.empty() && options.phase_labels.size() != counts.size()) {
        add_error(result.diagnostics, "invalid_phase_labels", "阶段标签数必须与子组数一致。");
        return result;
    }
    long double total_count = 0;
    long double total_denominator = 0;
    for (std::size_t index = 0; index < counts.size(); ++index) {
        if (denominators[index] == 0 || (proportion_chart && counts[index] > denominators[index])) {
            add_error(result.diagnostics, "invalid_count",
                      "Laney chart contains an invalid count or denominator.");
            return result;
        }
        total_count += counts[index];
        total_denominator += denominators[index];
    }
    if (total_denominator == 0) {
        add_error(result.diagnostics, "invalid_denominator",
                  "Laney chart requires a positive total denominator.");
        return result;
    }
    const double center = options.historical_center.value_or(
        static_cast<double>(total_count / total_denominator));
    if (!std::isfinite(center) || center < 0.0 || (proportion_chart && center > 1.0)) {
        add_error(result.diagnostics, "invalid_historical_center",
                  "Historical center line is outside the valid range.");
        return result;
    }
    result.plotted_values.reserve(counts.size());
    result.center_line.assign(counts.size(), center);
    result.lower_control_limit.resize(counts.size());
    result.upper_control_limit.resize(counts.size());
    result.standardized_values.assign(counts.size(), 0.0);
    result.moving_ranges.assign(counts.size(), std::numeric_limits<double>::quiet_NaN());
    result.point_sigma.resize(counts.size());
    std::vector<double> moving_ranges;
    moving_ranges.reserve(counts.size() - 1);
    for (std::size_t index = 0; index < counts.size(); ++index) {
        const double denominator = static_cast<double>(denominators[index]);
        const double value = static_cast<double>(counts[index]) / denominator;
        const double variance = proportion_chart
            ? center * (1.0 - center) / denominator : center / denominator;
        if (!(variance > 0.0) || !std::isfinite(variance)) {
            add_error(result.diagnostics, "undefined_laney_variance", proportion_chart
                ? "Laney P' 的中心不合格率必须在 0 与 1 之间，当前无法标准化。"
                : "Laney U' 的中心单位缺陷数必须大于 0，当前无法标准化。");
            result.plotted_values.clear();
            return result;
        }
        result.plotted_values.push_back(value);
        result.point_sigma[index] = std::sqrt(variance);
        result.standardized_values[index] = (value - center) / result.point_sigma[index];
        if (index > 0 && (options.phase_labels.empty()
                          || options.phase_labels[index] == options.phase_labels[index - 1])) {
            result.moving_ranges[index] = std::abs(
                result.standardized_values[index] - result.standardized_values[index - 1]);
            moving_ranges.push_back(result.moving_ranges[index]);
        }
    }
    if (moving_ranges.empty() && !options.historical_sigma_z) {
        add_error(result.diagnostics, "insufficient_laney_ranges",
                  "估计 Sigma Z 至少需要一对同阶段的相邻子组，或指定历史 Sigma Z。");
        result.plotted_values.clear();
        return result;
    }
    if (!moving_ranges.empty()) {
        result.laney_mean_range = mean(moving_ranges);
    }
    result.sigma_z = options.historical_sigma_z.value_or(result.laney_mean_range.value_or(0.0) / 1.128);
    if (!(result.sigma_z >= 0.0) || !std::isfinite(result.sigma_z)) {
        add_error(result.diagnostics, "invalid_sigma_z", "Sigma Z must be finite and non-negative.");
        result.plotted_values.clear();
        return result;
    }
    for (std::size_t index = 0; index < counts.size(); ++index) {
        result.point_sigma[index] *= result.sigma_z;
        const double deviation = 3.0 * result.point_sigma[index];
        if (!std::isfinite(center + deviation)) {
            add_error(result.diagnostics, "invalid_sigma_z", "控制限超出数值范围，请检查历史参数。");
            result.plotted_values.clear();
            return result;
        }
        result.lower_control_limit[index] = std::max(0.0, center - deviation);
        result.upper_control_limit[index] = proportion_chart
            ? std::min(1.0, center + deviation) : center + deviation;
    }
    result.phase_labels = options.phase_labels;
    mark_special_cause_tests(result, resolve_special_cause_tests(
        special_cause_selection_from_configuration(
            options.enabled_special_cause_tests, options.special_cause_rule_policy),
        ControlChartKind::laney,
        &result.diagnostics));
    if (result.sigma_z > 1.0 + 1.0e-9) {
        add_warning(result.diagnostics, "overdispersion",
                    "Sigma Z > 1: traditional control limits may be too narrow.");
    } else if (result.sigma_z < 1.0 - 1.0e-9) {
        add_warning(result.diagnostics, "underdispersion",
                    "Sigma Z < 1: traditional control limits may be too wide.");
    }
    return result;
}

}  // namespace

ControlChartResult ControlCharts::individuals_moving_range(
    const std::vector<double>& observations)
{
    return individuals_moving_range_dual(observations, {}).primary;
}

DualControlChartResult ControlCharts::individuals_moving_range_dual(
    const std::vector<double>& observations,
    const IndividualsMovingRangeOptions& options)
{
    DualControlChartResult result;
    const int length = std::max(2, options.moving_range_length);
    result.primary.plotted_values = observations;
    if (observations.size() < static_cast<std::size_t>(length)) {
        add_error(result.diagnostics, "insufficient_data", "I-MR requires enough observations for the moving range.");
        result.primary.diagnostics = result.diagnostics;
        return result;
    }
    if (!std::all_of(observations.begin(), observations.end(),
                     [](double value) { return std::isfinite(value); })) {
        add_error(result.diagnostics, "non_finite_input",
                  "I-MR 不允许 NaN 或无穷观测。");
        result.primary.diagnostics = result.diagnostics;
        return result;
    }

    std::vector<char> omit_mask =
        omit_mask_of(options.omit_from_estimate, observations.size());
    const bool monitoring_phase = options.estimation_point_count > 0
        && options.estimation_point_count < observations.size();
    if (monitoring_phase) {
        std::fill(omit_mask.begin()
                      + static_cast<std::ptrdiff_t>(options.estimation_point_count),
                  omit_mask.end(), char{1});
    }
    std::vector<double> estimate_values;
    for (std::size_t index = 0; index < observations.size(); ++index) {
        if (!omitted(omit_mask, index)) {
            estimate_values.push_back(observations[index]);
        }
    }
    if (estimate_values.size() < 2) {
        add_error(result.diagnostics, "insufficient_estimate", "Too few observations remain to estimate parameters.");
        result.primary.diagnostics = result.diagnostics;
        return result;
    }

    const double center = options.historical_mean.value_or(mean(estimate_values));
    std::vector<double> moving_ranges;
    std::vector<double> plotted_ranges(observations.size(), 0.0);
    for (std::size_t index = static_cast<std::size_t>(length - 1); index < observations.size(); ++index) {
        const std::size_t window_start = index - static_cast<std::size_t>(length - 1);
        const auto [minimum, maximum] = std::minmax_element(
            observations.begin() + static_cast<std::ptrdiff_t>(window_start),
            observations.begin() + static_cast<std::ptrdiff_t>(index + 1));
        const double range = *maximum - *minimum;
        plotted_ranges[index] = range;
        bool range_omitted = false;
        bool crosses_phase = false;
        if (!options.phase_labels.empty()
            && options.phase_labels.size() == observations.size()) {
            const std::size_t start = index - static_cast<std::size_t>(length - 1);
            for (std::size_t inner = start; inner <= index; ++inner) {
                if (options.phase_labels[inner] != options.phase_labels[start]) {
                    crosses_phase = true;
                    break;
                }
            }
        }
        if (crosses_phase) {
            plotted_ranges[index] = std::numeric_limits<double>::quiet_NaN();
            range_omitted = true;
        }
        for (int offset = 0; offset < length && !range_omitted; ++offset) {
            if (omitted(omit_mask, index - static_cast<std::size_t>(offset))) {
                range_omitted = true;
                break;
            }
        }
        if (!range_omitted) {
            moving_ranges.push_back(range);
        }
    }
    if (moving_ranges.empty()) {
        add_error(result.diagnostics, "insufficient_ranges", "No moving ranges remain for estimation.");
        result.primary.diagnostics = result.diagnostics;
        return result;
    }

    // MSSD path: sigma from successive differences; MR chart still uses ranges for display.
    if (options.method == SigmaEstimateMethod::mssd) {
        result.sigma_method_label = "mssd";
        detail::ScaledSquares successive;
        std::size_t pairs = 0;
        std::size_t overlaps = 0;
        std::size_t last_index = 0;
        for (std::size_t index = 1; index < observations.size(); ++index) {
            if (omitted(omit_mask, index)
                || omitted(omit_mask, index - 1)) {
                continue;
            }
            if (!options.phase_labels.empty()
                && options.phase_labels.size() == observations.size()
                && options.phase_labels[index] != options.phase_labels[index - 1]) {
                continue;
            }
            successive.add(static_cast<long double>(observations[index]) - observations[index - 1]);
            if (pairs > 0 && last_index + 1 == index) {
                ++overlaps;
            }
            last_index = index;
            ++pairs;
        }
        if (pairs == 0) {
            add_error(result.diagnostics, "insufficient_mssd", "MSSD 需要至少一对相继差分。");
            result.primary.diagnostics = result.diagnostics;
            return result;
        }
        bool approximate = false;
        const double correction = mssd_correction(pairs, overlaps, approximate);
        result.sigma = options.historical_sigma.value_or(
            successive.root_mean(2.0L * pairs) / correction);
        result.average_moving_range = mean(moving_ranges);
        if (approximate && !options.historical_sigma.has_value()) {
            add_warning(result.diagnostics, "mssd_c4_prime_approx",
                        "MSSD 无偏常数 c4' 使用近似式，不是完整 Minitab 表查表。");
        }
        if (options.use_nelson_estimate) {
            add_warning(result.diagnostics, "nelson_estimate_ignored",
                        "Nelson estimate 仅适用于平均移动极差法；当前 MSSD 方法已忽略该选项。");
        }
    } else {
        double range_center = options.method == SigmaEstimateMethod::median_moving_range
            ? median_of(moving_ranges)
            : mean(moving_ranges);
        result.sigma_method_label = options.method == SigmaEstimateMethod::median_moving_range
            ? "median_moving_range"
            : "average_moving_range";

        if (options.use_nelson_estimate
            && options.method == SigmaEstimateMethod::average_moving_range) {
            const std::optional<double> d4 = SpcConstants::d4(static_cast<std::size_t>(length));
            if (d4.has_value() && range_center > 0.0) {
                const double threshold = (*d4) * range_center;
                std::vector<double> filtered;
                for (const double range : moving_ranges) {
                    if (range > threshold) {
                        ++result.nelson_excluded_ranges;
                    } else {
                        filtered.push_back(range);
                    }
                }
                if (!filtered.empty()) {
                    range_center = mean(filtered);
                    add_info(result.diagnostics, "nelson_estimate_applied",
                             "Nelson estimate 剔除了 "
                                 + std::to_string(result.nelson_excluded_ranges)
                                 + " 个过大移动极差后重估 σ。");
                } else {
                    add_warning(result.diagnostics, "nelson_estimate_empty",
                                "Nelson estimate 剔除后无剩余移动极差，回退到未剔除估计。");
                    result.nelson_excluded_ranges = 0;
                }
            }
            result.sigma_method_label = "average_moving_range_nelson";
        } else if (options.use_nelson_estimate) {
            add_warning(result.diagnostics, "nelson_estimate_ignored",
                        "Nelson estimate 仅适用于平均移动极差法；当前方法已忽略该选项。");
        }

        result.average_moving_range = range_center;
        const std::optional<double> unbias = options.method == SigmaEstimateMethod::median_moving_range
            ? SpcConstants::median_moving_range_constant(static_cast<std::size_t>(length))
            : SpcConstants::d2(static_cast<std::size_t>(length));
        if (!unbias.has_value()) {
            add_error(result.diagnostics, "unsupported_length", "Moving range length is outside the supported constant table.");
            result.primary.diagnostics = result.diagnostics;
            return result;
        }
        result.sigma = options.historical_sigma.value_or(range_center / *unbias);
    }

    // 指定历史 σ 时，MR 图的中心线是 d2·σ 而不是样本 MR̄（Minitab 口径）。
    const std::optional<double> d2_for_length = SpcConstants::d2(static_cast<std::size_t>(length));
    const double range_center = options.historical_sigma.has_value() && d2_for_length.has_value()
        ? *d2_for_length * result.sigma
        : result.average_moving_range;
    const double lower = center - 3.0 * result.sigma;
    const double upper = center + 3.0 * result.sigma;
    result.primary.center_line.assign(observations.size(), center);
    result.primary.lower_control_limit.assign(observations.size(), lower);
    result.primary.upper_control_limit.assign(observations.size(), upper);
    result.primary.point_sigma.assign(observations.size(), result.sigma);
    if (!options.phase_labels.empty()
        && options.phase_labels.size() == observations.size()) {
        result.primary.phase_labels = options.phase_labels;
        result.secondary.phase_labels = options.phase_labels;
    }
    if (monitoring_phase) {
        result.primary.estimation_point_count = options.estimation_point_count;
        result.secondary.estimation_point_count = options.estimation_point_count;
    }
    apply_special_cause_tests(result.primary, ControlChartKind::individuals, options.special_causes);
    const std::optional<double> d3_limit = SpcConstants::d3_limit(static_cast<std::size_t>(length));
    const std::optional<double> d4 = SpcConstants::d4(static_cast<std::size_t>(length));
    result.secondary.plotted_values = plotted_ranges;
    result.secondary.center_line.assign(observations.size(), range_center);
    result.secondary.lower_control_limit.assign(
        observations.size(), d3_limit.value_or(0.0) * range_center);
    result.secondary.upper_control_limit.assign(
        observations.size(), d4.value_or(3.267) * range_center);
    for (std::size_t index = 0; index < static_cast<std::size_t>(length - 1)
         && index < result.secondary.plotted_values.size(); ++index) {
        // 前 length-1 个位置没有移动极差：留空（NaN），不能用 MR̄ 冒充观测值，
        // 否则会被连线并计入判异规则。
        result.secondary.plotted_values[index] = std::numeric_limits<double>::quiet_NaN();
    }
    apply_special_cause_tests(result.secondary, ControlChartKind::moving_range, options.special_causes);
    result.primary.diagnostics.insert(
        result.primary.diagnostics.end(), result.diagnostics.begin(), result.diagnostics.end());
    return result;
}

ControlChartResult ControlCharts::xbar_range(
    const std::vector<std::vector<double>>& subgroups)
{
    return xbar_range_dual(subgroups).primary;
}

namespace {

enum class WithinStatistic { range, stdev };

struct StageSpan {
    std::size_t first = 0;
    std::size_t count = 0;
};

// 阶段 = 阶段标签连续相同的一段子组；没有标签时整个序列是一个阶段。
std::vector<StageSpan> stage_spans(const std::vector<std::string>& labels, std::size_t count)
{
    std::vector<StageSpan> spans;
    if (labels.size() != count) {
        spans.push_back({0, count});
        return spans;
    }
    for (std::size_t index = 0; index < count; ++index) {
        if (index == 0 || labels[index] != labels[index - 1]) {
            spans.push_back({index, 0});
        }
        ++spans.back().count;
    }
    return spans;
}

DualControlChartResult& fail_dual(
    DualControlChartResult& result, const char* code, const char* message)
{
    add_error(result.diagnostics, code, message);
    result.primary = {};
    result.secondary = {};
    result.primary.diagnostics = result.diagnostics;
    return result;
}

// 按阶段估计 μ 与 σ，并逐点写入 Xbar 图与 R / S 图的中心线和控制限。
// 子组大小可以不等：限值随 n_i 变化；只有 1 个观测的子组在 R / S 图上留空。
bool fill_stage_limits(
    DualControlChartResult& result,
    const std::vector<std::vector<double>>& subgroups,
    const SubgroupChartOptions& options,
    WithinStatistic statistic,
    const StageSpan& span,
    const std::string& label,
    std::size_t estimation_count)
{
    // 估计只用阶段内的前 estimation_count 个子组；控制限写给阶段内的全部子组。
    std::vector<std::vector<double>> stage_subgroups(
        subgroups.begin() + static_cast<std::ptrdiff_t>(span.first),
        subgroups.begin() + static_cast<std::ptrdiff_t>(span.first + estimation_count));
    const double center = options.historical_mean
        ? *options.historical_mean : detail::grand_mean(stage_subgroups);
    double sigma = options.historical_sigma.value_or(0.0);
    if (!options.historical_sigma.has_value()) {
        const WithinSubgroupSigmaEstimate estimate = estimate_capability_within_sigma(
            stage_subgroups,
            statistic == WithinStatistic::range
                ? SubgroupSigmaMethod::average_range
                : SubgroupSigmaMethod::average_standard_deviation);
        if (!estimate.ok) {
            const std::string code = estimate.error_code == "unsupported_subgroup_size"
                ? "unsupported_size" : estimate.error_code;
            const std::string message = span.count == subgroups.size()
                ? estimate.error_message
                : "阶段「" + label + "」无法估计组内 σ：" + estimate.error_message;
            fail_dual(result, code.c_str(), message.c_str());
            return false;
        }
        sigma = estimate.sigma;
    }
    if (!(sigma >= 0.0) || !std::isfinite(sigma) || !std::isfinite(center)) {
        fail_dual(result, "invalid_sigma", "过程 σ 与中心线必须是有限数，且 σ 不能为负。");
        return false;
    }
    result.stages.push_back({label, span.first, span.count, center, sigma});
    const double missing = std::numeric_limits<double>::quiet_NaN();
    for (std::size_t index = span.first; index < span.first + span.count; ++index) {
        const std::size_t size = subgroups[index].size();
        const double standard_error = sigma / std::sqrt(static_cast<double>(size));
        result.primary.center_line[index] = center;
        result.primary.lower_control_limit[index] = center - 3.0 * standard_error;
        result.primary.upper_control_limit[index] = center + 3.0 * standard_error;
        result.primary.point_sigma[index] = standard_error;
        if (size < 2) {
            result.secondary.center_line[index] = missing;
            result.secondary.lower_control_limit[index] = missing;
            result.secondary.upper_control_limit[index] = missing;
            continue;
        }
        double expected_ratio = 0.0;   // E[统计量] / σ
        double spread_ratio = 0.0;     // SD[统计量] / σ
        if (statistic == WithinStatistic::range) {
            const std::optional<double> d2 = SpcConstants::d2(size);
            const std::optional<double> d3 = SpcConstants::d3(size);
            if (!d2.has_value() || !d3.has_value()) {
                fail_dual(result, "unsupported_size",
                          "Xbar-R 的子组大小超出 d2/d3 常数表范围（2–25），较大子组请用 Xbar-S。");
                return false;
            }
            expected_ratio = *d2;
            spread_ratio = *d3;
        } else {
            expected_ratio = c4(size);
            spread_ratio = std::sqrt(std::max(0.0, 1.0 - expected_ratio * expected_ratio));
        }
        result.secondary.center_line[index] = expected_ratio * sigma;
        result.secondary.lower_control_limit[index] =
            std::max(0.0, (expected_ratio - 3.0 * spread_ratio) * sigma);
        result.secondary.upper_control_limit[index] =
            (expected_ratio + 3.0 * spread_ratio) * sigma;
        result.secondary.point_sigma[index] = spread_ratio * sigma;
    }
    return true;
}

DualControlChartResult subgroup_dual_chart(
    const std::vector<std::vector<double>>& subgroups,
    const SubgroupChartOptions& options,
    WithinStatistic statistic)
{
    DualControlChartResult result;
    if (subgroups.empty()) {
        return fail_dual(result, "empty_subgroups", "至少需要一个子组。");
    }
    const std::size_t count = subgroups.size();
    bool any_informative = false;
    bool unequal = false;
    for (const auto& subgroup : subgroups) {
        if (subgroup.empty()) {
            return fail_dual(result, "invalid_subgroup", "存在没有任何有效观测的子组。");
        }
        if (!std::all_of(subgroup.begin(), subgroup.end(),
                         [](double value) { return std::isfinite(value); })) {
            return fail_dual(result, "non_finite_input", "子组不允许 NaN 或无穷观测。");
        }
        any_informative = any_informative || subgroup.size() >= 2;
        unequal = unequal || subgroup.size() != subgroups.front().size();
    }
    if (!any_informative) {
        return fail_dual(result, "invalid_subgroup",
                         "至少要有一个子组包含两个及以上观测，才能估计组内变异。");
    }

    const double missing = std::numeric_limits<double>::quiet_NaN();
    result.primary.plotted_values.reserve(count);
    result.secondary.plotted_values.reserve(count);
    const bool staged = options.phase_labels.size() == count;
    const std::vector<StageSpan> spans = stage_spans(options.phase_labels, count);
    const bool monitoring_phase = spans.size() == 1
        && options.estimation_subgroup_count > 0
        && options.estimation_subgroup_count < count;
    const std::size_t estimation_count =
        monitoring_phase ? options.estimation_subgroup_count : count;
    // R̄ / S̄ 只统计参与估计的子组。
    std::vector<double> within_values;
    for (std::size_t index = 0; index < count; ++index) {
        const std::vector<double>& subgroup = subgroups[index];
        result.primary.plotted_values.push_back(mean(subgroup));
        if (subgroup.size() < 2) {
            result.secondary.plotted_values.push_back(missing);
            continue;
        }
        double within = 0.0;
        if (statistic == WithinStatistic::range) {
            const auto [minimum, maximum] = std::minmax_element(subgroup.begin(), subgroup.end());
            within = *maximum - *minimum;
        } else {
            within = detail::subgroup_sigma(subgroup);
        }
        result.secondary.plotted_values.push_back(within);
        if (index < estimation_count) {
            within_values.push_back(within);
        }
    }
    for (ControlChartResult* chart : {&result.primary, &result.secondary}) {
        chart->center_line.assign(count, missing);
        chart->lower_control_limit.assign(count, missing);
        chart->upper_control_limit.assign(count, missing);
        chart->point_sigma.assign(count, 0.0);
    }

    for (const StageSpan& span : spans) {
        const std::string label = staged ? options.phase_labels[span.first] : std::string();
        if (!fill_stage_limits(result, subgroups, options, statistic, span, label,
                               monitoring_phase ? estimation_count : span.count)) {
            return result;
        }
    }
    if (monitoring_phase) {
        result.primary.estimation_point_count = estimation_count;
        result.secondary.estimation_point_count = estimation_count;
    }
    // 多阶段时 sigma 取最后一个阶段（最近的过程状态）；各阶段的值在 stages 里。
    result.sigma = result.stages.back().sigma;
    result.average_moving_range = mean(within_values);
    result.sigma_method_label =
        options.historical_sigma.has_value()
            ? "historical"
            : (statistic == WithinStatistic::range ? "average_range" : "average_stdev");
    if (staged) {
        result.primary.phase_labels = options.phase_labels;
        result.secondary.phase_labels = options.phase_labels;
    }
    if (unequal) {
        add_info(result.diagnostics, "unequal_subgroup_sizes",
                 "子组大小不等：组内 σ 按各子组加权估计，控制限随子组大小逐点变化。");
    }
    if (spans.size() > 1) {
        add_info(result.diagnostics, "stage_limits",
                 "已按阶段分别估计中心线与控制限，共 " + std::to_string(spans.size())
                     + " 个阶段。");
    }
    apply_special_cause_tests(result.primary, ControlChartKind::xbar, options.special_causes);
    apply_special_cause_tests(
        result.secondary,
        statistic == WithinStatistic::range ? ControlChartKind::range : ControlChartKind::stdev,
        options.special_causes);
    result.primary.diagnostics.insert(
        result.primary.diagnostics.end(), result.diagnostics.begin(), result.diagnostics.end());
    return result;
}

}  // namespace

DualControlChartResult ControlCharts::xbar_range_dual(
    const std::vector<std::vector<double>>& subgroups,
    const SpecialCauseSelection& special_causes)
{
    SubgroupChartOptions options;
    options.special_causes = special_causes;
    return subgroup_dual_chart(subgroups, options, WithinStatistic::range);
}

DualControlChartResult ControlCharts::xbar_range_chart(
    const std::vector<std::vector<double>>& subgroups,
    const SubgroupChartOptions& options)
{
    return subgroup_dual_chart(subgroups, options, WithinStatistic::range);
}

DualControlChartResult ControlCharts::xbar_s_dual(
    const std::vector<std::vector<double>>& subgroups,
    const SpecialCauseSelection& special_causes)
{
    SubgroupChartOptions options;
    options.special_causes = special_causes;
    return subgroup_dual_chart(subgroups, options, WithinStatistic::stdev);
}

DualControlChartResult ControlCharts::xbar_s_chart(
    const std::vector<std::vector<double>>& subgroups,
    const SubgroupChartOptions& options)
{
    return subgroup_dual_chart(subgroups, options, WithinStatistic::stdev);
}

ImrRsChartResult ControlCharts::imr_rs_triple(
    const std::vector<std::vector<double>>& subgroups,
    const SpecialCauseSelection& special_causes)
{
    ImrRsChartResult result;
    if (subgroups.size() < 2) {
        add_error(result.diagnostics, "insufficient_subgroups",
                  "I-MR-R/S 至少需要两个子组。");
        return result;
    }
    const std::size_t subgroup_size = subgroups.front().size();
    if (subgroup_size < 2) {
        add_error(result.diagnostics, "invalid_subgroup_size",
                  "各子组必须至少包含两个观测。");
        return result;
    }
    for (const auto& subgroup : subgroups) {
        if (subgroup.size() != subgroup_size) {
            add_error(result.diagnostics, "unequal_subgroups",
                      "各子组必须具有相同观测数。");
            return result;
        }
        if (!std::all_of(subgroup.begin(), subgroup.end(),
                         [](double value) { return std::isfinite(value); })) {
            add_error(result.diagnostics, "non_finite_input",
                      "I-MR-R/S 子组不允许 NaN 或无穷观测。");
            return result;
        }
    }

    const auto locations = detail::group_locations(subgroups);
    IndividualsMovingRangeOptions options;
    options.special_causes = special_causes;
    const DualControlChartResult imr =
        individuals_moving_range_dual(locations.offsets, options);
    result.diagnostics.insert(
        result.diagnostics.end(), imr.diagnostics.cbegin(), imr.diagnostics.cend());
    result.individuals = imr.primary;
    // Restore only the location chart. MR and sigma are already differences.
    auto& chart = result.individuals;
    for (auto* series : {&chart.plotted_values, &chart.center_line,
                         &chart.lower_control_limit, &chart.upper_control_limit}) {
        for (double& value : *series) {
            value += locations.origin;
        }
    }
    result.moving_range = imr.secondary;
    result.sigma_xbar = imr.sigma;

    const WithinSubgroupSigmaEstimate within_sigma =
        estimate_within_subgroup_sigma(subgroups);
    if (!within_sigma.ok) {
        add_error(result.diagnostics, within_sigma.error_code.c_str(),
                  within_sigma.error_message.c_str());
        return result;
    }
    const bool use_range = within_sigma.chart == "range";
    const DualControlChartResult within = use_range
        ? xbar_range_dual(subgroups, special_causes)
        : xbar_s_dual(subgroups, special_causes);
    result.diagnostics.insert(
        result.diagnostics.end(), within.diagnostics.cbegin(), within.diagnostics.cend());
    result.within = within.secondary;
    result.within_chart = within_sigma.chart;
    result.sigma_within = within_sigma.sigma;

    const auto components = detail::separate_variation(
        result.sigma_xbar, result.sigma_within, subgroup_size);
    result.between_variance_truncated = components.truncated;
    result.sigma_between = components.between;
    result.sigma_between_within = components.combined;
    result.method = within_sigma.method;
    if (result.between_variance_truncated) {
        add_warning(result.diagnostics, "between_variance_truncated",
                    "估计的组间方差为负，已截断为 0；σ_B 可能低估。");
    }
    return result;
}

ControlChartResult ControlCharts::p_chart(
    const std::vector<std::size_t>& defectives,
    const std::vector<std::size_t>& inspected,
    const SpecialCauseSelection& special_causes,
    std::size_t estimation_count)
{
    ControlChartResult result;
    if (defectives.empty() || defectives.size() != inspected.size()) {
        add_error(result.diagnostics, "invalid_counts", "P chart count arrays must have equal non-zero length.");
        return result;
    }

    const bool monitoring_phase =
        estimation_count > 0 && estimation_count < defectives.size();
    const std::size_t estimate_end = monitoring_phase ? estimation_count : defectives.size();
    std::size_t total_defectives = 0;
    std::size_t total_inspected = 0;
    for (std::size_t index = 0; index < defectives.size(); ++index) {
        if (inspected[index] == 0 || defectives[index] > inspected[index]) {
            add_error(result.diagnostics, "invalid_count", "Defectives must not exceed inspected units.");
            return result;
        }
        if (index < estimate_end) {
            total_defectives += defectives[index];
            total_inspected += inspected[index];
        }
        result.plotted_values.push_back(
            static_cast<double>(defectives[index]) / static_cast<double>(inspected[index]));
    }
    if (monitoring_phase) {
        result.estimation_point_count = estimation_count;
    }

    const double pbar = static_cast<double>(total_defectives) / static_cast<double>(total_inspected);
    for (const std::size_t sample_size : inspected) {
        const double sigma = std::sqrt(pbar * (1.0 - pbar) / static_cast<double>(sample_size));
        result.point_sigma.push_back(sigma);
        result.center_line.push_back(pbar);
        result.lower_control_limit.push_back(std::max(0.0, pbar - 3.0 * sigma));
        result.upper_control_limit.push_back(std::min(1.0, pbar + 3.0 * sigma));
    }
    apply_special_cause_tests(result, ControlChartKind::attribute, special_causes);
    return result;
}

ControlChartResult ControlCharts::np_chart(
    const std::vector<std::size_t>& defectives,
    const std::vector<std::size_t>& inspected,
    const SpecialCauseSelection& special_causes)
{
    ControlChartResult result;
    if (defectives.empty() || defectives.size() != inspected.size()) {
        add_error(result.diagnostics, "invalid_counts", "NP chart arrays must have equal non-zero length.");
        return result;
    }
    std::size_t total_defectives = 0;
    std::size_t total_inspected = 0;
    for (std::size_t index = 0; index < defectives.size(); ++index) {
        if (inspected[index] == 0 || defectives[index] > inspected[index]) {
            add_error(result.diagnostics, "invalid_count", "Defectives must not exceed inspected units.");
            return result;
        }
        total_defectives += defectives[index];
        total_inspected += inspected[index];
    }
    const double pbar = static_cast<double>(total_defectives)
        / static_cast<double>(total_inspected);
    const bool equal_size = std::all_of(
        inspected.begin(), inspected.end(),
        [&](std::size_t value) { return value == inspected.front(); });
    if (!equal_size) {
        add_warning(result.diagnostics, "unequal_sample_size",
                    "NP uses the inspected count for each point because sample sizes differ.");
    }
    for (std::size_t index = 0; index < defectives.size(); ++index) {
        const double n = static_cast<double>(inspected[index]);
        const double center = n * pbar;
        const double deviation = 3.0 * std::sqrt(n * pbar * (1.0 - pbar));
        result.plotted_values.push_back(static_cast<double>(defectives[index]));
        result.center_line.push_back(center);
        result.point_sigma.push_back(deviation / 3.0);
        result.lower_control_limit.push_back(std::max(0.0, center - deviation));
        result.upper_control_limit.push_back(center + deviation);
    }
    apply_special_cause_tests(result, ControlChartKind::attribute, special_causes);
    return result;
}

ControlChartResult ControlCharts::c_chart(
    const std::vector<std::size_t>& defects,
    std::size_t constant_units,
    const SpecialCauseSelection& special_causes)
{
    ControlChartResult result;
    if (defects.empty() || constant_units == 0) {
        add_error(result.diagnostics, "invalid_units", "C chart requires non-empty defects and positive units.");
        return result;
    }
    const double center = std::accumulate(defects.begin(), defects.end(), 0.0)
        / static_cast<double>(defects.size());
    const double deviation = 3.0 * std::sqrt(center);
    for (const std::size_t value : defects) {
        result.plotted_values.push_back(static_cast<double>(value));
        result.center_line.push_back(center);
        result.point_sigma.push_back(std::sqrt(center));
        result.lower_control_limit.push_back(std::max(0.0, center - deviation));
        result.upper_control_limit.push_back(center + deviation);
    }
    apply_special_cause_tests(result, ControlChartKind::attribute, special_causes);
    return result;
}

ControlChartResult ControlCharts::u_chart(
    const std::vector<std::size_t>& defects,
    const std::vector<std::size_t>& units,
    const SpecialCauseSelection& special_causes,
    std::size_t estimation_count)
{
    ControlChartResult result;
    if (defects.empty() || defects.size() != units.size()) {
        add_error(result.diagnostics, "invalid_counts", "U chart arrays must have equal non-zero length.");
        return result;
    }
    const bool monitoring_phase = estimation_count > 0 && estimation_count < defects.size();
    const std::size_t estimate_end = monitoring_phase ? estimation_count : defects.size();
    std::size_t total_defects = 0;
    std::size_t total_units = 0;
    for (std::size_t index = 0; index < defects.size(); ++index) {
        if (units[index] == 0) {
            add_error(result.diagnostics, "invalid_units", "U chart units must be positive.");
            return result;
        }
        if (index < estimate_end) {
            total_defects += defects[index];
            total_units += units[index];
        }
    }
    if (monitoring_phase) {
        result.estimation_point_count = estimation_count;
    }
    const double ubar = static_cast<double>(total_defects) / static_cast<double>(total_units);
    for (std::size_t index = 0; index < defects.size(); ++index) {
        const double n = static_cast<double>(units[index]);
        const double deviation = 3.0 * std::sqrt(ubar / n);
        result.plotted_values.push_back(static_cast<double>(defects[index]) / n);
        result.center_line.push_back(ubar);
        result.point_sigma.push_back(std::sqrt(ubar / n));
        result.lower_control_limit.push_back(std::max(0.0, ubar - deviation));
        result.upper_control_limit.push_back(ubar + deviation);
    }
    apply_special_cause_tests(result, ControlChartKind::attribute, special_causes);
    return result;
}

ControlChartResult ControlCharts::laney_p_chart(
    const std::vector<std::size_t>& defectives,
    const std::vector<std::size_t>& inspected,
    const LaneyChartOptions& options)
{
    return laney_chart(defectives, inspected, options, true);
}

ControlChartResult ControlCharts::laney_u_chart(
    const std::vector<std::size_t>& defects,
    const std::vector<std::size_t>& units,
    const LaneyChartOptions& options)
{
    return laney_chart(defects, units, options, false);
}

namespace {

std::optional<double> estimate_sigma_from_mr(
    const std::vector<double>& observations,
    int moving_range_length,
    std::vector<DiagnosticMessage>* diagnostics);

bool valid_ewma_options(const EwmaOptions& options)
{
    return options.lambda > 0.0 && options.lambda <= 1.0 && options.limit_sigma > 0.0;
}

// points[i] 是第 i 个绘图统计量（单值或子组均值），sizes[i] 是其样本量。
// Var(z_i)/σ² 用递推 v_i = λ²/n_i + (1−λ)²·v_{i−1}，子组大小不等时仍然精确；
// n_i 全为 1 时等于闭式 λ/(2−λ)·[1 − (1−λ)^{2i}]。
ControlChartResult ewma_from_points(
    const std::vector<double>& points,
    const std::vector<std::size_t>& sizes,
    double center,
    double sigma,
    const EwmaOptions& options)
{
    ControlChartResult result;
    const std::size_t count = points.size();
    result.process_sigma = sigma;
    result.plotted_values.resize(count);
    result.center_line.assign(count, center);
    result.lower_control_limit.resize(count);
    result.upper_control_limit.resize(count);
    result.point_sigma.resize(count);
    double ewma = center;
    double variance_ratio = 0.0;
    const double carry = (1.0 - options.lambda) * (1.0 - options.lambda);
    for (std::size_t index = 0; index < count; ++index) {
        ewma = options.lambda * points[index] + (1.0 - options.lambda) * ewma;
        variance_ratio = options.lambda * options.lambda / static_cast<double>(sizes[index])
            + carry * variance_ratio;
        const double standard_error = sigma * std::sqrt(variance_ratio);
        result.plotted_values[index] = ewma;
        result.lower_control_limit[index] = center - options.limit_sigma * standard_error;
        result.upper_control_limit[index] = center + options.limit_sigma * standard_error;
        result.point_sigma[index] = standard_error;
    }
    apply_special_cause_tests(result, ControlChartKind::ewma, options.special_causes);
    return result;
}

ControlChartResult ewma_failure(const EwmaOptions& options, const char* code, const char* message)
{
    ControlChartResult result;
    resolve_special_cause_tests(
        options.special_causes, ControlChartKind::ewma, &result.diagnostics);
    add_error(result.diagnostics, code, message);
    return result;
}

}  // namespace

ControlChartResult ControlCharts::ewma_chart(
    const std::vector<double>& observations,
    const EwmaOptions& options)
{
    if (observations.empty() || !valid_ewma_options(options)) {
        ControlChartResult result;
        add_error(result.diagnostics, "invalid_ewma_options",
                  "EWMA 要求非空数据、lambda 位于 (0,1] 且控制限倍数大于 0。");
        return result;
    }
    if (!std::all_of(observations.begin(), observations.end(),
                     [](double value) { return std::isfinite(value); })) {
        return ewma_failure(options, "ewma_non_finite", "EWMA 不允许 NaN 或无穷观测。");
    }
    const double center = options.historical_mean.value_or(mean(observations));
    // 单值数据的 σ 用 MR̄/d2（Minitab 默认）。整体样本标准差会把均值漂移算进 σ，
    // 使控制限偏宽、漏报。
    const std::optional<double> sigma = options.historical_sigma.has_value()
        ? options.historical_sigma
        : estimate_sigma_from_mr(observations, 2, nullptr);
    if (!sigma.has_value() || !(*sigma > 0.0) || !std::isfinite(*sigma)) {
        return ewma_failure(options, "invalid_ewma_sigma", "EWMA 的过程标准差必须大于 0。");
    }
    return ewma_from_points(
        observations, std::vector<std::size_t>(observations.size(), 1), center, *sigma, options);
}

ControlChartResult ControlCharts::ewma_chart_subgroups(
    const std::vector<std::vector<double>>& subgroups,
    const EwmaOptions& options)
{
    if (subgroups.empty() || !valid_ewma_options(options)) {
        ControlChartResult result;
        add_error(result.diagnostics, "invalid_ewma_options",
                  "EWMA 要求非空数据、lambda 位于 (0,1] 且控制限倍数大于 0。");
        return result;
    }
    std::vector<double> points;
    std::vector<std::size_t> sizes;
    for (const auto& subgroup : subgroups) {
        if (subgroup.empty()
            || !std::all_of(subgroup.begin(), subgroup.end(),
                            [](double value) { return std::isfinite(value); })) {
            return ewma_failure(options, "ewma_non_finite",
                                "EWMA 的子组不能为空，也不允许 NaN 或无穷观测。");
        }
        points.push_back(mean(subgroup));
        sizes.push_back(subgroup.size());
    }
    const double center = options.historical_mean
        ? *options.historical_mean : detail::grand_mean(subgroups);
    double sigma = options.historical_sigma.value_or(0.0);
    if (!options.historical_sigma.has_value()) {
        // 子组数据的 σ 用合并标准差（子组大小可以不等）。
        const WithinSubgroupSigmaEstimate estimate = estimate_capability_within_sigma(
            subgroups, SubgroupSigmaMethod::pooled_standard_deviation);
        if (!estimate.ok) {
            return ewma_failure(options, "invalid_ewma_sigma", estimate.error_message.c_str());
        }
        sigma = estimate.sigma;
    }
    if (!(sigma > 0.0) || !std::isfinite(sigma)) {
        return ewma_failure(options, "invalid_ewma_sigma", "EWMA 的过程标准差必须大于 0。");
    }
    return ewma_from_points(points, sizes, center, sigma, options);
}

TimeWeightedControlChartResult ControlCharts::cusum_chart(
    const std::vector<double>& observations,
    const CusumOptions& options)
{
    TimeWeightedControlChartResult result;
    if (observations.empty() || !(options.sigma > 0.0)
        || !(options.h > 0.0) || !(options.k >= 0.0)) {
        add_error(result.diagnostics, "invalid_cusum_options",
                  "CUSUM 要求非空数据、sigma/h 大于 0 且 k 不小于 0。");
        return result;
    }
    const std::size_t count = observations.size();
    result.primary.plotted_values.resize(count);
    result.secondary.plotted_values.resize(count);
    result.primary.center_line.assign(count, 0.0);
    result.secondary.center_line.assign(count, 0.0);
    result.primary.lower_control_limit.assign(count, -options.h * options.sigma);
    result.primary.upper_control_limit.assign(count, options.h * options.sigma);
    result.secondary.lower_control_limit.assign(count, -options.h * options.sigma);
    result.secondary.upper_control_limit.assign(count, options.h * options.sigma);
    result.primary.signal_direction.assign(count, 0);
    result.secondary.signal_direction.assign(count, 0);
    double upper = options.fast_initial_response ? options.h * options.sigma / 2.0 : 0.0;
    double lower = options.fast_initial_response ? options.h * options.sigma / 2.0 : 0.0;
    for (std::size_t index = 0; index < count; ++index) {
        upper = std::max(0.0, upper + observations[index] - options.target
            - options.k * options.sigma);
        lower = std::max(0.0, lower + options.target - observations[index]
            - options.k * options.sigma);
        result.primary.plotted_values[index] = upper;
        result.secondary.plotted_values[index] = -lower;
        if (upper > options.h * options.sigma) {
            result.upper_signal_points.push_back(index);
            result.primary.signal_direction[index] = 1;
        }
        if (lower > options.h * options.sigma) {
            result.lower_signal_points.push_back(index);
            result.secondary.signal_direction[index] = -1;
        }
    }
    return result;
}

namespace {

std::optional<double> estimate_sigma_from_mr(
    const std::vector<double>& observations,
    int moving_range_length,
    std::vector<DiagnosticMessage>* diagnostics)
{
    const int length = std::max(2, moving_range_length);
    if (observations.size() < static_cast<std::size_t>(length)) {
        if (diagnostics != nullptr) {
            add_error(*diagnostics, "insufficient_data",
                      "需要足够观测以估计移动极差 σ。");
        }
        return std::nullopt;
    }
    std::vector<double> ranges;
    for (std::size_t index = static_cast<std::size_t>(length - 1);
         index < observations.size(); ++index) {
        const std::size_t start = index - static_cast<std::size_t>(length - 1);
        double minimum = observations[start];
        double maximum = observations[start];
        for (std::size_t inner = start; inner <= index; ++inner) {
            minimum = std::min(minimum, observations[inner]);
            maximum = std::max(maximum, observations[inner]);
        }
        ranges.push_back(maximum - minimum);
    }
    if (ranges.empty()) {
        return std::nullopt;
    }
    const double avg_mr = mean(ranges);
    const auto d2 = SpcConstants::d2(static_cast<std::size_t>(length));
    if (!d2.has_value() || !(*d2 > 0.0) || !(avg_mr >= 0.0)) {
        if (diagnostics != nullptr) {
            add_error(*diagnostics, "unsupported_mr_length",
                      "移动极差长度超出常数表或不合法。");
        }
        return std::nullopt;
    }
    return avg_mr / *d2;
}

}  // namespace

ZoneChartResult ControlCharts::zone_chart(
    const std::vector<double>& observations,
    const ZoneChartOptions& options)
{
    ZoneChartResult result;
    if (observations.size() < 2) {
        add_error(result.diagnostics, "zone_insufficient_n",
                  "区域图至少需要 2 个观测。");
        return result;
    }
    if (!std::all_of(observations.begin(), observations.end(),
                     [](double v) { return std::isfinite(v); })) {
        add_error(result.diagnostics, "zone_non_finite",
                  "区域图不允许非有限观测。");
        return result;
    }
    result.center = options.historical_mean.value_or(mean(observations));
    result.sigma = options.historical_sigma.value_or(0.0);
    if (!options.historical_sigma.has_value()) {
        const auto sigma = estimate_sigma_from_mr(
            observations, options.moving_range_length, &result.diagnostics);
        if (!sigma.has_value() || !(*sigma > 0.0)) {
            add_error(result.diagnostics, "zone_sigma",
                      "无法估计过程 σ（移动极差）。");
            return result;
        }
        result.sigma = *sigma;
    }
    if (!(result.sigma > 0.0)) {
        add_error(result.diagnostics, "zone_zero_sigma", "过程 σ 必须大于 0。");
        return result;
    }

    const std::size_t n = observations.size();
    result.individuals.plotted_values = observations;
    result.individuals.center_line.assign(n, result.center);
    result.individuals.lower_control_limit.assign(n, result.center - 3.0 * result.sigma);
    result.individuals.upper_control_limit.assign(n, result.center + 3.0 * result.sigma);
    result.individuals.point_sigma.assign(n, result.sigma);
    result.zone_scores.assign(n, 0.0);
    result.zone_band.assign(n, 0);

    // Jaehn 区域权重：1σ 内 0 分、1–2σ 2 分、2–3σ 4 分、3σ 及以外 8 分。
    // 累计得分只在两种情况下清零：点落到中心线另一侧，或上一个点已经报警。
    // 1σ 内的点记 0 分但不清零，否则靠近中心线的点会把同侧的持续偏移打断。
    static constexpr int kZoneWeights[] = {0, 2, 4, 8};
    double cumulative = 0.0;
    int side = 0;  // -1 中心线下方，+1 上方，0 尚未确定
    bool signalled = false;
    const double threshold = options.signal_threshold > 0.0 ? options.signal_threshold : 8.0;
    for (std::size_t index = 0; index < n; ++index) {
        const double z = (observations[index] - result.center) / result.sigma;
        const double abs_z = std::abs(z);
        const int band = abs_z >= 3.0 ? 3 : (abs_z >= 2.0 ? 2 : (abs_z >= 1.0 ? 1 : 0));
        result.zone_band[index] = band;
        // 恰好落在中心线上的点不算换侧，沿用当前一侧。
        const int point_side = (z > 0.0) ? 1 : ((z < 0.0) ? -1 : side);
        if (signalled || (side != 0 && point_side != side)) {
            cumulative = 0.0;
        }
        side = point_side;
        cumulative += static_cast<double>(kZoneWeights[band]);
        result.zone_scores[index] = cumulative;
        signalled = cumulative >= threshold;
        if (signalled) {
            result.signal_points.push_back(index);
        }
    }
    add_warning(result.diagnostics, "zone_jaehn_scoring",
                "区域得分采用 Jaehn 0/2/4/8 权重、累计阈值 8（formula_reference），"
                "不是 Minitab 自定义权重 golden。");
    result.individuals.diagnostics = result.diagnostics;
    return result;
}

ZmrChartResult ControlCharts::z_mr_chart(
    const std::vector<double>& observations,
    const ZmrOptions& options)
{
    ZmrChartResult result;
    if (observations.size() < 2) {
        add_error(result.diagnostics, "zmr_insufficient_n",
                  "Z-MR 至少需要 2 个观测。");
        return result;
    }
    if (!std::all_of(observations.begin(), observations.end(),
                     [](double v) { return std::isfinite(v); })) {
        add_error(result.diagnostics, "zmr_non_finite",
                  "Z-MR 不允许非有限观测。");
        return result;
    }

    std::vector<std::string> labels = options.group_labels;
    if (labels.size() != observations.size()) {
        labels.assign(observations.size(), "1");
    }

    // Map label -> (sum, count) for sample means; collect per-group values for sigma.
    std::vector<std::string> order;
    std::unordered_map<std::string, std::vector<double>> by_group;
    for (std::size_t i = 0; i < observations.size(); ++i) {
        if (by_group.find(labels[i]) == by_group.end()) {
            order.push_back(labels[i]);
        }
        by_group[labels[i]].push_back(observations[i]);
    }

    std::unordered_map<std::string, double> mu;
    std::unordered_map<std::string, double> sigma;
    const bool use_historical = !options.historical_means.empty()
        && options.historical_means.size() == order.size()
        && options.historical_sigmas.size() == order.size();
    if (use_historical) {
        for (std::size_t g = 0; g < order.size(); ++g) {
            mu[order[g]] = options.historical_means[g];
            sigma[order[g]] = options.historical_sigmas[g];
        }
    } else {
        add_warning(result.diagnostics, "zmr_sample_parameters",
                    "未提供完整历史 μ/σ；本轮用各组样本均值，并以各观测相对本组均值的"
                    "偏差序列的 MR/d2 估计合并 σ。");
        for (const auto& label : order) {
            mu[label] = mean(by_group[label]);
        }
        // σ 必须从扣除各组均值后的偏差估计。直接对原始观测取移动极差会把
        // 零件之间的均值差算进 σ，使 Z 被严重压缩、异常点不报警。
        std::vector<double> deviations(observations.size());
        for (std::size_t i = 0; i < observations.size(); ++i) {
            deviations[i] = observations[i] - mu[labels[i]];
        }
        const auto sigma_hat = estimate_sigma_from_mr(
            deviations, options.moving_range_length, &result.diagnostics);
        if (!sigma_hat.has_value() || !(*sigma_hat > 0.0)) {
            add_error(result.diagnostics, "zmr_sigma", "无法估计 σ。");
            return result;
        }
        for (const auto& label : order) {
            sigma[label] = *sigma_hat;
        }
    }

    const std::size_t n = observations.size();
    result.z_values.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double s = sigma[labels[i]];
        if (!(s > 0.0)) {
            add_error(result.diagnostics, "zmr_group_sigma",
                      "存在组 σ ≤ 0。");
            return result;
        }
        result.z_values[i] = (observations[i] - mu[labels[i]]) / s;
    }

    result.z_chart.plotted_values = result.z_values;
    result.z_chart.center_line.assign(n, 0.0);
    result.z_chart.lower_control_limit.assign(n, -3.0);
    result.z_chart.upper_control_limit.assign(n, 3.0);
    result.z_chart.point_sigma.assign(n, 1.0);

    // MR of Z with length 2 default
    const int length = std::max(2, options.moving_range_length);
    std::vector<double> mrs(n, std::numeric_limits<double>::quiet_NaN());
    std::vector<double> mr_for_avg;
    for (std::size_t index = static_cast<std::size_t>(length - 1); index < n; ++index) {
        const std::size_t start = index - static_cast<std::size_t>(length - 1);
        double minimum = result.z_values[start];
        double maximum = result.z_values[start];
        for (std::size_t inner = start; inner <= index; ++inner) {
            minimum = std::min(minimum, result.z_values[inner]);
            maximum = std::max(maximum, result.z_values[inner]);
        }
        mrs[index] = maximum - minimum;
        mr_for_avg.push_back(mrs[index]);
    }
    result.average_mr = mr_for_avg.empty() ? 0.0 : mean(mr_for_avg);
    // Z 已经标准化（σ = 1），所以 MR 图的中心线和控制限是固定值，不取决于数据
    // （Minitab 帮助文档：移动极差长度为 2 时中心线恒为 1.128，上限恒为 3.686，下限恒为 0）。
    const double d2 = SpcConstants::d2(static_cast<std::size_t>(length)).value_or(1.128);
    const double d3 = SpcConstants::d3(static_cast<std::size_t>(length)).value_or(0.8525);
    result.mr_chart.plotted_values = mrs;
    result.mr_chart.center_line.assign(n, d2);
    result.mr_chart.upper_control_limit.assign(n, d2 + 3.0 * d3);
    result.mr_chart.lower_control_limit.assign(n, std::max(0.0, d2 - 3.0 * d3));
    result.mr_chart.point_sigma.assign(n, d3);
    result.mr_chart.moving_ranges = mrs;
    apply_special_cause_tests(result.z_chart, ControlChartKind::z_mr, {});
    apply_special_cause_tests(result.mr_chart, ControlChartKind::moving_range, {});
    result.z_chart.diagnostics = result.diagnostics;
    result.mr_chart.diagnostics = result.diagnostics;
    return result;
}

ControlChartResult ControlCharts::moving_average_chart(
    const std::vector<double>& observations,
    const MovingAverageOptions& options)
{
    ControlChartResult result;
    const int window = std::max(2, options.window);
    if (observations.size() < static_cast<std::size_t>(window)) {
        add_error(result.diagnostics, "ma_insufficient_n",
                  "移动平均图需要至少 w 个观测。");
        return result;
    }
    if (!std::all_of(observations.begin(), observations.end(),
                     [](double v) { return std::isfinite(v); })) {
        add_error(result.diagnostics, "ma_non_finite",
                  "移动平均图不允许非有限观测。");
        return result;
    }
    const double center = options.historical_mean.value_or(mean(observations));
    double sigma = options.historical_sigma.value_or(0.0);
    if (!options.historical_sigma.has_value()) {
        const auto sigma_hat = estimate_sigma_from_mr(
            observations, options.moving_range_length, &result.diagnostics);
        if (!sigma_hat.has_value() || !(*sigma_hat > 0.0)) {
            add_error(result.diagnostics, "ma_sigma", "无法估计过程 σ。");
            return result;
        }
        sigma = *sigma_hat;
    }
    if (!(sigma > 0.0) || !(options.limit_sigma > 0.0)) {
        add_error(result.diagnostics, "ma_invalid_sigma",
                  "σ 与控制限倍数必须大于 0。");
        return result;
    }

    const std::size_t n = observations.size();
    result.plotted_values.assign(n, std::numeric_limits<double>::quiet_NaN());
    result.center_line.assign(n, center);
    result.lower_control_limit.assign(n, std::numeric_limits<double>::quiet_NaN());
    result.upper_control_limit.assign(n, std::numeric_limits<double>::quiet_NaN());
    result.point_sigma.assign(n, sigma / std::sqrt(static_cast<double>(window)));
    const double half = options.limit_sigma * sigma
        / std::sqrt(static_cast<double>(window));
    // 前 w−1 个点用已有观测的均值，控制限按实际点数加宽（Minitab 口径），不留空。
    double running = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        running += observations[i];
        if (i >= static_cast<std::size_t>(window)) {
            running -= observations[i - static_cast<std::size_t>(window)];
        }
        const double span = static_cast<double>(
            std::min(i + 1, static_cast<std::size_t>(window)));
        const double point_half = half * std::sqrt(static_cast<double>(window) / span);
        result.plotted_values[i] = running / span;
        result.lower_control_limit[i] = center - point_half;
        result.upper_control_limit[i] = center + point_half;
        result.point_sigma[i] = sigma / std::sqrt(span);
    }
    apply_special_cause_tests(result, ControlChartKind::moving_average, {});
    return result;
}

const std::vector<SpecialCauseTestSpec>& all_special_cause_tests()
{
    static const std::vector<SpecialCauseTestSpec> tests = [] {
        std::vector<SpecialCauseTestSpec> mapped;
        for (const SpecialCauseRuleSpec& rule : special_cause_rule_catalog()) {
            mapped.push_back({
                rule.number,
                rule.default_window_size,
                rule.rule_id,
                rule.display_name,
                rule.short_explanation});
        }
        return mapped;
    }();
    return tests;
}

std::vector<int> applicable_special_cause_tests(ControlChartKind kind)
{
    switch (kind) {
    case ControlChartKind::moving_range:
    case ControlChartKind::range:
    case ControlChartKind::stdev:
        return {1, 2, 3, 4};
    case ControlChartKind::ewma:
    case ControlChartKind::g:
    case ControlChartKind::t:
    case ControlChartKind::moving_average:
        return {1};
    case ControlChartKind::zone:
    case ControlChartKind::cusum:
        return {};
    case ControlChartKind::z_mr:
    // 属性图（P/NP/C/U 与 Laney）只适用检验 1–4：检验 5–8 依赖正态分区概率，
    // Minitab 的属性控制图也只提供前四条。
    case ControlChartKind::attribute:
    case ControlChartKind::laney:
        return {1, 2, 3, 4};
    case ControlChartKind::individuals:
    case ControlChartKind::xbar:
        break;
    }
    return {1, 2, 3, 4, 5, 6, 7, 8};
}

std::vector<int> default_special_cause_tests(ControlChartKind kind)
{
    // Minitab 默认只启用检验 1；其余规则由用户勾选。
    const std::vector<int> applicable = applicable_special_cause_tests(kind);
    if (std::find(applicable.begin(), applicable.end(), 1) != applicable.end()) {
        return {1};
    }
    return {};
}

ControlChartKind control_chart_kind_from_name(const std::string& name)
{
    if (name == "moving_range" || name == "mr") {
        return ControlChartKind::moving_range;
    }
    if (name == "xbar") {
        return ControlChartKind::xbar;
    }
    if (name == "range" || name == "r") {
        return ControlChartKind::range;
    }
    if (name == "stdev" || name == "s") {
        return ControlChartKind::stdev;
    }
    if (name == "attribute" || name == "p" || name == "np" || name == "c" || name == "u") {
        return ControlChartKind::attribute;
    }
    if (name == "laney") {
        return ControlChartKind::laney;
    }
    if (name == "ewma") {
        return ControlChartKind::ewma;
    }
    if (name == "cusum") {
        return ControlChartKind::cusum;
    }
    if (name == "g" || name == "g_chart") {
        return ControlChartKind::g;
    }
    if (name == "t" || name == "t_chart") {
        return ControlChartKind::t;
    }
    if (name == "zone" || name == "zone_chart") {
        return ControlChartKind::zone;
    }
    if (name == "z_mr" || name == "zmr") {
        return ControlChartKind::z_mr;
    }
    if (name == "moving_average" || name == "ma" || name == "ma_chart") {
        return ControlChartKind::moving_average;
    }
    return ControlChartKind::individuals;
}

std::string control_chart_kind_name(ControlChartKind kind)
{
    switch (kind) {
    case ControlChartKind::moving_range:
        return "moving_range";
    case ControlChartKind::xbar:
        return "xbar";
    case ControlChartKind::range:
        return "range";
    case ControlChartKind::stdev:
        return "stdev";
    case ControlChartKind::attribute:
        return "attribute";
    case ControlChartKind::laney:
        return "laney";
    case ControlChartKind::ewma:
        return "ewma";
    case ControlChartKind::cusum:
        return "cusum";
    case ControlChartKind::g:
        return "g";
    case ControlChartKind::t:
        return "t";
    case ControlChartKind::zone:
        return "zone";
    case ControlChartKind::z_mr:
        return "z_mr";
    case ControlChartKind::moving_average:
        return "moving_average";
    case ControlChartKind::individuals:
        break;
    }
    return "individuals";
}

SpecialCauseSelection special_cause_selection_from_configuration(
    const std::vector<int>& enabled_tests,
    const std::string& policy)
{
    return SpecialCauseSelection{enabled_tests, policy};
}

std::vector<int> parse_special_cause_tests(const std::string& text)
{
    std::string normalized = text;
    for (char& character : normalized) {
        if (character == ',' || character == ';' || character == '+' ) {
            character = ' ';
        }
    }
    std::string lowered = normalized;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    if (lowered.find("none") != std::string::npos && lowered.find_first_of("12345678") == std::string::npos) {
        return {};
    }
    std::vector<int> tests;
    std::stringstream stream(normalized);
    std::string token;
    while (stream >> token) {
        bool ok = !token.empty();
        int value = 0;
        for (const char character : token) {
            if (character < '0' || character > '9') {
                ok = false;
                break;
            }
            value = value * 10 + (character - '0');
        }
        if (ok && value >= 1 && value <= 8
            && std::find(tests.begin(), tests.end(), value) == tests.end()) {
            tests.push_back(value);
        }
    }
    std::sort(tests.begin(), tests.end());
    return tests;
}

std::string format_special_cause_tests(const std::vector<int>& tests)
{
    return format_special_cause_rule_names(tests);
}

std::vector<int> resolve_special_cause_tests(
    const SpecialCauseSelection& selection,
    ControlChartKind kind,
    std::vector<DiagnosticMessage>* diagnostics)
{
    const std::vector<int> applicable = applicable_special_cause_tests(kind);
    std::vector<int> chosen;
    const std::string& policy = selection.policy;
    if (!selection.enabled_tests.empty()) {
        chosen = selection.enabled_tests;
    } else if (policy == "explicit") {
        chosen.clear();
    } else if (policy == "all_applicable" || policy == "default_all_applicable") {
        chosen = applicable;
        if (diagnostics != nullptr) {
            diagnostics->push_back({
                DiagnosticMessage::Severity::info,
                "special_cause_policy_all_applicable",
                "已启用该图全部适用的特殊原因检验；"
                "检验越多越灵敏，误报也越多。Minitab 默认只启用「"
                + special_cause_rule_display_name(1) + "」。"});
        }
    } else {
        // minitab_like / default_minitab_like / 空 → 仅检验 1（Minitab 默认）。
        chosen = default_special_cause_tests(kind);
        if (diagnostics != nullptr && !chosen.empty()) {
            diagnostics->push_back({
                DiagnosticMessage::Severity::info,
                "special_cause_policy_minitab_like",
                "默认只启用「" + special_cause_rule_display_name(1)
                + "」（与 Minitab 默认一致）；其余检验可在对话框勾选。"});
        }
    }
    std::vector<int> filtered;
    std::vector<int> ignored;
    for (const int test : chosen) {
        if (std::find(applicable.begin(), applicable.end(), test) != applicable.end()) {
            if (std::find(filtered.begin(), filtered.end(), test) == filtered.end()) {
                filtered.push_back(test);
            }
        } else if (test >= 1 && test <= 8) {
            ignored.push_back(test);
        }
    }
    std::sort(filtered.begin(), filtered.end());
    if (diagnostics != nullptr && !ignored.empty()) {
        add_warning(
            *diagnostics,
            "test_not_applicable",
            "已忽略不适用于此控制图的特殊原因规则：" + format_special_cause_tests(ignored)
                + "。");
    }
    if (diagnostics != nullptr && kind == ControlChartKind::cusum) {
        add_warning(
            *diagnostics,
            "cusum_signals_only",
            "CUSUM 不使用 Shewhart 特殊原因规则（单点超出 3σ 控制限等），"
            "改用上/下侧累计和首次信号。");
    }
    return filtered;
}

void apply_special_cause_tests(
    ControlChartResult& result,
    ControlChartKind kind,
    const SpecialCauseSelection& selection)
{
    // Reapplying a selection replaces the prior rule messages, not the fit diagnostics.
    auto& messages = result.diagnostics;
    messages.erase(std::remove_if(messages.begin(), messages.end(), [](const auto& message) {
        const auto& code = message.code;
        return (code.size() == 5 && code.compare(0, 4, "test") == 0
                && code.back() >= '1' && code.back() <= '8')
            || code == "test_not_applicable" || code == "cusum_signals_only"
            || code == "special_cause_policy_all_applicable"
            || code == "special_cause_policy_minitab_like";
    }), messages.end());
    const std::vector<int> enabled = resolve_special_cause_tests(
        selection, kind, &messages);
    mark_special_cause_tests(result, enabled);
}

WithinSubgroupSigmaEstimate estimate_within_subgroup_sigma(
    const std::vector<std::vector<double>>& subgroups)
{
    WithinSubgroupSigmaEstimate estimate;
    if (subgroups.size() < 2) {
        estimate.error_code = "insufficient_subgroups";
        estimate.error_message = "组内 σ 至少需要两个子组。";
        return estimate;
    }
    const std::size_t subgroup_size = subgroups.front().size();
    if (subgroup_size < 2) {
        estimate.error_code = "invalid_subgroup_size";
        estimate.error_message = "各子组必须至少包含两个观测。";
        return estimate;
    }
    for (const auto& subgroup : subgroups) {
        if (subgroup.size() != subgroup_size) {
            estimate.error_code = "unequal_subgroups";
            estimate.error_message = "各子组必须具有相同观测数。";
            return estimate;
        }
        if (!std::all_of(subgroup.begin(), subgroup.end(),
                         [](double value) { return std::isfinite(value); })) {
            estimate.error_code = "non_finite_input";
            estimate.error_message = "子组不允许 NaN 或无穷观测。";
            return estimate;
        }
    }
    const bool use_range = subgroup_size <= 8;
    if (use_range) {
        const std::optional<double> d2 = SpcConstants::d2(subgroup_size);
        if (!d2.has_value()) {
            estimate.error_code = "unsupported_subgroup_size";
            estimate.error_message = "子组大小超出无偏常数表范围。";
            return estimate;
        }
        detail::CompensatedSum range_mean;
        for (const auto& subgroup : subgroups) {
            const auto minmax = std::minmax_element(subgroup.begin(), subgroup.end());
            const long double range = static_cast<long double>(*minmax.second) - *minmax.first;
            range_mean.add(range / subgroups.size());
        }
        estimate.sigma = static_cast<double>(range_mean.value() / *d2);
        estimate.method = "R̄ / d2(n)";
        estimate.chart = "range";
        estimate.ok = true;
        return estimate;
    }
    const double c4_value = c4(subgroup_size);
    if (!(c4_value > 0.0) || !std::isfinite(c4_value)) {
        estimate.error_code = "invalid_c4";
        estimate.error_message = "无法计算该子组大小的 c4。";
        return estimate;
    }
    detail::CompensatedSum s_mean;
    for (const auto& subgroup : subgroups) {
        s_mean.add(detail::subgroup_sigma(subgroup) / static_cast<long double>(subgroups.size()));
    }
    estimate.sigma = static_cast<double>(s_mean.value() / c4_value);
    estimate.method = "S̄ / c4";
    estimate.chart = "stdev";
    estimate.ok = true;
    return estimate;
}

namespace {

void fail_estimate(
    WithinSubgroupSigmaEstimate& estimate, const char* code, const char* message)
{
    estimate.ok = false;
    estimate.sigma = 0.0;
    estimate.error_code = code;
    estimate.error_message = message;
}

void estimate_pooled_sigma(
    const std::vector<const std::vector<double>*>& subgroups,
    WithinSubgroupSigmaEstimate& estimate)
{
    detail::ScaledSquares squared_deviations;
    std::size_t degrees_of_freedom = 0;
    for (const auto* group : subgroups) {
        const auto center = detail::measurement_center(*group);
        for (const double value : *group) {
            squared_deviations.add(std::ldexp(center.deviation(value), center.exponent()));
        }
        degrees_of_freedom += group->size() - 1;
    }
    const double pooled = squared_deviations.root_mean(degrees_of_freedom);
    estimate.sigma = pooled / c4(degrees_of_freedom + 1);
    estimate.method = "合并标准差 Sp / c4(ν+1)";
    estimate.chart = "stdev";
    estimate.ok = true;
}

void estimate_average_range_sigma(
    const std::vector<const std::vector<double>*>& subgroups,
    WithinSubgroupSigmaEstimate& estimate)
{
    double weighted_sum = 0.0;
    double weight_total = 0.0;
    for (const std::vector<double>* subgroup : subgroups) {
        const std::optional<double> d2 = SpcConstants::d2(subgroup->size());
        const std::optional<double> d3 = SpcConstants::d3(subgroup->size());
        if (!d2.has_value() || !d3.has_value() || !(*d3 > 0.0)) {
            fail_estimate(estimate, "unsupported_subgroup_size",
                          "R̄ 法的子组大小超出 d2/d3 常数表范围（2–25），请改用合并标准差。");
            return;
        }
        const auto minmax = std::minmax_element(subgroup->begin(), subgroup->end());
        const double weight = (*d2 * *d2) / (*d3 * *d3);
        weighted_sum += weight * (*minmax.second - *minmax.first) / *d2;
        weight_total += weight;
    }
    estimate.sigma = weighted_sum / weight_total;
    estimate.method = "R̄ / d2";
    estimate.chart = "range";
    estimate.ok = true;
}

void estimate_average_stdev_sigma(
    const std::vector<const std::vector<double>*>& subgroups,
    WithinSubgroupSigmaEstimate& estimate)
{
    double weighted_sum = 0.0;
    double weight_total = 0.0;
    for (const std::vector<double>* subgroup : subgroups) {
        const double c4_value = c4(subgroup->size());
        const double stdev = detail::subgroup_sigma(*subgroup);
        const double weight = (c4_value * c4_value) / (1.0 - c4_value * c4_value);
        weighted_sum += weight * stdev / c4_value;
        weight_total += weight;
    }
    estimate.sigma = weighted_sum / weight_total;
    estimate.method = "S̄ / c4";
    estimate.chart = "stdev";
    estimate.ok = true;
}

}  // namespace

WithinSubgroupSigmaEstimate estimate_capability_within_sigma(
    const std::vector<std::vector<double>>& subgroups,
    SubgroupSigmaMethod method)
{
    WithinSubgroupSigmaEstimate estimate;
    std::vector<const std::vector<double>*> informative;
    informative.reserve(subgroups.size());
    for (const auto& subgroup : subgroups) {
        if (!std::all_of(subgroup.begin(), subgroup.end(),
                         [](double value) { return std::isfinite(value); })) {
            fail_estimate(estimate, "non_finite_input", "子组不允许 NaN 或无穷观测。");
            return estimate;
        }
        if (subgroup.size() >= 2) {
            informative.push_back(&subgroup);
        }
    }
    if (informative.empty()) {
        fail_estimate(estimate, "insufficient_subgroups",
                      "组内 σ 至少需要一个含两个及以上观测的子组。");
        return estimate;
    }
    switch (method) {
    case SubgroupSigmaMethod::pooled_standard_deviation:
        estimate_pooled_sigma(informative, estimate);
        break;
    case SubgroupSigmaMethod::average_range:
        estimate_average_range_sigma(informative, estimate);
        break;
    case SubgroupSigmaMethod::average_standard_deviation:
        estimate_average_stdev_sigma(informative, estimate);
        break;
    }
    if (estimate.ok && !std::isfinite(estimate.sigma)) {
        fail_estimate(estimate, "invalid_within_sigma", "组内 σ 计算结果不是有限数。");
    }
    return estimate;
}

namespace {

double geometric_trials_cdf(double k, double probability)
{
    if (k < 1.0) {
        return 0.0;
    }
    return 1.0 - std::pow(1.0 - probability, k);
}

double interpolated_geometric_invcdf(double quantile, double probability)
{
    // 满足 1 − (1−p)^k ≥ q 的最小整数 k 有闭式解，不需要逐步搜索。
    double g_b = std::max(1.0, std::ceil(std::log1p(-quantile) / std::log1p(-probability)));
    // 闭式解可能因舍入差 1，向两侧各校正一步。
    while (g_b > 1.0 && geometric_trials_cdf(g_b - 1.0, probability) >= quantile) {
        g_b -= 1.0;
    }
    while (geometric_trials_cdf(g_b, probability) < quantile && g_b < 1.0e15) {
        g_b += 1.0;
    }
    const double g_a = g_b - 1.0;
    const double p_a = geometric_trials_cdf(g_a, probability);
    const double p_b = geometric_trials_cdf(g_b, probability);
    if (!(p_b > p_a)) {
        return g_a;
    }
    return g_a + (quantile - p_a) / (p_b - p_a);
}

void fill_constant_limits(
    ControlChartResult& result, double center, double lower, double upper)
{
    result.center_line.assign(result.plotted_values.size(), center);
    result.lower_control_limit.assign(
        result.plotted_values.size(), std::isfinite(lower) ? lower : std::numeric_limits<double>::quiet_NaN());
    result.upper_control_limit.assign(
        result.plotted_values.size(), std::isfinite(upper) ? upper : std::numeric_limits<double>::quiet_NaN());
}

}  // namespace

ControlChartResult ControlCharts::g_chart(
    const std::vector<double>& intervals,
    const std::vector<RowId>& source_rows,
    const SpecialCauseSelection& special_causes)
{
    ControlChartResult result;
    result.source_rows = source_rows;
    if (intervals.size() < 2) {
        add_error(result.diagnostics, "insufficient_g_points",
                  "G 图至少需要两个有限间隔。");
        return result;
    }
    double sum = 0.0;
    for (const double value : intervals) {
        if (!(value >= 0.0) || !std::isfinite(value)) {
            add_error(result.diagnostics, "invalid_g_interval",
                      "G 图间隔必须为非负有限数。");
            return result;
        }
        // The limits are geometric quantiles, which only describe whole counts of days
        // or opportunities between events. Fractional intervals are elapsed time and
        // would silently get limits from the wrong distribution.
        if (std::floor(value) != value) {
            add_error(result.diagnostics, "non_integer_g_interval",
                      "G 图的间隔是事件之间的天数或机会数，必须为非负整数；"
                      "连续时间间隔请改用 T 图。");
            return result;
        }
        sum += value;
    }
    const double count = static_cast<double>(intervals.size());
    const double mean = sum / count;
    // Minitab：p = ((N − 1) / N) / (x̄ + 1)。
    const double probability = ((count - 1.0) / count) / (mean + 1.0);
    if (!(probability > 0.0 && probability < 1.0)) {
        add_error(result.diagnostics, "invalid_g_probability",
                  "无法从间隔均值估计几何分布参数 p。");
        return result;
    }
    const double center = interpolated_geometric_invcdf(0.5, probability) - 1.0;
    double lower = interpolated_geometric_invcdf(0.00135, probability) - 1.0;
    const double upper = interpolated_geometric_invcdf(0.99865, probability) - 1.0;
    if (lower < 0.0) {
        lower = 0.0;
    }
    result.plotted_values = intervals;
    fill_constant_limits(result, center, lower, upper);
    apply_special_cause_tests(result, ControlChartKind::g, special_causes);
    return result;
}

ControlChartResult ControlCharts::t_chart(
    const std::vector<double>& intervals,
    const std::vector<RowId>& source_rows,
    const SpecialCauseSelection& special_causes)
{
    ControlChartResult result;
    result.source_rows = source_rows;
    std::vector<double> positive;
    bool had_zero = false;
    for (const double value : intervals) {
        if (!std::isfinite(value) || value < 0.0) {
            add_error(result.diagnostics, "invalid_t_interval",
                      "T 图间隔必须为非负有限数。");
            return result;
        }
        if (value == 0.0) {
            had_zero = true;
            continue;
        }
        positive.push_back(value);
    }
    if (positive.size() < 2) {
        add_error(result.diagnostics, "insufficient_t_points",
                  "T 图至少需要两个正间隔。");
        return result;
    }
    double shape = 0.0;
    double scale = 0.0;
    if (!had_zero) {
        const std::vector<bool> events(positive.size(), true);
        const WeibullResult fitted = fit_weibull(positive, events);
        result.diagnostics.insert(result.diagnostics.end(),
                                  fitted.diagnostics.cbegin(), fitted.diagnostics.cend());
        if (!fitted.identifiable || !fitted.converged || !(fitted.shape > 0.0)
            || !(fitted.scale > 0.0)) {
            add_error(result.diagnostics, "t_chart_weibull_failed",
                      "Weibull 参数无法识别，T 图控制限未计算。");
            return result;
        }
        shape = fitted.shape;
        scale = fitted.scale;
    } else {
        add_warning(result.diagnostics, "zero_interval_regression_used",
                    "存在 0 间隔，已排除后用 log-log 回归估计 Weibull 参数。");
        std::vector<double> ordered = positive;
        std::sort(ordered.begin(), ordered.end());
        const double n = static_cast<double>(ordered.size());
        double sum_x = 0.0;
        double sum_y = 0.0;
        double sum_xx = 0.0;
        double sum_xy = 0.0;
        for (std::size_t index = 0; index < ordered.size(); ++index) {
            const double probability = (static_cast<double>(index + 1) - 0.3) / (n + 0.4);
            const double x = std::log(-std::log(1.0 - probability));
            const double y = std::log(ordered[index]);
            sum_x += x;
            sum_y += y;
            sum_xx += x * x;
            sum_xy += x * y;
        }
        const double denominator = n * sum_xx - sum_x * sum_x;
        if (!(std::abs(denominator) > 0.0)) {
            add_error(result.diagnostics, "t_chart_regression_failed",
                      "0 间隔回归无法估计 Weibull 参数。");
            return result;
        }
        const double slope = (n * sum_xy - sum_x * sum_y) / denominator;
        const double intercept = (sum_y - slope * sum_x) / n;
        if (!(slope > 0.0) || !std::isfinite(intercept)) {
            add_error(result.diagnostics, "t_chart_regression_failed",
                      "0 间隔回归得到非正形状参数。");
            return result;
        }
        scale = std::exp(intercept);
        shape = 1.0 / slope;
    }
    const auto weibull_quantile = [shape, scale](double probability) {
        return scale * std::pow(-std::log(1.0 - probability), 1.0 / shape);
    };
    result.plotted_values = intervals;
    fill_constant_limits(
        result,
        weibull_quantile(0.5),
        weibull_quantile(0.00135),
        weibull_quantile(0.99865));
    apply_special_cause_tests(result, ControlChartKind::t, special_causes);
    return result;
}

}  // namespace datalab::domain::statistics
