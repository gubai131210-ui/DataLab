#pragma once

#include "domain/statistics/measurement_moments.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace datalab::domain::statistics::detail {

// Keep nearby readings as exact differences. Scaling by the binary exponent
// of the spread also makes a narrow predictor comparable to the intercept.
struct ModelScale {
    double origin = 0.0;
    int exponent = 0;

    ModelScale(double low, double high)
    {
        if (low >= high / 2.0 || high <= low / 2.0) {
            origin = low;
        }
        std::frexp(std::max(std::abs(low - origin), std::abs(high - origin)), &exponent);
    }

    explicit ModelScale(const std::vector<double>& data)
    {
        const auto bounds = std::minmax_element(data.begin(), data.end());
        *this = ModelScale(*bounds.first, *bounds.second);
    }

    double operator()(double x) const { return std::ldexp(x - origin, -exponent); }
    double distance(long double x) const { return restore_moment(x, exponent); }
    double square(long double x) const { return restore_moment(x, 2 * exponent); }
};

// Both one-way ANOVA and Tukey-Kramer must use the same within-group error.
// The caller has checked that each group is nonempty and finite.
struct OneWayMoments {
    ModelScale scale;
    std::vector<long double> means;
    std::vector<CenteredScale> centers;
    long double grand = 0.0L;
    long double within = 0.0L;
    long double between = 0.0L;

    explicit OneWayMoments(const std::vector<std::vector<double>>& groups)
        : scale(bounds(groups))
    {
        CompensatedSum sum;
        CompensatedSum errors;
        std::size_t count = 0;
        centers.reserve(groups.size());
        means.reserve(groups.size());
        for (const auto& group : groups) {
            centers.push_back(measurement_center(group));
            const auto& center = centers.back();
            CompensatedSum values;
            for (double x : group) {
                values.add(scale(x));
                const auto d = std::ldexp(center.deviation(x), center.exponent() - scale.exponent);
                errors.add(d * d);
            }
            means.push_back(values.value() / group.size());
            sum.add(values.value());
            count += group.size();
        }
        grand = sum.value() / count;
        within = errors.value();
        CompensatedSum effects;
        for (std::size_t i = 0; i < groups.size(); ++i) {
            const long double d = means[i] - grand;
            effects.add(groups[i].size() * d * d);
        }
        between = effects.value();
    }

private:
    static ModelScale bounds(const std::vector<std::vector<double>>& groups)
    {
        double low = std::numeric_limits<double>::infinity();
        double high = -low;
        for (const auto& group : groups) {
            const auto range = std::minmax_element(group.begin(), group.end());
            low = std::min(low, *range.first);
            high = std::max(high, *range.second);
        }
        return {low, high};
    }
};

}  // namespace datalab::domain::statistics::detail
