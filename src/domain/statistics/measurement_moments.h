#pragma once

#include "domain/statistics/centered_scale.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace datalab::domain::statistics::detail {

// Streaming scaled sum of squares, including on platforms where long double
// has the same exponent range as double. Only the final root needs original units.
class ScaledSquares {
public:
    void add(long double value)
    {
        const long double magnitude = std::abs(value);
        if (magnitude == 0.0L) {
            return;
        }
        if (magnitude > scale_) {
            const long double ratio = scale_ / magnitude;
            squares_ = 1.0L + squares_ * ratio * ratio;
            scale_ = magnitude;
        } else {
            const long double ratio = magnitude / scale_;
            squares_ += ratio * ratio;
        }
    }

    double root_mean(long double denominator) const
    {
        return static_cast<double>(scale_ * std::sqrt(squares_ / denominator));
    }

private:
    long double scale_ = 0.0L;
    long double squares_ = 0.0L;
};

inline CenteredScale measurement_center(const std::vector<double>& values)
{
    const auto bounds = std::minmax_element(values.begin(), values.end());
    return CenteredScale(values, *bounds.first, *bounds.second);
}

inline double measurement_mean(const std::vector<double>& values)
{
    return values.empty() ? std::numeric_limits<double>::quiet_NaN()
                          : measurement_center(values).mean();
}

inline double sample_sigma(const std::vector<double>& values, const CenteredScale& center)
{
    if (values.size() < 2) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    CompensatedSum squares;
    for (const double value : values) {
        const long double delta = center.deviation(value);
        squares.add(delta * delta);
    }
    return center.restore(std::sqrt(squares.value() / (values.size() - 1)));
}

inline double subgroup_sigma(const std::vector<double>& group)
{
    return sample_sigma(group, measurement_center(group));
}

inline double grand_mean(const std::vector<std::vector<double>>& groups)
{
    // Divide only after accumulating all observations, even for unequal groups.
    int exponent = 0;
    double magnitude = 0.0;
    std::size_t n = 0;
    for (const auto& group : groups) {
        n += group.size();
        for (const double value : group) {
            magnitude = std::max(magnitude, std::abs(value));
        }
    }
    std::frexp(magnitude, &exponent);
    const long double factor = std::ldexp(1.0L, -std::clamp(exponent, -1022, 1023));
    CompensatedSum sum;
    for (const auto& group : groups) {
        for (const double value : group) {
            sum.add(value * factor);
        }
    }
    return static_cast<double>((sum.value() / n) / factor);
}

// Keep the common location out of the moving ranges. For nearby, same-sign
// readings all offsets from the chosen observation are exactly representable.
struct GroupLocations {
    double origin = 0.0;
    std::vector<double> offsets;
};

inline GroupLocations group_locations(const std::vector<std::vector<double>>& groups)
{
    double low = std::numeric_limits<double>::infinity();
    double high = -low;
    for (const auto& group : groups) {
        for (double value : group) {
            low = std::min(low, value);
            high = std::max(high, value);
        }
    }
    GroupLocations result;
    if (low >= high / 2.0 || high <= low / 2.0) {
        result.origin = low;
    }
    result.offsets.reserve(groups.size());
    for (const auto& group : groups) {
        if (!group.empty()) {
            const auto center = measurement_center(group);
            result.offsets.push_back(result.origin == 0.0
                ? center.mean() : center.restore(-center.deviation(result.origin)));
        }
    }
    return result;
}

struct VarianceComponents {
    double between;
    double combined;
    bool truncated;
};

// sqrt(a² - b²) without forming either square in the measurement units.
inline VarianceComponents separate_variation(
    double sigma_xbar, double within, std::size_t subgroup_size)
{
    const double noise = within / std::sqrt(static_cast<double>(subgroup_size));
    if (sigma_xbar <= noise) {
        return {0.0, within, sigma_xbar < noise};
    }
    const double between = sigma_xbar * std::sqrt(
        ((sigma_xbar - noise) / sigma_xbar) * (1.0 + noise / sigma_xbar));
    return {between, std::hypot(between, within), false};
}

}  // namespace datalab::domain::statistics::detail
