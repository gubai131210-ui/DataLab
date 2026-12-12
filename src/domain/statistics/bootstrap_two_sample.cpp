#include "domain/statistics/bootstrap_two_sample.h"

#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace datalab::domain::statistics {
namespace {

std::vector<double> finite_values(const std::vector<double>& sample, std::size_t& missing_count)
{
    std::vector<double> values;
    for (double value : sample) {
        if (std::isfinite(value)) {
            values.push_back(value);
        } else {
            ++missing_count;
        }
    }
    return values;
}

double sample_mean(const std::vector<double>& values)
{
    return std::accumulate(values.cbegin(), values.cend(), 0.0)
        / static_cast<double>(values.size());
}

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

double jackknife_acceleration(
    const std::vector<double>& first,
    const std::vector<double>& second,
    double mean_first,
    double mean_second)
{
    // Stratified two-sample empirical influence acceleration (Davison & Hinkley 1997):
    // U_{1i} = (n1 - 1) * (theta_bar_1 - theta_{1(-i)}),
    // U_{2j} = (n2 - 1) * (theta_bar_2 - theta_{2(-j)}),
    // a = (sum U1^3 / n1^3 + sum U2^3 / n2^3)
    //     / (6 * (sum U1^2 / n1^2 + sum U2^2 / n2^2)^(3/2)).
    const double n1 = static_cast<double>(first.size());
    const double n2 = static_cast<double>(second.size());
    if (first.size() < 2 || second.size() < 2) {
        return 0.0;
    }
    std::vector<double> jack1;
    jack1.reserve(first.size());
    for (std::size_t index = 0; index < first.size(); ++index) {
        jack1.push_back(leave_one_out_mean(first, index) - mean_second);
    }
    std::vector<double> jack2;
    jack2.reserve(second.size());
    for (std::size_t index = 0; index < second.size(); ++index) {
        jack2.push_back(mean_first - leave_one_out_mean(second, index));
    }
    const double jack1_mean = sample_mean(jack1);
    const double jack2_mean = sample_mean(jack2);

    double u1_sq = 0.0;
    double u1_cu = 0.0;
    for (double est : jack1) {
        const double u = (n1 - 1.0) * (jack1_mean - est);
        u1_sq += u * u;
        u1_cu += u * u * u;
    }
    double u2_sq = 0.0;
    double u2_cu = 0.0;
    for (double est : jack2) {
        const double u = (n2 - 1.0) * (jack2_mean - est);
        u2_sq += u * u;
        u2_cu += u * u * u;
    }
    const double denom_base = u1_sq / (n1 * n1) + u2_sq / (n2 * n2);
    if (!(denom_base > 0.0)) {
        return 0.0;
    }
    const double numerator = u1_cu / (n1 * n1 * n1) + u2_cu / (n2 * n2 * n2);
    return numerator / (6.0 * std::pow(denom_base, 1.5));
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

BootstrapTwoSampleResult bootstrap_two_sample_mean_difference_ci(
    const std::vector<double>& first_sample,
    const std::vector<double>& second_sample,
    const BootstrapTwoSampleOptions& options)
{
    BootstrapTwoSampleResult result;
    result.replicates = options.replicates;
    result.confidence_level = options.confidence_level;
    result.method = is_bca_method(options.method) ? "bca" : "percentile";

    std::size_t missing_first = 0;
    std::size_t missing_second = 0;
    const std::vector<double> first = finite_values(first_sample, missing_first);
    const std::vector<double> second = finite_values(second_sample, missing_second);
    result.n_first = first.size();
    result.n_second = second.size();
    result.missing_count = missing_first + missing_second;

    const bool use_bca = result.method == "bca";
    const std::size_t min_n = use_bca ? 5 : 2;
    if (first.size() < min_n || second.size() < min_n || options.replicates < 50
        || !(options.confidence_level > 0.0 && options.confidence_level < 1.0)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "bootstrap_invalid",
            use_bca
                ? "Bootstrap 双样本 BCa CI 需要两组 n≥5、B≥50 与有效置信水平。"
                : "Bootstrap 双样本均值差 CI 需要两组 n≥2、B≥50 与有效置信水平。"});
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

    result.mean_first = sample_mean(first);
    result.mean_second = sample_mean(second);
    result.mean_difference = *result.mean_first - *result.mean_second;

    std::mt19937 rng(options.seed);
    std::uniform_int_distribution<std::size_t> first_dist(0, first.size() - 1);
    std::uniform_int_distribution<std::size_t> second_dist(0, second.size() - 1);
    result.bootstrap_differences.reserve(options.replicates);
    for (std::size_t replicate = 0; replicate < options.replicates; ++replicate) {
        double first_sum = 0.0;
        for (std::size_t index = 0; index < first.size(); ++index) {
            first_sum += first[first_dist(rng)];
        }
        double second_sum = 0.0;
        for (std::size_t index = 0; index < second.size(); ++index) {
            second_sum += second[second_dist(rng)];
        }
        result.bootstrap_differences.push_back(
            first_sum / static_cast<double>(first.size())
            - second_sum / static_cast<double>(second.size()));
    }

    std::vector<double> ordered = result.bootstrap_differences;
    std::sort(ordered.begin(), ordered.end());
    const double alpha = 1.0 - options.confidence_level;

    if (use_bca) {
        const double theta_hat = *result.mean_difference;
        std::size_t below_count = 0;
        for (double replicate_value : result.bootstrap_differences) {
            if (replicate_value < theta_hat) {
                ++below_count;
            }
        }
        const double proportion = (static_cast<double>(below_count) + 0.5)
            / static_cast<double>(result.bootstrap_differences.size());
        const double z0 = standard_normal_quantile(proportion);
        const double acceleration = jackknife_acceleration(
            first, second, *result.mean_first, *result.mean_second);
        result.bca_z0 = z0;
        result.bca_a = acceleration;

        const double z_lower = standard_normal_quantile(alpha / 2.0);
        const double z_upper = standard_normal_quantile(1.0 - alpha / 2.0);
        const double adjusted_lower =
            bca_adjusted_probability(z0, acceleration, z_lower);
        const double adjusted_upper =
            bca_adjusted_probability(z0, acceleration, z_upper);
        result.ci_lower = percentile(ordered, adjusted_lower);
        result.ci_upper = percentile(ordered, adjusted_upper);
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
