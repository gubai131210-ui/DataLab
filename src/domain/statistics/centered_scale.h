#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace datalab::domain::statistics::detail {

// Neumaier summation retains small terms even when the next term is larger.
class CompensatedSum {
public:
    void add(long double value)
    {
        const long double next = sum_ + value;
        correction_ += std::abs(sum_) >= std::abs(value)
            ? (sum_ - next) + value : (value - next) + sum_;
        sum_ = next;
    }

    long double value() const { return sum_ + correction_; }

private:
    long double sum_ = 0.0L;
    long double correction_ = 0.0L;
};

// A nonzero moment outside the double range is unavailable, never a measured zero.
inline double restore_moment(long double value, int exponent)
{
    const long double scaled = std::ldexp(value, exponent);
    if (!std::isfinite(scaled) || std::abs(scaled) > std::numeric_limits<double>::max()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double result = static_cast<double>(scaled);
    return result == 0.0 && value != 0.0L ? std::numeric_limits<double>::quiet_NaN() : result;
}

// Nonempty finite input. Keep the mean offset separate: adding it to a large
// datum and rounding back to double can change even a two-point variance.
// Binary scaling also protects high moments on platforms with 64-bit long double.
class CenteredScale {
public:
    CenteredScale(const std::vector<double>& data, double minimum, double maximum)
    {
        const double magnitude = std::max(std::abs(minimum), std::abs(maximum));
        std::frexp(magnitude, &exponent_);
        exponent_ = std::clamp(exponent_, -1022, 1023);
        factor_ = std::ldexp(1.0L, -exponent_);
        const long double low = minimum * factor_;
        const long double high = maximum * factor_;
        // Subtraction is exact for nearby same-sign values. Use zero as
        // origin for mixed signs so cancellation can be compensated directly.
        if (low >= high / 2.0L || high <= low / 2.0L) {
            origin_ = low;
        }
        CompensatedSum offsets;
        CompensatedSum tiny;
        for (double value : data) {
            const long double scaled = value * factor_;
            if (value != 0.0 && std::abs(scaled) < std::numeric_limits<double>::min()) {
                // Retain tiny original terms when larger positive and negative
                // readings cancel. On Windows long double may equal double.
                tiny.add(value);
            } else {
                offsets.add(scaled - origin_);
            }
        }
        mean_offset_ = offsets.value() / data.size();
        sum_ = origin_ * data.size() + offsets.value();
        residual_ = tiny.value();
        residual_mean_ = residual_ / data.size();
    }

    long double deviation(double value) const { return (value * factor_ - origin_) - mean_offset_; }
    int exponent() const { return exponent_; }
    double mean() const { return restore(origin_ + mean_offset_) + static_cast<double>(residual_mean_); }
    // Return the rounded main part and its correction in measurement units.
    // A tiny term retained outside the scaled sum must be added exactly once.
    std::pair<double, long double> mean_parts() const
    {
        const double main = restore(origin_ + mean_offset_);
        return {main, std::ldexp(-deviation(main), exponent_) + residual_mean_};
    }

    double sum() const { return restore(sum_) + static_cast<double>(residual_); }
    double restore(long double value) const
    {
        return static_cast<double>(std::ldexp(value, exponent_));
    }

private:
    int exponent_ = 0;
    long double factor_ = 1.0L;
    long double origin_ = 0.0L;
    long double mean_offset_ = 0.0L;
    long double sum_ = 0.0L;
    long double residual_ = 0.0L;
    long double residual_mean_ = 0.0L;
};

}  // namespace datalab::domain::statistics::detail
