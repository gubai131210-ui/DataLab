#include "domain/statistics/bootstrap_mean.h"

#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace datalab::domain::statistics {
namespace {

double leave_one_out_mean(const std::vector<double>& values, std::size_t skip_index)
{
    double sum = 0.0;
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != skip_index) {
            sum += values[index];
        }
    }
    return sum / static_cast<double>(values.size() - 1);
}

double sample_mean(const std::vector<double>& values)
{
    return std::accumulate(values.cbegin(), values.cend(), 0.0)
        / static_cast<double>(values.size());
}

double percentile(const std::vector<double>& ordered, double p)
{
    const double clamped = std::clamp(p, 0.0, 1.0);
    const double pos = clamped * static_cast<double>(ordered.size() - 1);
    const std::size_t left = static_cast<std::size_t>(std::floor(pos));
    const std::size_t right = static_cast<std::size_t>(std::ceil(pos));
    if (left == right) {
        return ordered[left];
    }
    const double weight = pos - static_cast<double>(left);
    return ordered[left] * (1.0 - weight) + ordered[right] * weight;
}

bool is_bca_method(const std::string& method)
{
    return method == "bca" || method == "BCa" || method == "BCA";
}

double jackknife_acceleration_single(const std::vector<double>& values, double mean_hat)
{
    std::vector<double> jackknife_estimates;
    jackknife_estimates.reserve(values.size());
    for (std::size_t index = 0; index < values.size(); ++index) {
        jackknife_estimates.push_back(leave_one_out_mean(values, index));
    }
    const double jackknife_mean = sample_mean(jackknife_estimates);
    double cubic_sum = 0.0;
    double square_sum = 0.0;
    for (double estimate : jackknife_estimates) {
        const double centered = jackknife_mean - estimate;
        cubic_sum += centered * centered * centered;
        square_sum += centered * centered;
    }
    if (!(square_sum > 0.0)) {
        return 0.0;
    }
    return cubic_sum / (6.0 * std::pow(square_sum, 1.5));
}

double bca_adjusted_probability(double z0, double acceleration, double z_alpha)
{
    const double numerator = z0 + z_alpha;
    const double denominator = 1.0 - acceleration * numerator;
    if (std::abs(denominator) < 1.0e-12) {
        return 0.5;
    }
    return standard_normal_cdf(z0 + numerator / denominator);
}

}  // namespace

BootstrapMeanResult bootstrap_mean_ci(
    const std::vector<double>& sample,
    const BootstrapMeanOptions& options)
{
    BootstrapMeanResult result;
    result.replicates = options.replicates;
    result.confidence_level = options.confidence_level;
    result.method = is_bca_method(options.method) ? "bca" : "percentile";

    std::vector<double> values;
    for (double value : sample) {
        if (std::isfinite(value)) {
            values.push_back(value);
        } else {
            ++result.missing_count;
        }
    }
    result.n = values.size();

    const bool use_bca = result.method == "bca";
    const std::size_t min_n = use_bca ? 5 : 2;
    if (values.size() < min_n || options.replicates < 50
        || !(options.confidence_level > 0.0 && options.confidence_level < 1.0)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "bootstrap_invalid",
            use_bca
                ? "Bootstrap 均值 BCa CI 需要 n≥5、B≥50 与有效置信水平。"
                : "Bootstrap 均值 CI 需要 n≥2、B≥50 与有效置信水平。"});
        return result;
    }
    if (options.replicates > kMaxBootstrapReplicates) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "bootstrap_resource_limit",
            "Bootstrap 重抽样次数超过安全上限 1,000,000；已拒绝执行以避免结果向量耗尽内存。"});
        return result;
    }
    if (use_bca && options.replicates < 200) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "bca_low_replicates",
            "BCa 在 B<200 时不稳定；建议增大重抽样次数。"});
    }

    result.sample_mean = sample_mean(values);

    std::mt19937 rng(options.seed);
    std::uniform_int_distribution<std::size_t> dist(0, values.size() - 1);
    result.bootstrap_means.reserve(options.replicates);
    for (std::size_t replicate = 0; replicate < options.replicates; ++replicate) {
        double sum = 0.0;
        for (std::size_t index = 0; index < values.size(); ++index) {
            sum += values[dist(rng)];
        }
        result.bootstrap_means.push_back(sum / static_cast<double>(values.size()));
    }

    std::vector<double> ordered = result.bootstrap_means;
    std::sort(ordered.begin(), ordered.end());
    const double alpha = 1.0 - options.confidence_level;

    if (use_bca) {
        const double theta_hat = *result.sample_mean;
        std::size_t below_count = 0;
        for (double replicate_value : result.bootstrap_means) {
            if (replicate_value < theta_hat) {
                ++below_count;
            }
        }
        const double proportion = (static_cast<double>(below_count) + 0.5)
            / static_cast<double>(result.bootstrap_means.size());
        const double z0 = standard_normal_quantile(proportion);
        const double acceleration = jackknife_acceleration_single(values, theta_hat);
        result.bca_z0 = z0;
        result.bca_a = acceleration;

        const double z_lower = standard_normal_quantile(alpha / 2.0);
        const double z_upper = standard_normal_quantile(1.0 - alpha / 2.0);
        result.ci_lower = percentile(
            ordered, bca_adjusted_probability(z0, acceleration, z_lower));
        result.ci_upper = percentile(
            ordered, bca_adjusted_probability(z0, acceleration, z_upper));
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::info, "bootstrap_method",
            "BCa bootstrap CI（Efron bias-correction + jackknife acceleration）。"});
    } else {
        result.ci_lower = percentile(ordered, alpha / 2.0);
        result.ci_upper = percentile(ordered, 1.0 - alpha / 2.0);
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::info, "bootstrap_method",
            "百分位 bootstrap CI；非 Minitab golden。"});
    }
    return result;
}

}  // namespace datalab::domain::statistics
