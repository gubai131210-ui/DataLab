#include "domain/statistics/descriptive_statistics.h"

#include "domain/statistics/centered_scale.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace datalab::domain::statistics {

std::optional<DescriptiveStatisticsResult> DescriptiveStatistics::calculate(
    const std::vector<double>& observations)
{
    return calculate(observations, 0, observations.size());
}

std::optional<DescriptiveStatisticsResult> DescriptiveStatistics::calculate(
    const std::vector<double>& observations,
    std::size_t missing_count,
    std::size_t total_count)
{
    if (observations.empty()) {
        return std::nullopt;
    }

    DescriptiveStatisticsResult result;
    result.count = observations.size();
    result.missing_count = missing_count;
    result.total_count = total_count == 0 ? observations.size() + missing_count : total_count;
    result.minimum = observations.front();
    result.maximum = observations.front();

    for (double observation : observations) {
        if (!std::isfinite(observation)) {
            return std::nullopt;
        }
        result.minimum = std::min(result.minimum, observation);
        result.maximum = std::max(result.maximum, observation);
    }

    const detail::CenteredScale center(observations, result.minimum, result.maximum);
    result.mean = center.mean();
    result.sum = center.sum();
    // Three order statistics need only partial selection. Work on a copy so
    // plotting and source-row mapping still see the original measurement order.
    std::vector<double> scratch = observations;
    const auto percentile = [&](double position) {
        // One-based p(n+1) rank, clamped at the sample endpoints.
        const double rank = position * (scratch.size() + 1.0) - 1.0;
        if (rank <= 0.0) {
            return result.minimum;
        }
        if (rank >= static_cast<double>(scratch.size() - 1)) {
            return result.maximum;
        }
        const auto lower_position = scratch.begin() + static_cast<std::ptrdiff_t>(rank);
        std::nth_element(scratch.begin(), lower_position, scratch.end());
        const double lower = *lower_position;
        const double fraction = rank - std::floor(rank);
        if (fraction == 0.0) {
            return lower;
        }
        const double upper = *std::min_element(lower_position + 1, scratch.end());
        if (lower < 0.0 && upper > 0.0) {
            return (1.0 - fraction) * lower + fraction * upper;
        }
        return lower + fraction * (upper - lower);
    };
    result.median = percentile(0.5);
    result.first_quartile = percentile(0.25);
    result.third_quartile = percentile(0.75);
    result.interquartile_range = result.third_quartile - result.first_quartile;
    result.range = result.maximum - result.minimum;

    detail::CompensatedSum squares;
    detail::CompensatedSum cubes;
    detail::CompensatedSum fourth_powers;
    for (double observation : observations) {
        const long double delta = center.deviation(observation);
        const long double square = delta * delta;
        squares.add(square);
        cubes.add(square * delta);
        fourth_powers.add(square * square);
    }

    const long double n = static_cast<long double>(observations.size());
    const long double m2 = squares.value() / n;
    result.population_standard_deviation = center.restore(std::sqrt(m2));
    if (observations.size() >= 2) {
        const long double sample_variance = squares.value() / (n - 1.0L);
        result.variance = detail::restore_moment(sample_variance, 2 * center.exponent());
        result.sample_standard_deviation = center.restore(std::sqrt(sample_variance));
        result.standard_error_of_mean = center.restore(std::sqrt(sample_variance / n));
    } else {
        // A single reading has no sample variance.
        result.variance = std::numeric_limits<double>::quiet_NaN();
    }
    // Scale cancels in standardized moments. Never materialize x^4 in original units.
    if (observations.size() >= 3 && m2 > 0.0L) {
        const long double m3 = cubes.value() / n;
        result.skewness = static_cast<double>(
            std::sqrt(n * (n - 1.0L)) / (n - 2.0L) * m3 / (m2 * std::sqrt(m2)));
    }
    if (observations.size() >= 4 && m2 > 0.0L) {
        const long double m4 = fourth_powers.value() / n;
        result.excess_kurtosis = static_cast<double>(
            ((n - 1.0L) / ((n - 2.0L) * (n - 3.0L)))
                * ((n + 1.0L) * (m4 / (m2 * m2) - 3.0L) + 6.0L));
    }

    return result;
}

}  // namespace datalab::domain::statistics
