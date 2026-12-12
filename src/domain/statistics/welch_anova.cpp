#include "domain/statistics/welch_anova.h"

#include "domain/statistics/model_scale.h"
#include "domain/statistics/welch_range.h"

#if __has_include("domain/statistics/analysis_cancellation.h")
#include "domain/statistics/analysis_cancellation.h"
#endif

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace datalab::domain::statistics {
namespace {

// Preserve the sub-ULP part of each group mean separately. A distant third
// group must not erase differences between two tightly clustered groups.
struct GroupMoment {
    long double anchor;
    long double offset;
    long double variance;

    // Scale before subtracting to avoid overflow in standardized statistics.
    // Compute the displayed difference separately in original units so a
    // subnormal standardized result cannot round away a measurable difference.
    long double difference(const GroupMoment& other, int exponent) const
    {
        detail::CompensatedSum sum;
        sum.add(std::ldexp(anchor, -exponent) - std::ldexp(other.anchor, -exponent));
        sum.add(std::ldexp(offset, -exponent));
        sum.add(-std::ldexp(other.offset, -exponent));
        return sum.value();
    }
};

void compare_groups(WelchAnovaResult& result, const detail::ModelScale& scale,
                    const std::vector<GroupMoment>& moments, double alpha)
{
    const auto count = result.groups.size();
    const detail::WelchRange distribution(count);
    std::map<double, double> critical_values;
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
#if __has_include("domain/statistics/analysis_cancellation.h")
            check_analysis_cancellation();
#endif
            const auto variance = moments[i].variance + moments[j].variance;
            const auto a = moments[i].variance / variance;
            const auto b = moments[j].variance / variance;
            const auto se = std::sqrt(variance);
            const auto difference = moments[i].difference(moments[j], scale.exponent);
            GamesHowellPair pair;
            pair.first = i;
            pair.second = j;
            pair.df = static_cast<double>(1.0L / (
                a * a / (result.groups[i].summary.count - 1)
                + b * b / (result.groups[j].summary.count - 1)));
            pair.q = static_cast<double>(std::sqrt(2.0L) * std::abs(difference) / se);
            pair.adjusted_p = distribution.survival(pair.q, pair.df);
            auto [entry, inserted] = critical_values.emplace(pair.df, 0.0);
            if (inserted) {
                entry->second = distribution.critical(alpha, pair.df);
            }
            const auto half = entry->second * se / std::sqrt(2.0L);
            pair.standard_error = scale.distance(se);
            pair.difference = detail::restore_moment(moments[i].difference(moments[j], 0), 0);
            pair.lower = scale.distance(difference - half);
            pair.upper = scale.distance(difference + half);
            pair.significant = std::abs(difference) > half;
            result.pairs.push_back(pair);
        }
    }
}

}  // namespace

WelchAnovaResult welch_anova(
    const std::vector<std::vector<double>>& groups,
    const std::vector<std::string>& labels, double confidence, bool compare_pairs)
{
    WelchAnovaResult result;
    const auto error = [&](const char* code, const std::string& text) {
        result.diagnostics.push_back({DiagnosticMessage::Severity::error, code, text});
    };
    const std::size_t count = groups.size();
    if (count < 2 || (!labels.empty() && labels.size() != count)) {
        error("invalid_welch_groups", "Welch 分析需要至少两组，组名数量须与组数一致。");
        return result;
    }
    if (!(confidence > 0.0 && confidence < 1.0)) {
        error("invalid_confidence_level", "置信水平须大于 0 且小于 100%。");
        return result;
    }
    std::set<std::string> names;
    double low = std::numeric_limits<double>::infinity();
    double high = -low;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& values = groups[i];
        const auto label = labels.empty() ? std::to_string(i + 1) : labels[i];
        if (label.empty() || !names.insert(label).second) {
            error("invalid_welch_label", "各组名称必须非空且唯一。");
        } else if (values.size() < 2) {
            error("insufficient_welch_group", "组「" + label + "」至少需要两个有效观测。");
        } else if (!std::all_of(values.begin(), values.end(), [](double v) {
                       return std::isfinite(v);
                   })) {
            error("non_finite_group", "组「" + label + "」含非有限观测值。");
        } else {
            const auto bounds = std::minmax_element(values.begin(), values.end());
            low = std::min(low, *bounds.first);
            high = std::max(high, *bounds.second);
        }
    }
    if (!result.diagnostics.empty()) {
        return result;
    }

    const detail::ModelScale scale(low, high);
    const double alpha = 1.0 - confidence;
    std::vector<GroupMoment> moments;
    moments.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto center = detail::measurement_center(groups[i]);
        const std::size_t n = groups[i].size();
        const auto label = labels.empty() ? std::to_string(i + 1) : labels[i];
        detail::CompensatedSum squares;
        for (double value : groups[i]) {
            const auto delta = center.deviation(value);
            squares.add(delta * delta);
        }
        const auto sample_variance = squares.value() / (n - 1);
        if (!(sample_variance > 0.0L)) {
            error("zero_welch_variance", "组「" + label
                  + "」的组内方差为零，无法计算 Welch 权重。请检查分辨率和重复记录。");
            continue;
        }
        const auto variance = std::ldexp(sample_variance / n,
                                         2 * (center.exponent() - scale.exponent));
        if (!std::isfinite(variance) || !(variance > 0.0L)) {
            error("welch_scale_range", "组「" + label + "」的方差超出可计算范围。");
            continue;
        }
        // Anchor at the rounded mean, not an arbitrary observation. For
        // [1e30, 1, -1e30] the offset from the first reading loses 1/3.
        const auto [anchor, offset] = center.mean_parts();
        moments.push_back({anchor, offset, variance});
        WelchGroup group;
        group.summary = {label, n, center.mean(), center.restore(std::sqrt(sample_variance))};
        group.standard_error = scale.distance(std::sqrt(variance));
        const auto half = -student_t_quantile(0.5 * alpha, static_cast<double>(n - 1))
            * std::sqrt(sample_variance / n);
        const auto margin = std::ldexp(half, center.exponent());
        group.lower = static_cast<double>(anchor + (offset - margin));
        group.upper = static_cast<double>(anchor + (offset + margin));
        result.groups.push_back(group);
        result.evidence.valid_count += n;
    }
    if (!result.diagnostics.empty()) {
        result.groups.clear();
        return result;
    }

    // Normalize the precision weights by their maximum to avoid reciprocals
    // of very small variances. Keep location terms in the common coordinates.
    const auto& reference = *std::min_element(moments.begin(), moments.end(),
        [](const GroupMoment& a, const GroupMoment& b) { return a.variance < b.variance; });
    const auto smallest = reference.variance;
    detail::CompensatedSum weights;
    detail::CompensatedSum weighted_sum;
    for (std::size_t i = 0; i < count; ++i) {
        const auto w = smallest / moments[i].variance;
        weights.add(w);
        weighted_sum.add(w * moments[i].difference(reference, scale.exponent));
    }
    const auto weighted_mean = weighted_sum.value() / weights.value();
    detail::CompensatedSum effects;
    detail::CompensatedSum correction;
    for (std::size_t i = 0; i < count; ++i) {
        const auto fraction = (smallest / moments[i].variance) / weights.value();
        result.groups[i].weight_fraction = static_cast<double>(fraction);
        const auto difference = moments[i].difference(reference, scale.exponent) - weighted_mean;
        effects.add(difference * difference / moments[i].variance);
        correction.add((1.0L - fraction) * (1.0L - fraction) / (groups[i].size() - 1));
    }
    const auto k = static_cast<long double>(count);
    const auto term = correction.value() / (k * k - 1.0L);
    result.numerator_df = static_cast<double>(count - 1);
    result.denominator_df = static_cast<double>(1.0L / (3.0L * term));
    result.f_statistic = static_cast<double>(
        effects.value() / (k - 1.0L) / (1.0L + 2.0L * (k - 2.0L) * term));
    result.p_value = f_right_tail(result.f_statistic, result.numerator_df, result.denominator_df);
    result.evidence.method_version = "1";
    result.evidence.degrees_of_freedom = result.denominator_df;
    result.evidence.alpha = alpha;
    result.evidence.confidence_level = confidence;
    result.evidence.assumption_status = "not_verified";
    if (compare_pairs) {
        compare_groups(result, scale, moments, alpha);
    }
    return result;
}

}  // namespace datalab::domain::statistics
