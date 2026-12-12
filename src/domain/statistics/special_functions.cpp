#include "domain/statistics/special_functions.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace datalab::domain::statistics {
namespace {

constexpr int kMaxIterations = 20000;
constexpr double kRelativeTolerance = 1.0e-15;
constexpr double kTiny = 1.0e-300;

double log_prefactor(double shape, double value)
{
    return -value + shape * std::log(value) - std::lgamma(shape);
}

// x < a + 1 时收敛快的级数展开，返回 P(a, x)。
double lower_by_series(double shape, double value)
{
    double term = 1.0 / shape;
    double sum = term;
    for (int index = 1; index <= kMaxIterations; ++index) {
        term *= value / (shape + static_cast<double>(index));
        sum += term;
        if (std::abs(term) < std::abs(sum) * kRelativeTolerance) {
            break;
        }
    }
    return sum * std::exp(log_prefactor(shape, value));
}

// x >= a + 1 时收敛快的连分式（修正 Lentz 法），返回 Q(a, x)。
double upper_by_continued_fraction(double shape, double value)
{
    double b = value + 1.0 - shape;
    double c = 1.0 / kTiny;
    double d = 1.0 / b;
    double h = d;
    for (int index = 1; index <= kMaxIterations; ++index) {
        const double an = -static_cast<double>(index)
            * (static_cast<double>(index) - shape);
        b += 2.0;
        d = an * d + b;
        if (std::abs(d) < kTiny) {
            d = kTiny;
        }
        c = b + an / c;
        if (std::abs(c) < kTiny) {
            c = kTiny;
        }
        d = 1.0 / d;
        const double delta = d * c;
        h *= delta;
        if (std::abs(delta - 1.0) < kRelativeTolerance) {
            break;
        }
    }
    return std::exp(log_prefactor(shape, value)) * h;
}

}  // namespace

double upper_regularized_gamma(double shape, double value)
{
    if (!(shape > 0.0) || !(value >= 0.0) || !std::isfinite(shape)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (value == 0.0) {
        return 1.0;
    }
    if (!std::isfinite(value)) {
        return 0.0;
    }
    if (value < shape + 1.0) {
        return std::clamp(1.0 - lower_by_series(shape, value), 0.0, 1.0);
    }
    return std::clamp(upper_by_continued_fraction(shape, value), 0.0, 1.0);
}

double lower_regularized_gamma(double shape, double value)
{
    if (!(shape > 0.0) || !(value >= 0.0) || !std::isfinite(shape)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (value == 0.0) {
        return 0.0;
    }
    if (!std::isfinite(value)) {
        return 1.0;
    }
    if (value < shape + 1.0) {
        return std::clamp(lower_by_series(shape, value), 0.0, 1.0);
    }
    return std::clamp(1.0 - upper_by_continued_fraction(shape, value), 0.0, 1.0);
}

double chi_square_survival(double statistic, double degrees_of_freedom)
{
    if (!std::isfinite(statistic) || !(statistic >= 0.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return upper_regularized_gamma(degrees_of_freedom / 2.0, statistic / 2.0);
}

}  // namespace datalab::domain::statistics
