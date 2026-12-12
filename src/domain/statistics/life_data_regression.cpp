#include "domain/statistics/life_data_regression.h"

#include "domain/statistics/normal_distribution.h"
#include "domain/statistics/reliability.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>
#include <vector>

namespace datalab::domain::statistics {
namespace {

using Matrix = std::vector<std::vector<double>>;

constexpr double kPi = 3.14159265358979323846;
constexpr std::size_t kMaxCovariates = 3;

struct AlignedRegressionData {
    std::vector<double> times;
    std::vector<double> log_times;
    std::vector<bool> events;
    std::vector<std::vector<double>> covariates;
    std::size_t covariate_count = 0;
};

double normal_cdf(double x)
{
    return 0.5 * std::erfc(-x / std::sqrt(2.0));
}

double normal_quantile(double p)
{
    if (p <= 0.0) {
        return -8.0;
    }
    if (p >= 1.0) {
        return 8.0;
    }
    return standard_normal_quantile(p);
}

double two_sided_normal_p(double z)
{
    return std::erfc(std::abs(z) / std::sqrt(2.0));
}

bool invert_matrix(const Matrix& input, Matrix& inverse)
{
    const std::size_t size = input.size();
    if (size == 0) {
        return false;
    }
    Matrix augmented(size, std::vector<double>(size * 2, 0.0));
    for (std::size_t row = 0; row < size; ++row) {
        if (input[row].size() != size) {
            return false;
        }
        for (std::size_t column = 0; column < size; ++column) {
            augmented[row][column] = input[row][column];
        }
        augmented[row][size + row] = 1.0;
    }
    for (std::size_t column = 0; column < size; ++column) {
        std::size_t pivot = column;
        for (std::size_t row = column + 1; row < size; ++row) {
            if (std::abs(augmented[row][column])
                > std::abs(augmented[pivot][column])) {
                pivot = row;
            }
        }
        if (!std::isfinite(augmented[pivot][column])
            || std::abs(augmented[pivot][column]) <= 1.0e-12) {
            return false;
        }
        std::swap(augmented[pivot], augmented[column]);
        const double divisor = augmented[column][column];
        for (double& value : augmented[column]) {
            value /= divisor;
        }
        for (std::size_t row = 0; row < size; ++row) {
            if (row == column) {
                continue;
            }
            const double factor = augmented[row][column];
            for (std::size_t value = 0; value < size * 2; ++value) {
                augmented[row][value] -= factor * augmented[column][value];
            }
        }
    }
    inverse.assign(size, std::vector<double>(size, 0.0));
    for (std::size_t row = 0; row < size; ++row) {
        for (std::size_t column = 0; column < size; ++column) {
            inverse[row][column] = augmented[row][size + column];
        }
    }
    return true;
}

LifeDataRegressionCoefficient make_coefficient(
    const std::string& term,
    double estimate,
    double standard_error,
    double confidence_level)
{
    LifeDataRegressionCoefficient coefficient;
    coefficient.term = term;
    coefficient.estimate = estimate;
    coefficient.standard_error = standard_error;
    if (standard_error > 0.0) {
        coefficient.z_statistic = estimate / standard_error;
        coefficient.p_value = two_sided_normal_p(coefficient.z_statistic);
    }
    const double z_crit = normal_quantile(0.5 + confidence_level / 2.0);
    coefficient.confidence_lower = estimate - z_crit * standard_error;
    coefficient.confidence_upper = estimate + z_crit * standard_error;
    return coefficient;
}

std::vector<double> mean_covariate_profile(
    const std::vector<std::vector<double>>& covariates,
    std::size_t covariate_count)
{
    std::vector<double> profile(covariate_count, 0.0);
    if (covariates.empty()) {
        return profile;
    }
    for (const auto& row : covariates) {
        for (std::size_t k = 0; k < covariate_count; ++k) {
            profile[k] += row[k];
        }
    }
    for (double& value : profile) {
        value /= static_cast<double>(covariates.size());
    }
    return profile;
}

double linear_predictor(
    const std::vector<double>& betas,
    const std::vector<double>& covariate_row)
{
    double eta = betas[0];
    for (std::size_t k = 0; k < covariate_row.size(); ++k) {
        eta += betas[k + 1] * covariate_row[k];
    }
    return eta;
}

bool align_regression_data(
    const std::vector<double>& times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates,
    LifeDataRegressionResult& result,
    AlignedRegressionData& aligned)
{
    const std::size_t covariate_count =
        covariates.empty() ? 0 : covariates.front().size();
    result.covariate_count = covariate_count;
    if (times.size() < 4 || times.size() != events.size()
        || times.size() != covariates.size() || covariate_count > kMaxCovariates) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "life_reg_invalid",
            "寿命回归需要 ≥4 行、1～3 协变量且列对齐。"});
        return false;
    }

    for (std::size_t i = 0; i < times.size(); ++i) {
        if (!(times[i] > 0.0) || covariates[i].size() != covariate_count) {
            continue;
        }
        bool finite = true;
        for (double value : covariates[i]) {
            if (!std::isfinite(value)) {
                finite = false;
                break;
            }
        }
        if (!finite) {
            continue;
        }
        aligned.times.push_back(times[i]);
        aligned.log_times.push_back(std::log(times[i]));
        aligned.events.push_back(events[i]);
        aligned.covariates.push_back(covariates[i]);
        if (events[i]) {
            ++result.failure_count;
        } else {
            ++result.censored_count;
        }
    }
    aligned.covariate_count = covariate_count;
    result.observation_count = aligned.times.size();
    if (result.observation_count < 4 || result.failure_count < 2) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "life_reg_insufficient",
            "有效失败观测不足。"});
        return false;
    }
    return true;
}

void append_percentiles(
    LifeDataRegressionResult& result,
    const LifeDataRegressionOptions& options,
    const std::function<double(double)>& percentile_life_at_profile)
{
    for (const double percentile : options.percentile_levels) {
        LifeDataRegressionPercentile row;
        row.percentile = percentile;
        row.life = percentile_life_at_profile(percentile);
        row.covariate_profile = "mean covariates";
        result.percentiles.push_back(row);
    }
}

double weibull_regression_log_likelihood(
    const std::vector<double>& betas,
    double log_shape,
    const std::vector<double>& log_times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates)
{
    const double shape = std::exp(log_shape);
    if (!(shape > 0.0)) {
        return -std::numeric_limits<double>::infinity();
    }
    double ll = 0.0;
    for (std::size_t i = 0; i < log_times.size(); ++i) {
        const double eta = linear_predictor(betas, covariates[i]);
        const double scale = std::exp(eta);
        if (!(scale > 0.0)) {
            return -std::numeric_limits<double>::infinity();
        }
        const double z = std::pow(std::exp(log_times[i]) / scale, shape);
        if (events[i]) {
            ll += std::log(shape / scale)
                + (shape - 1.0) * (log_times[i] - eta)
                - z;
        } else {
            ll -= z;
        }
    }
    return ll;
}

double lognormal_regression_log_likelihood(
    const std::vector<double>& betas,
    double log_sigma,
    const std::vector<double>& log_times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates)
{
    const double sigma = std::exp(log_sigma);
    if (!(sigma > 0.0)) {
        return -std::numeric_limits<double>::infinity();
    }
    double ll = 0.0;
    for (std::size_t i = 0; i < log_times.size(); ++i) {
        const double eta = linear_predictor(betas, covariates[i]);
        const double z = (log_times[i] - eta) / sigma;
        if (events[i]) {
            ll -= log_times[i] + log_sigma + 0.5 * std::log(2.0 * kPi)
                + 0.5 * z * z;
        } else {
            ll += std::log(std::max(1.0 - normal_cdf(z), 1.0e-15));
        }
    }
    return ll;
}

double exponential_regression_log_likelihood(
    const std::vector<double>& betas,
    const std::vector<double>& times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates)
{
    double ll = 0.0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        const double eta = linear_predictor(betas, covariates[i]);
        const double rate = std::exp(eta);
        if (!(rate > 0.0)) {
            return -std::numeric_limits<double>::infinity();
        }
        if (events[i]) {
            ll += eta - rate * times[i];
        } else {
            ll -= rate * times[i];
        }
    }
    return ll;
}

}  // namespace

LifeDataRegressionResult fit_life_data_regression_weibull(
    const std::vector<double>& times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates,
    const std::vector<std::string>& covariate_labels,
    const std::vector<std::size_t>& source_rows,
    const LifeDataRegressionOptions& options)
{
    (void)source_rows;
    LifeDataRegressionResult result;
    result.distribution = "weibull";
    result.algorithm_id = "life_data_regression_weibull_mle";

    AlignedRegressionData aligned;
    if (!align_regression_data(times, events, covariates, result, aligned)) {
        return result;
    }
    const std::size_t p = aligned.covariate_count;

    const std::size_t param_count = p + 2;
    std::vector<double> betas(param_count - 1, 0.0);
    double log_shape = 0.0;
    betas[0] = std::accumulate(
        aligned.log_times.cbegin(), aligned.log_times.cend(), 0.0)
        / static_cast<double>(aligned.log_times.size());

    Matrix nr_cov;
    bool have_nr_cov = false;
    for (int iteration = 0; iteration < 40; ++iteration) {
        Matrix information(param_count, std::vector<double>(param_count, 0.0));
        std::vector<double> gradient(param_count, 0.0);
        const double shape = std::exp(log_shape);
        for (std::size_t i = 0; i < aligned.log_times.size(); ++i) {
            const double eta = linear_predictor(betas, aligned.covariates[i]);
            const double scale = std::exp(eta);
            const double z = std::pow(std::exp(aligned.log_times[i]) / scale, shape);
            const double delta = aligned.events[i] ? 1.0 : 0.0;
            const double g_eta = shape * (z - delta);
            gradient[0] += g_eta;
            for (std::size_t k = 0; k < p; ++k) {
                gradient[k + 1] += aligned.covariates[i][k] * g_eta;
            }
            const double d = aligned.log_times[i] - eta;
            // Score for log(shape): event {1 + k*d*(1-z)}, right-censored
            // observation {-k*d*z}.  The former expression multiplied both
            // terms by (1+k*d), which is not the derivative of the Weibull
            // log-likelihood.
            gradient[p + 1] += delta * (1.0 + shape * d * (1.0 - z))
                - (1.0 - delta) * shape * d * z;
            const double u = shape * d;
            const double w_ee = shape * shape * z;
            const double w_es = -(shape * (z - delta) + shape * u * z);
            information[0][0] += w_ee;
            for (std::size_t k = 0; k < p; ++k) {
                information[0][k + 1] += w_ee * aligned.covariates[i][k];
                information[k + 1][0] = information[0][k + 1];
                for (std::size_t l = k; l < p; ++l) {
                    information[k + 1][l + 1] += w_ee
                        * aligned.covariates[i][k] * aligned.covariates[i][l];
                    information[l + 1][k + 1] = information[k + 1][l + 1];
                }
            }
            information[0][p + 1] += w_es;
            information[p + 1][0] = information[0][p + 1];
            for (std::size_t k = 0; k < p; ++k) {
                information[k + 1][p + 1] += w_es * aligned.covariates[i][k];
                information[p + 1][k + 1] = information[k + 1][p + 1];
            }
            information[p + 1][p + 1] += u * u * z + u * (z - delta);
        }
        Matrix inverse;
        if (!invert_matrix(information, inverse)) {
            break;
        }
        nr_cov = inverse;
        have_nr_cov = true;
        std::vector<double> step(param_count, 0.0);
        for (std::size_t row = 0; row < param_count; ++row) {
            for (std::size_t column = 0; column < param_count; ++column) {
                step[row] += inverse[row][column] * gradient[column];
            }
        }
        betas[0] += step[0];
        for (std::size_t k = 0; k < p; ++k) {
            betas[k + 1] += step[k + 1];
        }
        log_shape += step[p + 1];
        if (std::sqrt(std::inner_product(step.cbegin(), step.cend(), step.cbegin(), 0.0))
            < 1.0e-6) {
            result.converged = true;
            break;
        }
    }

    result.shape = std::exp(log_shape);
    result.log_likelihood = weibull_regression_log_likelihood(
        betas, log_shape, aligned.log_times, aligned.events, aligned.covariates);

    Matrix cov;
    // The Newton information matrix is already the covariance estimate used
    // by the optimizer.  Do not replace it with a numerical Hessian of the
    // scalar log-likelihood: that loses the gradient dimension and produced
    // a repeated/rank-one matrix in the previous implementation.
    const bool have_cov = have_nr_cov && (cov = nr_cov, true);
    if (have_cov) {
        result.coefficients.push_back(make_coefficient(
            "Intercept", betas[0], std::sqrt(std::max(0.0, cov[0][0])),
            options.confidence_level));
        for (std::size_t k = 0; k < p; ++k) {
            const std::string label = k < covariate_labels.size()
                ? covariate_labels[k] : ("X" + std::to_string(k + 1));
            result.coefficients.push_back(make_coefficient(
                label, betas[k + 1], std::sqrt(std::max(0.0, cov[k + 1][k + 1])),
                options.confidence_level));
        }
        result.coefficients.push_back(make_coefficient(
            "Log(Shape)", log_shape, std::sqrt(std::max(0.0, cov[p + 1][p + 1])),
            options.confidence_level));
    }

    const auto profile = mean_covariate_profile(aligned.covariates, p);
    const double eta = linear_predictor(betas, profile);
    const double scale = std::exp(eta);
    append_percentiles(result, options, [&](double percentile) {
        return percentile_life_weibull(result.shape, scale, percentile);
    });

    if (!result.converged) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "life_reg_not_converged",
            "Weibull MLE Newton-Raphson 未完全收敛。"});
    }
    return result;
}

LifeDataRegressionResult fit_life_data_regression_lognormal(
    const std::vector<double>& times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates,
    const std::vector<std::string>& covariate_labels,
    const std::vector<std::size_t>& source_rows,
    const LifeDataRegressionOptions& options)
{
    (void)source_rows;
    LifeDataRegressionResult result;
    result.distribution = "lognormal";
    result.algorithm_id = "life_data_regression_lognormal_mle";

    AlignedRegressionData aligned;
    if (!align_regression_data(times, events, covariates, result, aligned)) {
        return result;
    }
    const std::size_t p = aligned.covariate_count;

    const std::size_t param_count = p + 2;
    std::vector<double> betas(p + 1, 0.0);
    const double mean_log_time = std::accumulate(
        aligned.log_times.cbegin(), aligned.log_times.cend(), 0.0)
        / static_cast<double>(aligned.log_times.size());
    double log_variance = 0.0;
    for (const double value : aligned.log_times) {
        const double centered = value - mean_log_time;
        log_variance += centered * centered;
    }
    const double initial_sigma = std::sqrt(log_variance
        / static_cast<double>(std::max<std::size_t>(1, aligned.log_times.size() - 1)));
    double log_sigma = std::log(std::max(initial_sigma, 1.0e-6));
    betas[0] = mean_log_time;

    Matrix nr_cov;
    bool have_nr_cov = false;
    for (int iteration = 0; iteration < 50; ++iteration) {
        Matrix information(param_count, std::vector<double>(param_count, 0.0));
        std::vector<double> gradient(param_count, 0.0);
        const double sigma = std::exp(log_sigma);
        for (std::size_t i = 0; i < aligned.log_times.size(); ++i) {
            const double eta = linear_predictor(betas, aligned.covariates[i]);
            const double z = (aligned.log_times[i] - eta) / sigma;
            double w_ee = 0.0;
            double w_es = 0.0;
            double w_ss = 0.0;
            if (aligned.events[i]) {
                gradient[0] += (aligned.log_times[i] - eta) / (sigma * sigma);
                for (std::size_t k = 0; k < p; ++k) {
                    gradient[k + 1] += aligned.covariates[i][k]
                        * (aligned.log_times[i] - eta) / (sigma * sigma);
                }
                gradient[p + 1] += -1.0 + z * z;
                w_ee = 1.0 / (sigma * sigma);
                w_es = 2.0 * z / sigma;
                w_ss = 2.0 * z * z;
            } else {
                const double cdf = normal_cdf(z);
                const double pdf = std::exp(-0.5 * z * z) / std::sqrt(2.0 * kPi);
                const double h = pdf / std::max(1.0 - cdf, 1.0e-15);
                gradient[0] += h / sigma;
                for (std::size_t k = 0; k < p; ++k) {
                    gradient[k + 1] += aligned.covariates[i][k] * h / sigma;
                }
                gradient[p + 1] += h * z;
                w_ee = h * (h - z) / (sigma * sigma);
                w_es = h * (1.0 + z * (h - z)) / sigma;
                w_ss = h * z * (1.0 + z * (h - z));
            }
            information[0][0] += w_ee;
            for (std::size_t k = 0; k < p; ++k) {
                information[0][k + 1] += w_ee * aligned.covariates[i][k];
                information[k + 1][0] = information[0][k + 1];
                for (std::size_t l = k; l < p; ++l) {
                    information[k + 1][l + 1] += w_ee
                        * aligned.covariates[i][k] * aligned.covariates[i][l];
                    information[l + 1][k + 1] = information[k + 1][l + 1];
                }
            }
            information[0][p + 1] += w_es;
            information[p + 1][0] = information[0][p + 1];
            for (std::size_t k = 0; k < p; ++k) {
                information[k + 1][p + 1] += w_es * aligned.covariates[i][k];
                information[p + 1][k + 1] = information[k + 1][p + 1];
            }
            information[p + 1][p + 1] += w_ss;
        }
        Matrix inverse;
        if (!invert_matrix(information, inverse)) {
            break;
        }
        nr_cov = inverse;
        have_nr_cov = true;
        std::vector<double> step(param_count, 0.0);
        for (std::size_t row = 0; row < param_count; ++row) {
            for (std::size_t col = 0; col < param_count; ++col) {
                step[row] += inverse[row][col] * gradient[col];
            }
        }
        betas[0] += step[0];
        for (std::size_t k = 0; k < p; ++k) {
            betas[k + 1] += step[k + 1];
        }
        log_sigma += step[p + 1];
        if (std::sqrt(std::inner_product(step.cbegin(), step.cend(), step.cbegin(), 0.0))
            < 1.0e-6) {
            result.converged = true;
            break;
        }
    }

    result.shape = std::exp(log_sigma);
    result.log_likelihood = lognormal_regression_log_likelihood(
        betas, log_sigma, aligned.log_times, aligned.events, aligned.covariates);

    Matrix cov;
    if (have_nr_cov) {
        cov = nr_cov;
    }
    if (!cov.empty()) {
        result.coefficients.push_back(make_coefficient(
            "Intercept", betas[0], std::sqrt(std::max(0.0, cov[0][0])),
            options.confidence_level));
        for (std::size_t k = 0; k < p; ++k) {
            const std::string label = k < covariate_labels.size()
                ? covariate_labels[k] : ("X" + std::to_string(k + 1));
            result.coefficients.push_back(make_coefficient(
                label, betas[k + 1], std::sqrt(std::max(0.0, cov[k + 1][k + 1])),
                options.confidence_level));
        }
        result.coefficients.push_back(make_coefficient(
            "Log(Sigma)", log_sigma, std::sqrt(std::max(0.0, cov[p + 1][p + 1])),
            options.confidence_level));
    }

    const auto profile = mean_covariate_profile(aligned.covariates, p);
    const double eta = linear_predictor(betas, profile);
    const double sigma = std::exp(log_sigma);
    append_percentiles(result, options, [&](double percentile) {
        return percentile_life_lognormal(eta, sigma, percentile);
    });

    if (!result.converged) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "life_reg_not_converged",
            "Lognormal MLE Newton-Raphson 未完全收敛。"});
    }
    return result;
}

LifeDataRegressionResult fit_life_data_regression_exponential(
    const std::vector<double>& times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates,
    const std::vector<std::string>& covariate_labels,
    const std::vector<std::size_t>& source_rows,
    const LifeDataRegressionOptions& options)
{
    (void)source_rows;
    LifeDataRegressionResult result;
    result.distribution = "exponential";
    result.algorithm_id = "life_data_regression_exponential_mle";
    result.shape = 1.0;

    AlignedRegressionData aligned;
    if (!align_regression_data(times, events, covariates, result, aligned)) {
        return result;
    }
    const std::size_t p = aligned.covariate_count;

    const std::size_t param_count = p + 1;
    std::vector<double> betas(param_count, 0.0);
    const double mean_time = std::accumulate(
        aligned.times.cbegin(), aligned.times.cend(), 0.0)
        / static_cast<double>(aligned.times.size());
    betas[0] = -std::log(mean_time);

    for (int iteration = 0; iteration < 50; ++iteration) {
        Matrix information(param_count, std::vector<double>(param_count, 0.0));
        std::vector<double> gradient(param_count, 0.0);
        for (std::size_t i = 0; i < aligned.times.size(); ++i) {
            const double eta = linear_predictor(betas, aligned.covariates[i]);
            const double rate = std::exp(eta);
            const double residual = (aligned.events[i] ? 1.0 : 0.0) - rate * aligned.times[i];
            gradient[0] += residual;
            for (std::size_t k = 0; k < p; ++k) {
                gradient[k + 1] += aligned.covariates[i][k] * residual;
            }
            const double weight = rate * aligned.times[i];
            information[0][0] += weight;
            for (std::size_t k = 0; k < p; ++k) {
                information[0][k + 1] += weight * aligned.covariates[i][k];
                information[k + 1][0] = information[0][k + 1];
                for (std::size_t l = k; l < p; ++l) {
                    information[k + 1][l + 1] += weight
                        * aligned.covariates[i][k] * aligned.covariates[i][l];
                    information[l + 1][k + 1] = information[k + 1][l + 1];
                }
            }
        }
        Matrix inverse;
        if (!invert_matrix(information, inverse)) {
            break;
        }
        std::vector<double> step(param_count, 0.0);
        for (std::size_t row = 0; row < param_count; ++row) {
            for (std::size_t col = 0; col < param_count; ++col) {
                step[row] += inverse[row][col] * gradient[col];
            }
        }
        for (std::size_t k = 0; k < param_count; ++k) {
            betas[k] += step[k];
        }
        if (std::sqrt(std::inner_product(step.cbegin(), step.cend(), step.cbegin(), 0.0))
            < 1.0e-6) {
            result.converged = true;
            break;
        }
    }

    result.log_likelihood = exponential_regression_log_likelihood(
        betas, aligned.times, aligned.events, aligned.covariates);

    Matrix information(param_count, std::vector<double>(param_count, 0.0));
    for (std::size_t i = 0; i < aligned.times.size(); ++i) {
        const double eta = linear_predictor(betas, aligned.covariates[i]);
        const double rate = std::exp(eta);
        const double weight = rate * aligned.times[i];
        information[0][0] += weight;
        for (std::size_t k = 0; k < p; ++k) {
            information[0][k + 1] += weight * aligned.covariates[i][k];
            information[k + 1][0] = information[0][k + 1];
            for (std::size_t l = k; l < p; ++l) {
                information[k + 1][l + 1] += weight
                    * aligned.covariates[i][k] * aligned.covariates[i][l];
                information[l + 1][k + 1] = information[k + 1][l + 1];
            }
        }
    }
    Matrix cov;
    if (invert_matrix(information, cov)) {
        result.coefficients.push_back(make_coefficient(
            "Intercept", betas[0], std::sqrt(std::max(0.0, cov[0][0])),
            options.confidence_level));
        for (std::size_t k = 0; k < p; ++k) {
            const std::string label = k < covariate_labels.size()
                ? covariate_labels[k] : ("X" + std::to_string(k + 1));
            result.coefficients.push_back(make_coefficient(
                label, betas[k + 1], std::sqrt(std::max(0.0, cov[k + 1][k + 1])),
                options.confidence_level));
        }
    }

    const auto profile = mean_covariate_profile(aligned.covariates, p);
    const double eta = linear_predictor(betas, profile);
    const double rate = std::exp(eta);
    append_percentiles(result, options, [&](double percentile) {
        return percentile_life_exponential(rate, percentile);
    });

    if (!result.converged) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "life_reg_not_converged",
            "Exponential MLE Newton-Raphson 未完全收敛。"});
    }
    return result;
}

LifeDataRegressionResult fit_life_data_regression(
    const std::string& distribution,
    const std::vector<double>& times,
    const std::vector<bool>& events,
    const std::vector<std::vector<double>>& covariates,
    const std::vector<std::string>& covariate_labels,
    const std::vector<std::size_t>& source_rows,
    const LifeDataRegressionOptions& options)
{
    if (distribution == "lognormal") {
        return fit_life_data_regression_lognormal(
            times, events, covariates, covariate_labels, source_rows, options);
    }
    if (distribution == "exponential") {
        return fit_life_data_regression_exponential(
            times, events, covariates, covariate_labels, source_rows, options);
    }
    return fit_life_data_regression_weibull(
        times, events, covariates, covariate_labels, source_rows, options);
}

}  // namespace datalab::domain::statistics
