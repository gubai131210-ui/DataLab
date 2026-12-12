#include "domain/statistics/orthogonal_regression.h"

#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace datalab::domain::statistics {
namespace {

double sum_of_squares(const std::vector<double>& values, double mean)
{
    double total = 0.0;
    for (double value : values) {
        const double centered = value - mean;
        total += centered * centered;
    }
    return total;
}

double sum_of_products(
    const std::vector<double>& x,
    const std::vector<double>& y,
    double mean_x,
    double mean_y)
{
    double total = 0.0;
    for (std::size_t index = 0; index < x.size(); ++index) {
        total += (x[index] - mean_x) * (y[index] - mean_y);
    }
    return total;
}

double raw_sum_of_squares(const std::vector<double>& values)
{
    return std::inner_product(values.cbegin(), values.cend(), values.cbegin(), 0.0);
}

double raw_sum_of_products(const std::vector<double>& x, const std::vector<double>& y)
{
    double total = 0.0;
    for (std::size_t index = 0; index < x.size(); ++index) {
        total += x[index] * y[index];
    }
    return total;
}

double mle_slope_from_moments(double s_xx, double s_yy, double s_xy)
{
    const double discriminant = (s_yy - s_xx) * (s_yy - s_xx) + 4.0 * s_xy * s_xy;
    return (s_yy - s_xx + std::sqrt(std::max(0.0, discriminant))) / (2.0 * s_xy);
}

}  // namespace

OrthogonalRegressionResult fit_orthogonal_regression(
    const std::vector<double>& x,
    const std::vector<double>& y,
    const OrthogonalRegressionOptions& options)
{
    OrthogonalRegressionResult result;
    result.fit_intercept = options.fit_intercept;
    result.confidence_level = options.confidence_level;

    if (x.size() != y.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "orthogonal_shape_mismatch",
            "正交回归要求 X 与 Y 等长。"});
        return result;
    }
    if (!(options.confidence_level > 0.0 && options.confidence_level < 1.0)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "orthogonal_invalid_confidence",
            "置信水平必须在 (0, 1) 内。"});
        return result;
    }

    std::vector<double> xs;
    std::vector<double> ys;
    xs.reserve(x.size());
    ys.reserve(y.size());
    for (std::size_t index = 0; index < x.size(); ++index) {
        if (std::isfinite(x[index]) && std::isfinite(y[index])) {
            xs.push_back(x[index]);
            ys.push_back(y[index]);
        } else {
            ++result.missing_count;
        }
    }
    result.n = xs.size();
    const std::size_t min_n = options.fit_intercept ? 3 : 2;
    if (result.n < min_n) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "orthogonal_insufficient_data",
            options.fit_intercept
                ? "正交回归（含截距）至少需要 3 个 complete-case 点。"
                : "过原点正交回归至少需要 2 个 complete-case 点。"});
        return result;
    }

    double mean_x = 0.0;
    double mean_y = 0.0;
    if (options.fit_intercept) {
        mean_x = std::accumulate(xs.cbegin(), xs.cend(), 0.0)
            / static_cast<double>(xs.size());
        mean_y = std::accumulate(ys.cbegin(), ys.cend(), 0.0)
            / static_cast<double>(ys.size());
        result.s_xx = sum_of_squares(xs, mean_x);
        result.s_yy = sum_of_squares(ys, mean_y);
        result.s_xy = sum_of_products(xs, ys, mean_x, mean_y);
    } else {
        result.s_xx = raw_sum_of_squares(xs);
        result.s_yy = raw_sum_of_squares(ys);
        result.s_xy = raw_sum_of_products(xs, ys);
    }

    if (std::abs(result.s_xy) < 1.0e-12) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "orthogonal_zero_covariance",
            "S_xy 接近 0，无法估计正交回归斜率。"});
        return result;
    }

    const double slope = mle_slope_from_moments(result.s_xx, result.s_yy, result.s_xy);
    result.slope = slope;
    if (options.fit_intercept) {
        result.intercept = mean_y - slope * mean_x;
    } else {
        result.intercept = 0.0;
    }

    std::vector<double> x_work;
    std::vector<double> y_work;
    x_work.reserve(xs.size());
    y_work.reserve(ys.size());
    if (options.fit_intercept) {
        for (std::size_t index = 0; index < xs.size(); ++index) {
            x_work.push_back(xs[index] - mean_x);
            y_work.push_back(ys[index] - mean_y);
        }
    } else {
        x_work = xs;
        y_work = ys;
    }

    // The slope solves sum(psi_i) = 0 with psi_i = (y_i - b x_i)(x_i + b y_i), which
    // expands to S_xy b^2 + (S_xx - S_yy) b - S_xy = 0, the equation the MLE root above
    // satisfies. The sandwich variance needs this score and its own derivative
    // d(psi_i)/db = y_i^2 - x_i^2 - 2 b x_i y_i; any other pair is not centred at the
    // estimate and gives a wrong standard error.
    double psi_sum_sq = 0.0;
    double psi_prime_sum = 0.0;
    for (std::size_t index = 0; index < x_work.size(); ++index) {
        const double xc = x_work[index];
        const double yc = y_work[index];
        const double psi = (yc - slope * xc) * (xc + slope * yc);
        const double psi_prime = yc * yc - xc * xc - 2.0 * slope * xc * yc;
        psi_sum_sq += psi * psi;
        psi_prime_sum += psi_prime;
    }

    const double mean_psi_prime = psi_prime_sum / static_cast<double>(result.n);
    if (std::abs(mean_psi_prime) < 1.0e-12) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "orthogonal_flat_score",
            "Delta 法得分函数导数接近 0；标准误可能不稳定。"});
    } else {
        const double mean_psi_sq = psi_sum_sq / static_cast<double>(result.n);
        const double variance = mean_psi_sq
            / (mean_psi_prime * mean_psi_prime * static_cast<double>(result.n));
        const double standard_error = std::sqrt(std::max(0.0, variance));
        result.slope_standard_error = standard_error;
        const double critical = standard_normal_quantile(
            0.5 + options.confidence_level / 2.0);
        result.slope_ci_lower = slope - critical * standard_error;
        result.slope_ci_upper = slope + critical * standard_error;
    }

    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "orthogonal_method",
        "等方差正交回归 MLE 斜率；CI 为 delta 法近似，非 Minitab golden。"});
    return result;
}

}  // namespace datalab::domain::statistics
