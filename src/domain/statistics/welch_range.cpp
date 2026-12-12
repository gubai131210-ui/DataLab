#include "domain/statistics/welch_range.h"

#include "domain/statistics/hypothesis_tests.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace datalab::domain::statistics::detail {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double sqrt_two = 1.41421356237309504880;

// Positive abscissas and weights of the 16-point Gauss-Legendre rule.
template <typename Function>
double integrate_panel(double start, double end, const Function& f)
{
    constexpr double x[] = {0.09501250983763744, 0.2816035507792589, 0.4580167776572274,
        0.6178762444026438, 0.7554044083550030, 0.8656312023878317,
        0.9445750230732326, 0.9894009349916499};
    constexpr double w[] = {0.1894506104550685, 0.1826034150449236, 0.16915651939500254,
        0.14959598881657673, 0.12462897125553387, 0.09515851168249278,
        0.06225352393864789, 0.027152459411754095};
    const double mid = (start + end) * 0.5;
    const double half = (end - start) * 0.5;
    double sum = 0.0;
    for (int i = 0; i < 8; ++i) {
        const double d = x[i] * half;
        sum += w[i] * (f(mid - d) + f(mid + d));
    }
    return half * sum;
}

double phi(double z)
{
    return 0.5 * std::erfc(-z / sqrt_two);
}

// Condition on the maximum z. Evaluate the complement inside the integral
// so small upper tails survive even when the CDF rounds to one.
double normal_range_tail(double width, double k)
{
    double sum = 0.0;
    for (int left = -10; left < 22; ++left) {
        sum += integrate_panel(left, left + 1, [=](double z) {
            const double cumulative = phi(z);
            const double ratio = phi(z - width) / cumulative;
            const double outside = ratio >= 1.0 ? 1.0
                : -std::expm1((k - 1.0) * std::log1p(-ratio));
            return std::exp(-0.5 * z * z) * std::pow(cumulative, k - 1.0) * outside;
        });
    }
    return k * sum / std::sqrt(2.0 * pi);
}

}  // namespace

WelchRange::WelchRange(std::size_t groups) : groups_(static_cast<double>(groups))
{
    if (groups <= 2) {
        return;
    }
    // Chebyshev expansion of log P(range > x) on each unit interval.
    for (int p = 0; p < panels; ++p) {
        for (int i = 0; i < order; ++i) {
            const double angle = pi * (i + 0.5) / order;
            const double width = p + 0.5 * (1.0 + std::cos(angle));
            const double log_p = std::log(normal_range_tail(width, groups_));
            for (int j = 0; j < order; ++j) {
                log_tail_[p][j] += (2.0 / order) * log_p * std::cos(j * angle);
            }
        }
        log_tail_[p][0] *= 0.5;
    }
}

double WelchRange::normal_survival(double width) const
{
    if (width >= panels) {
        // At 20 standard deviations the overlap of directed pair tails
        // is negligible. Avoid extrapolating the polynomial outside its panel.
        return groups_ * (groups_ - 1.0) * phi(-width / sqrt_two);
    }
    const int p = static_cast<int>(width);
    const double x = 2.0 * (width - p) - 1.0;
    double next = 0.0;
    double after = 0.0;
    for (int j = order - 1; j > 0; --j) {
        const double current = log_tail_[p][j] + 2.0 * x * next - after;
        after = next;
        next = current;
    }
    return std::exp(log_tail_[p][0] + x * next - after);
}

double WelchRange::survival(double q, double df) const
{
    if (groups_ < 2 || !(df >= 1.0) || !std::isfinite(df) || std::isnan(q)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (q <= 0.0) {
        return 1.0;
    }
    if (!std::isfinite(q)) {
        return 0.0;
    }
    if (groups_ == 2.0) {
        return 2.0 * student_t_cdf(-q / sqrt_two, df);
    }
    // u = sqrt(2 df) log(s), s = sqrt(chi-square(df)/df). This removes
    // the endpoint singularity for fractional df and resolves narrow peaks.
    const double scale = std::sqrt(2.0 * df);
    const double a = 0.5 * df;
    const double log_norm = a > 10000.0
        ? -0.5 * std::log(2.0 * pi) - 1.0 / (12.0 * a)
        : a * (std::log(a) - 1.0) - std::lgamma(a) - 0.5 * std::log(a);
    const double r = q / scale;
    const double peak = -0.5 * scale * (r > 1e150 ? 2.0 * std::log(r) : std::log1p(r * r));
    const auto density_tail = [&](double u) {
        const double log_s = u / scale;
        const double exponent = a * (2.0 * log_s - std::expm1(2.0 * log_s));
        return std::exp(log_norm + exponent) * normal_survival(q * std::exp(log_s));
    };
    double sum = 0.0;
    // The left tail decays only exponentially for small df. Integrate out
    // from the peak until both sides are below the relative error budget.
    const double step = df < 4.0 ? 1.0 : 2.0;
    for (int i = 0; i < 64; ++i) {
        const double left = peak - step * i;
        const double right = peak + step * i;
        const double mass = integrate_panel(left - step, left, density_tail)
            + integrate_panel(right, right + step, density_tail);
        sum += mass;
        if (i >= 5 && mass <= sum * 1e-16) {
            break;
        }
    }
    return std::clamp(sum, 0.0, 1.0);
}

double WelchRange::critical(double alpha, double df) const
{
    if (!(alpha > 0.0 && alpha < 1.0) || groups_ < 2 || !(df >= 1.0)
        || !std::isfinite(df)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (groups_ == 2.0) {
        return -sqrt_two * student_t_quantile(0.5 * alpha, df);
    }
    double low = 0.0;
    double high = 4.0;
    double f_low = 1.0 - alpha;
    double f_high = survival(high, df) - alpha;
    while (f_high > 0.0) {
        low = high;
        f_low = f_high;
        high *= 2.0;
        f_high = survival(high, df) - alpha;
    }
    // Illinois interpolation with a bracket. Halve the opposite endpoint
    // weight when the same side is replaced in consecutive iterations.
    int side = 0;
    for (int i = 0; i < 70; ++i) {
        const double mid = low + (high - low) * (f_low / (f_low - f_high));
        if (!(mid > low && mid < high)) {
            return std::abs(f_low) < std::abs(f_high) ? low : high;
        }
        const double residual = survival(mid, df) - alpha;
        if (std::abs(residual) < 1e-13 * alpha) {
            return mid;
        }
        if (residual > 0.0) {
            low = mid;
            f_low = residual;
            if (side == 1) {
                f_high *= 0.5;
            }
            side = 1;
        } else {
            high = mid;
            f_high = residual;
            if (side == -1) {
                f_low *= 0.5;
            }
            side = -1;
        }
    }
    return 0.5 * (low + high);
}

}  // namespace datalab::domain::statistics::detail
