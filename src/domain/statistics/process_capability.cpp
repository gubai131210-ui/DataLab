#include "domain/statistics/process_capability.h"

#include "domain/statistics/special_functions.h"

#include "domain/quality_diagnostics.h"
#include "domain/statistics/control_charts.h"
#include "domain/statistics/descriptive_statistics.h"
#include "domain/statistics/hartigan_dip.h"
#include "domain/statistics/gaussian_mixture_2.h"
#include "domain/statistics/johnson_transform.h"
#include "domain/statistics/measurement_moments.h"
#include "domain/statistics/normal_distribution.h"
#include "domain/statistics/reliability.h"
#include "domain/statistics/spc_constants.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <string>

namespace datalab::domain::statistics {
namespace {

// Z.bench 按规格限外的总不良概率反算：Z.bench = Φ⁻¹(1 − P(<LSL) − P(>USL))。
// 用对称性写成 −Φ⁻¹(p)，避免 p 很小时 1 − p 丢失精度。
std::optional<double> z_bench_from_tail_probability(double total_probability)
{
    if (!std::isfinite(total_probability) || total_probability >= 1.0) {
        return std::nullopt;
    }
    return -standard_normal_quantile(std::max(total_probability, 1.0e-300));
}

// Standard normal score z with P(Z < z) = lower_tail, taken from whichever tail is
// smaller so a far-out specification limit keeps its precision. Returns nullopt when
// the smaller tail is exactly 0: the score is infinite and must be shown as missing
// rather than replaced by an arbitrary floor.
std::optional<double> z_from_tail_probabilities(double lower_tail, double upper_tail)
{
    if (!std::isfinite(lower_tail) || !std::isfinite(upper_tail)) {
        return std::nullopt;
    }
    const double smaller_tail = std::min(lower_tail, upper_tail);
    if (!(smaller_tail > 0.0)) {
        return std::nullopt;
    }
    const double magnitude = -standard_normal_quantile(smaller_tail);
    return lower_tail <= upper_tail ? -magnitude : magnitude;
}

// Keep the smaller tail in log units for the benchmark inversion. Direct
// probabilities lose the upper tail near 1 and underflow around 38 sigma.
double log_normal_tail(double z)
{
    if (z < 26.0) {
        return std::log(standard_normal_cdf(-z));
    }
    const double t = 1.0 / (z * z);
    const double correction = t * (-1.0 + t * (3.0 + t * (-15.0 + t * (105.0
        + t * (-945.0 + t * 10395.0)))));
    return -0.5 * z * z - std::log(z) - 0.91893853320467274 + std::log1p(correction);
}

double tail_ppm(double z)
{
    return z < 26.0 ? 1.0e6 * standard_normal_cdf(-z)
                    : std::exp(log_normal_tail(z) + std::log(1.0e6));
}

double score_from_log_tail(double log_p)
{
    double low = 0.0;
    double high = std::sqrt(-log_p) * std::sqrt(2.0) + 1.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = (low + high) * 0.5;
        if (log_normal_tail(mid) > log_p) {
            low = mid;
        } else {
            high = mid;
        }
    }
    return (low + high) * 0.5;
}

std::optional<double> finite_index(double value)
{
    return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
}

std::optional<double> normal_benchmark(
    const std::optional<double>& lower_z, const std::optional<double>& upper_z)
{
    if (!lower_z || !upper_z) {
        return lower_z ? lower_z : upper_z;
    }
    const double a = std::min(*lower_z, *upper_z);
    const double b = std::max(*lower_z, *upper_z);
    if (!std::isfinite(a) || !std::isfinite(b)) {
        return std::nullopt;
    }
    if (a > 1.0e8) {
        // At this scale the two-tail adjustment is below one ULP.
        return a;
    }
    const double la = log_normal_tail(std::abs(a));
    const double lb = log_normal_tail(b);
    double log_p = 0.0;
    bool negative = false;
    if (a < 0.0) {
        // Mean outside the specification interval. In-spec probability
        // is the difference of two upper tails on the same side.
        negative = true;
        log_p = la + std::log(-std::expm1(lb - la));
    } else {
        log_p = la + std::log1p(std::exp(lb - la));
        if (log_p > std::log(0.5)) {
            negative = true;
            log_p = std::log(0.5 * (std::erf(a / std::sqrt(2.0))
                                     + std::erf(b / std::sqrt(2.0))));
        }
    }
    if (!std::isfinite(log_p)) {
        return std::nullopt;
    }
    const double magnitude = score_from_log_tail(log_p);
    return negative ? -magnitude : magnitude;
}

double distance_in_sigmas(double high, double low, double sigma, double factor = 1.0)
{
    const double distance = high - low;
    const double z = distance / sigma;
    if (std::isfinite(z)) {
        return z / factor;
    }
    // The width or its z-score can overflow even if the final index fits.
    return std::isfinite(distance) ? (distance / factor) / sigma
                                   : (high / factor) / sigma - (low / factor) / sigma;
}

struct NormalSample {
    const std::vector<double>& values;
    detail::CenteredScale center;

    explicit NormalSample(const std::vector<double>& data)
        : values(data), center(detail::measurement_center(data))
    {
    }

    double sigma() const
    {
        return values.size() > 1 ? detail::sample_sigma(values, center) : 0.0;
    }
};

std::optional<double> target_index(
    const SpecificationLimits& limits, double mean, double sigma, const NormalSample* sample)
{
    if (!limits.target) {
        return std::nullopt;
    }
    const double target = *limits.target;
    // Raw samples use RMS about the target, with divisor N. Summary input
    // has no N and uses the supplied population-scale standard deviation.
    double rms = 0.0;
    if (sample) {
        detail::ScaledSquares squares;
        for (double value : sample->values) {
            squares.add(static_cast<long double>(value) - target);
        }
        rms = squares.root_mean(sample->values.size());
    } else {
        rms = std::hypot(sigma, mean - target);
    }
    if (!(rms > 0.0) || !std::isfinite(rms)) {
        return std::nullopt;
    }
    const double left = limits.lower ? distance_in_sigmas(target, *limits.lower, rms, 3.0)
                                     : std::numeric_limits<double>::infinity();
    const double right = limits.upper ? distance_in_sigmas(*limits.upper, target, rms, 3.0)
                                      : std::numeric_limits<double>::infinity();
    return finite_index(std::min(left, right));
}

struct NormalPerformance {
    std::optional<double> spread;
    std::optional<double> lower;
    std::optional<double> upper;
    std::optional<double> nearest;
    std::optional<double> lower_z;
    std::optional<double> upper_z;
    std::optional<double> below;
    std::optional<double> above;
    double total = 0.0;
};

NormalPerformance normal_performance(
    const SpecificationLimits& limits, double mean, double sigma, const NormalSample* sample)
{
    NormalPerformance r;
    const auto z = [&](double limit) {
        // Preserve fractions of an ULP in the sample mean, e.g. measurements
        // close to 2^53. A very remote limit can exceed the sample scale.
        if (sample) {
            const auto& center = sample->center;
            const long double delta = std::ldexp(center.deviation(limit), center.exponent());
            if (std::isfinite(delta)) {
                return static_cast<double>(delta / sigma);
            }
        }
        return distance_in_sigmas(limit, mean, sigma);
    };
    if (limits.lower && limits.upper) {
        r.spread = finite_index(distance_in_sigmas(*limits.upper, *limits.lower, sigma, 6.0));
    }
    if (limits.lower) {
        r.lower_z = -z(*limits.lower);
        r.lower = std::isfinite(*r.lower_z) ? *r.lower_z / 3.0
                                            : distance_in_sigmas(mean, *limits.lower, sigma, 3.0);
        r.below = tail_ppm(*r.lower_z);
    }
    if (limits.upper) {
        r.upper_z = z(*limits.upper);
        r.upper = std::isfinite(*r.upper_z) ? *r.upper_z / 3.0
                                            : distance_in_sigmas(*limits.upper, mean, sigma, 3.0);
        r.above = tail_ppm(*r.upper_z);
    }
    if (r.lower && r.upper) {
        r.nearest = finite_index(std::min(*r.lower, *r.upper));
    } else {
        r.nearest = finite_index(r.lower ? *r.lower : *r.upper);
    }
    if (r.lower_z && !std::isfinite(*r.lower_z)) {
        r.lower = finite_index(*r.lower);
        r.lower_z.reset();
    }
    if (r.upper_z && !std::isfinite(*r.upper_z)) {
        r.upper = finite_index(*r.upper);
        r.upper_z.reset();
    }
    r.total = r.below.value_or(0.0) + r.above.value_or(0.0);
    return r;
}

bool finite_limit(const std::optional<double>& value)
{
    return value.has_value() && std::isfinite(*value);
}

void add_info(
    std::vector<DiagnosticMessage>& diagnostics,
    const std::string& code,
    const std::string& message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::info, code, message});
}

void fill_observed_ppm(
    ProcessCapabilityResult& result,
    const std::vector<double>& valid,
    const SpecificationLimits& specifications)
{
    if (valid.empty()) {
        return;
    }
    std::size_t below = 0;
    std::size_t above = 0;
    for (const double value : valid) {
        if (specifications.lower.has_value() && std::isfinite(*specifications.lower)
            && value < *specifications.lower) {
            ++below;
        }
        if (specifications.upper.has_value() && std::isfinite(*specifications.upper)
            && value > *specifications.upper) {
            ++above;
        }
    }
    const double n = static_cast<double>(valid.size());
    result.observed_ppm_below = 1.0e6 * static_cast<double>(below) / n;
    result.observed_ppm_above = 1.0e6 * static_cast<double>(above) / n;
    result.observed_ppm_total = *result.observed_ppm_below + *result.observed_ppm_above;
}

bool validate_specifications(ProcessCapabilityResult& result, const SpecificationLimits& specifications)
{
    if (!specifications.lower.has_value() && !specifications.upper.has_value()) {
        add_error(result.diagnostics, "missing_specifications", "LSL or USL is required.");
        result.evidence.not_computed_reason = "missing_specifications";
        return false;
    }
    if (specifications.lower.has_value() && !std::isfinite(*specifications.lower)) {
        add_error(result.diagnostics, "invalid_specification", "LSL 必须为有限数。");
        result.evidence.not_computed_reason = "invalid_specification";
        return false;
    }
    if (specifications.upper.has_value() && !std::isfinite(*specifications.upper)) {
        add_error(result.diagnostics, "invalid_specification", "USL 必须为有限数。");
        result.evidence.not_computed_reason = "invalid_specification";
        return false;
    }
    if (specifications.target.has_value() && !std::isfinite(*specifications.target)) {
        add_error(result.diagnostics, "invalid_target", "Target 必须为有限数，不能静默跳过。");
        result.evidence.not_computed_reason = "invalid_target";
        return false;
    }
    if (finite_limit(specifications.lower) && finite_limit(specifications.upper)
        && *specifications.lower >= *specifications.upper) {
        add_error(result.diagnostics, "invalid_specification", "LSL must be less than USL.");
        result.evidence.not_computed_reason = "invalid_specification";
        return false;
    }
    return true;
}

ProcessCapabilityResult normal_capability(
    double mean,
    double within_standard_deviation,
    double overall_standard_deviation,
    const SpecificationLimits& specifications,
    const NormalSample* sample)
{
    ProcessCapabilityResult result;
    result.mean = mean;
    result.within_standard_deviation = within_standard_deviation;
    result.overall_standard_deviation = overall_standard_deviation;
    result.evidence.method_version = "2";
    result.evidence.assumption_status = "not_verified";
    result.evidence.parameter_source = "estimated";
    result.within_sigma_method = "user_or_estimated_within";
    add_warning(result.diagnostics, "assumption_not_verified",
                "能力指标未验证过程稳定性和正态性；数值仅供调查，不能单独作为过程合格结论。");

    if (!validate_specifications(result, specifications)) {
        return result;
    }
    if (!std::isfinite(mean)) {
        add_error(result.diagnostics, "non_finite_input", "过程均值必须为有限数。");
        result.evidence.not_computed_reason = "non_finite_input";
        return result;
    }

    const bool has_both = finite_limit(specifications.lower) && finite_limit(specifications.upper);
    result.specification_mode = has_both
        ? "bilateral"
        : (specifications.lower.has_value() ? "lower_only" : "upper_only");

    if (within_standard_deviation > 0.0 && std::isfinite(within_standard_deviation)) {
        const auto within = normal_performance(
            specifications, mean, within_standard_deviation, sample);
        result.cp = within.spread;
        result.cpl = within.lower;
        result.cpu = within.upper;
        result.cpk = within.nearest;
        result.expected_ppm_within_below = within.below;
        result.expected_ppm_within_above = within.above;
        result.expected_ppm_within_total = within.total;
    } else {
        add_error(result.diagnostics, "invalid_within_sigma", "Within sigma must be positive.");
        result.evidence.not_computed_reason = "invalid_within_sigma";
    }

    if (overall_standard_deviation > 0.0 && std::isfinite(overall_standard_deviation)) {
        const auto overall = normal_performance(
            specifications, mean, overall_standard_deviation, sample);
        result.pp = overall.spread;
        result.ppl = overall.lower;
        result.ppu = overall.upper;
        result.ppk = overall.nearest;
        result.z_lsl = overall.lower_z;
        result.z_usl = overall.upper_z;
        if (overall.lower_z.has_value() == specifications.lower.has_value()
            && overall.upper_z.has_value() == specifications.upper.has_value()) {
            result.z_bench = normal_benchmark(overall.lower_z, overall.upper_z);
        }
        result.cpm = target_index(specifications, mean, overall_standard_deviation, sample);
        result.expected_ppm_overall_below = overall.below;
        result.expected_ppm_overall_above = overall.above;
        result.expected_ppm_overall_total = overall.total;
    } else {
        add_error(result.diagnostics, "invalid_overall_sigma", "Overall sigma must be positive.");
        if (result.evidence.not_computed_reason.empty()) {
            result.evidence.not_computed_reason = "invalid_overall_sigma";
        }
    }

    return result;
}

}  // namespace

ProcessCapabilityResult ProcessCapability::calculate(
    double mean,
    double within_standard_deviation,
    double overall_standard_deviation,
    const SpecificationLimits& specifications)
{
    return normal_capability(mean, within_standard_deviation, overall_standard_deviation,
                             specifications, nullptr);
}

ProcessCapabilityResult ProcessCapability::calculate(
    const std::vector<double>& observations,
    double within_standard_deviation,
    const SpecificationLimits& specifications)
{
    std::vector<double> valid;
    valid.reserve(observations.size());
    std::size_t missing = 0;
    for (const double value : observations) {
        if (std::isfinite(value)) {
            valid.push_back(value);
        } else {
            ++missing;
        }
    }
    if (valid.empty()) {
        ProcessCapabilityResult result;
        result.evidence.method_version = "2";
        result.evidence.missing_count = missing;
        result.evidence.not_computed_reason = "empty_data";
        add_error(result.diagnostics, "empty_data", "Capability analysis requires numeric observations.");
        return result;
    }
    const NormalSample sample(valid);
    ProcessCapabilityResult result = normal_capability(
        sample.center.mean(), within_standard_deviation, sample.sigma(), specifications, &sample);
    result.sample_size = valid.size();
    result.evidence.valid_count = valid.size();
    result.evidence.missing_count = missing;
    result.overall_sigma_method = "sample_standard_deviation";

    if (result.specification_mode.empty()) {
        return result;
    }
    fill_observed_ppm(result, valid, specifications);
    result.overall_degrees_of_freedom =
        result.sample_size > 1 ? static_cast<double>(result.sample_size - 1) : 0.0;
    result.within_degrees_of_freedom = result.overall_degrees_of_freedom;
    fill_capability_index_intervals(result);
    return result;
}

namespace {

void clear_within_indices(ProcessCapabilityResult& result)
{
    result.cp.reset();
    result.cp_lower.reset();
    result.cp_upper.reset();
    result.cpl.reset();
    result.cpl_lower.reset();
    result.cpl_upper.reset();
    result.cpu.reset();
    result.cpu_lower.reset();
    result.cpu_upper.reset();
    result.cpk.reset();
    result.cpk_lower.reset();
    result.cpk_upper.reset();
    result.cpm.reset();
    result.expected_ppm_within_below.reset();
    result.expected_ppm_within_above.reset();
    result.expected_ppm_within_total.reset();
    result.within_standard_deviation = 0.0;
    result.within_sigma_method = "not_applicable";
    result.within_degrees_of_freedom = 0.0;
}

}  // namespace

ProcessCapabilityResult ProcessCapability::calculate_johnson(
    const std::vector<double>& observations,
    const SpecificationLimits& specifications,
    double p_criterion)
{
    std::vector<double> valid;
    for (const double value : observations) {
        if (std::isfinite(value)) {
            valid.push_back(value);
        }
    }
    ProcessCapabilityResult result;
    result.capability_method = "johnson";
    if (!validate_specifications(result, specifications)) {
        return result;
    }
    JohnsonTransformResult transform = fit_johnson_transform(valid, p_criterion);
    result.johnson_family = johnson_family_name(transform.parameters.family);
    result.transform_p_value = transform.found ? std::optional<double>(transform.p_value)
                                             : std::nullopt;
    result.transform_anderson_darling = transform.found
        ? std::optional<double>(transform.anderson_darling) : std::nullopt;
    result.diagnostics = transform.diagnostics;
    result.evidence.method_version = "2";
    result.evidence.assumption_status = "not_verified";
    result.evidence.valid_count = valid.size();
    result.sample_size = valid.size();
    if (!transform.found) {
        result.evidence.not_computed_reason = "johnson_transform_not_found";
        fill_observed_ppm(result, valid, specifications);
        return result;
    }

    SpecificationLimits transformed_specs;
    bool spec_outside = false;
    if (specifications.lower.has_value()) {
        const auto z = johnson_transform_value(transform.parameters, *specifications.lower);
        if (z.has_value()) {
            transformed_specs.lower = z;
        } else {
            spec_outside = true;
        }
    }
    if (specifications.upper.has_value()) {
        const auto z = johnson_transform_value(transform.parameters, *specifications.upper);
        if (z.has_value()) {
            transformed_specs.upper = z;
        } else {
            spec_outside = true;
        }
    }
    if (specifications.target.has_value()) {
        transformed_specs.target =
            johnson_transform_value(transform.parameters, *specifications.target);
    }
    if (!transformed_specs.lower.has_value() && !transformed_specs.upper.has_value()) {
        add_error(result.diagnostics, "johnson_spec_outside_support",
                  "规格限落在 Johnson 变换定义域外，无法计算 Pp/Ppk。");
        result.evidence.not_computed_reason = "johnson_spec_outside_support";
        fill_observed_ppm(result, valid, specifications);
        return result;
    }
    if (spec_outside) {
        add_warning(result.diagnostics, "johnson_spec_outside_support",
                    "至少一个规格限落在变换定义域外；越界侧的百分位回推未实现，"
                    "仅输出仍可变换规格的 overall 指数。");
    }

    const auto descriptive = DescriptiveStatistics::calculate(transform.transformed);
    if (!descriptive.has_value()
        || !descriptive->sample_standard_deviation.has_value()) {
        add_error(result.diagnostics, "johnson_transform_not_found",
                  "变换后样本标准差不可用。");
        result.evidence.not_computed_reason = "empty_data";
        return result;
    }
    result = calculate(
        descriptive->mean,
        *descriptive->sample_standard_deviation,
        *descriptive->sample_standard_deviation,
        transformed_specs);
    result.capability_method = "johnson";
    result.johnson_family = johnson_family_name(transform.parameters.family);
    result.transform_p_value = std::optional<double>(transform.p_value);
    result.transform_anderson_darling = std::optional<double>(transform.anderson_darling);
    result.diagnostics.insert(result.diagnostics.end(),
                              transform.diagnostics.cbegin(),
                              transform.diagnostics.cend());
    result.sample_size = valid.size();
    result.evidence.valid_count = valid.size();
    result.transformed_values = transform.transformed;
    clear_within_indices(result);
    add_warning(result.diagnostics, "within_not_applicable_after_johnson",
                "Johnson 变换路径只报告 overall Pp/Ppk，不报告 within Cp/Cpk。");
    fill_observed_ppm(result, valid, specifications);
    result.overall_sigma_method = "johnson_transformed_sample_sd";
    result.overall_degrees_of_freedom =
        result.sample_size > 1 ? static_cast<double>(result.sample_size - 1) : 0.0;
    fill_capability_index_intervals(result);
    return result;
}

ProcessCapabilityResult ProcessCapability::calculate_nonnormal(
    const std::vector<double>& observations,
    const SpecificationLimits& specifications,
    const std::string& distribution,
    const std::string& method)
{
    const bool use_iso = method != "z_score";
    ProcessCapabilityResult result;
    result.capability_method = "non_normal";
    result.nonnormal_distribution = distribution;
    result.nonnormal_method = use_iso ? "iso" : "z_score";
    result.evidence.method_version = "2";
    result.evidence.assumption_status = "not_verified";
    result.within_sigma_method = "not_applicable";
    result.overall_sigma_method = distribution + (use_iso ? "_iso_percentile" : "_z_score");
    std::vector<double> valid;
    for (const double value : observations) {
        if (std::isfinite(value)) {
            valid.push_back(value);
        }
    }
    result.sample_size = valid.size();
    result.evidence.valid_count = valid.size();
    if (valid.size() < 2) {
        add_error(result.diagnostics, "empty_data",
                  "非正态能力至少需要两个有限观测。");
        result.evidence.not_computed_reason = "empty_data";
        return result;
    }
    if (!validate_specifications(result, specifications)) {
        return result;
    }
    if ((distribution != "weibull" && distribution != "lognormal")
        || (method != "iso" && method != "z_score")) {
        add_error(result.diagnostics, "invalid_nonnormal_model",
                  "请选择 Weibull 或对数正态分布以及 ISO 百分位法或 Z 值法。");
        result.evidence.not_computed_reason = "invalid_nonnormal_model";
        return result;
    }
    const bool has_both = specifications.lower.has_value()
        && specifications.upper.has_value();
    result.specification_mode = has_both
        ? "bilateral"
        : (specifications.lower.has_value() ? "lower_only" : "upper_only");

    std::vector<double> positive;
    for (const double value : valid) {
        if (value > 0.0) {
            positive.push_back(value);
        }
    }
    result.sample_size = positive.size();
    result.evidence.valid_count = positive.size();
    if (positive.size() < 2) {
        add_error(result.diagnostics, "non_positive_observation",
                  "Weibull/Lognormal 非正态能力要求观测值为正数。");
        result.evidence.not_computed_reason = "non_positive_observation";
        return result;
    }
    // Weibull / 对数正态只定义在正数上：非正值不参与拟合，N 与观测 PPM 都按参与拟合的观测计。
    const std::size_t non_positive_count = valid.size() - positive.size();
    if (non_positive_count > 0) {
        add_warning(result.diagnostics, "non_positive_observations_removed",
                    "有 " + std::to_string(non_positive_count)
                        + " 个观测不是正数，无法用于 " + distribution
                        + " 分布拟合，已剔除；N 与观测 PPM 均不含这些观测。");
    }
    const std::vector<bool> events(positive.size(), true);
    const bool use_lognormal = distribution == "lognormal";
    double weibull_shape = 0.0;
    double weibull_scale = 0.0;
    double lognormal_location = 0.0;
    double lognormal_scale = 0.0;
    if (use_lognormal) {
        const LognormalResult fitted = fit_lognormal(positive, events);
        result.diagnostics.insert(result.diagnostics.end(),
                                  fitted.diagnostics.cbegin(),
                                  fitted.diagnostics.cend());
        if (!fitted.identifiable || !fitted.converged) {
            result.evidence.not_computed_reason = "distribution_not_identifiable";
            fill_observed_ppm(result, positive, specifications);
            return result;
        }
        lognormal_location = fitted.location;
        lognormal_scale = fitted.scale;
        result.fitted_shape = lognormal_scale;
        result.fitted_scale = lognormal_location;
        result.mean = std::exp(fitted.location + 0.5 * fitted.scale * fitted.scale);
        result.overall_standard_deviation =
            result.mean * std::sqrt(std::exp(fitted.scale * fitted.scale) - 1.0);
    } else {
        const WeibullResult fitted = fit_weibull(positive, events);
        result.diagnostics.insert(result.diagnostics.end(),
                                  fitted.diagnostics.cbegin(),
                                  fitted.diagnostics.cend());
        if (!fitted.identifiable || !fitted.converged) {
            result.evidence.not_computed_reason = "distribution_not_identifiable";
            fill_observed_ppm(result, positive, specifications);
            return result;
        }
        weibull_shape = fitted.shape;
        weibull_scale = fitted.scale;
        result.fitted_shape = weibull_shape;
        result.fitted_scale = weibull_scale;
        const double first_moment = std::tgamma(1.0 + 1.0 / fitted.shape);
        const double second_moment = std::tgamma(1.0 + 2.0 / fitted.shape);
        result.mean = fitted.scale * first_moment;
        result.overall_standard_deviation = fitted.scale
            * std::sqrt(std::max(0.0, second_moment - first_moment * first_moment));
    }

    // Both tails are evaluated directly and never as 1 − (other tail). For a distant
    // specification limit the complement rounds to exactly 0 or 1, and the Z values
    // would then come from whatever floor is applied afterwards instead of the fit.
    const auto lower_tail = [&](double x) -> double {
        if (!(x > 0.0)) {
            return 0.0;
        }
        if (use_lognormal) {
            return standard_normal_cdf((std::log(x) - lognormal_location) / lognormal_scale);
        }
        return -std::expm1(-std::pow(x / weibull_scale, weibull_shape));
    };
    const auto upper_tail = [&](double x) -> double {
        if (!(x > 0.0)) {
            return 1.0;
        }
        if (use_lognormal) {
            return standard_normal_upper_tail(
                (std::log(x) - lognormal_location) / lognormal_scale);
        }
        return std::exp(-std::pow(x / weibull_scale, weibull_shape));
    };

    const auto fitted_quantile = [&](double probability) -> double {
        if (use_lognormal) {
            return std::exp(
                lognormal_location + lognormal_scale * standard_normal_quantile(probability));
        }
        return weibull_scale * std::pow(-std::log1p(-probability), 1.0 / weibull_shape);
    };

    const bool has_lower =
        specifications.lower.has_value() && std::isfinite(*specifications.lower);
    const bool has_upper =
        specifications.upper.has_value() && std::isfinite(*specifications.upper);
    double probability_below = 0.0;
    double probability_above = 0.0;
    if (has_lower) {
        probability_below = lower_tail(*specifications.lower);
        // 与正态能力 Z.LSL = (μ − LSL)/σ 及 Minitab 口径一致：
        // 规格下限在过程下方时 Z.LSL = -Φ⁻¹(P(X < LSL)) = Φ⁻¹(P(X > LSL)) > 0。
        result.z_lsl = z_from_tail_probabilities(
            upper_tail(*specifications.lower), probability_below);
        result.expected_ppm_overall_below = 1.0e6 * probability_below;
    }
    if (has_upper) {
        probability_above = upper_tail(*specifications.upper);
        result.z_usl = z_from_tail_probabilities(
            lower_tail(*specifications.upper), probability_above);
        result.expected_ppm_overall_above = 1.0e6 * probability_above;
    }
    if (use_iso) {
        // ISO 22514 百分位法（Minitab 非正态能力的默认方法）：
        //   Pp  = (USL − LSL) / (X0.99865 − X0.00135)
        //   PPL = (X0.5 − LSL) / (X0.5 − X0.00135)
        //   PPU = (USL − X0.5) / (X0.99865 − X0.5)
        const double lower_quantile = fitted_quantile(0.00135);
        const double median = fitted_quantile(0.5);
        const double upper_quantile = fitted_quantile(0.99865);
        if (has_lower && median > lower_quantile) {
            result.ppl = (median - *specifications.lower) / (median - lower_quantile);
        }
        if (has_upper && upper_quantile > median) {
            result.ppu = (*specifications.upper - median) / (upper_quantile - median);
        }
        if (has_lower && has_upper && upper_quantile > lower_quantile) {
            result.pp = (*specifications.upper - *specifications.lower)
                / (upper_quantile - lower_quantile);
        }
    } else {
        if (result.z_lsl.has_value()) {
            result.ppl = (*result.z_lsl) / 3.0;
        }
        if (result.z_usl.has_value()) {
            result.ppu = *result.z_usl / 3.0;
        }
        if (result.z_lsl.has_value() && result.z_usl.has_value()) {
            result.pp = (*result.z_usl + *result.z_lsl) / 6.0;
        }
    }
    if (result.ppl.has_value() && result.ppu.has_value()) {
        result.ppk = std::min(*result.ppl, *result.ppu);
    } else {
        result.ppk = result.ppl.has_value() ? result.ppl : result.ppu;
    }
    // A total out-of-spec probability of exactly 0 means the benchmark Z is infinite;
    // it stays missing instead of being reported as the value of a numerical floor.
    const double probability_outside = probability_below + probability_above;
    if (probability_outside > 0.0) {
        result.z_bench = z_bench_from_tail_probability(probability_outside);
    }
    const bool z_not_finite = (has_lower && !result.z_lsl.has_value())
        || (has_upper && !result.z_usl.has_value())
        || !result.z_bench.has_value();
    if (z_not_finite) {
        add_info(result.diagnostics, "nonnormal_z_not_finite",
                 "有规格限落在拟合分布的取值范围之外，或对应的尾概率小到无法用数值表示；"
                 "相应的 Z 值为无穷大，按缺失显示。");
    }
    result.expected_ppm_overall_total =
        result.expected_ppm_overall_below.value_or(0.0)
        + result.expected_ppm_overall_above.value_or(0.0);
    fill_observed_ppm(result, positive, specifications);
    // 两条说明的文字都登记在报告文案目录里（英文报告靠它翻译），改文字时要同步改目录。
    if (use_iso) {
        add_info(result.diagnostics, "nonnormal_method_note",
                 "非正态能力按 ISO 百分位法计算：用拟合分布的 0.135%、50%、99.865% 分位数"
                 "代替正态分布的 ±3σ；只报告整体指数 Pp/Ppk，不报告 Cp/Cpk。");
    } else {
        add_info(result.diagnostics, "nonnormal_z_score_formula_reference",
                 "非正态能力使用拟合分布 CDF 的 Z-score 法计算 Pp/Ppk；"
                 "不报告 Cp/Cpk。数值是公式参考，不是 Minitab 导出。");
    }
    return result;
}

namespace {

// Satterthwaite degrees of freedom for the combined within/between variance.
// Both mean squares may be divided by the same scale² without changing nu.
double combined_degrees_of_freedom(
    const std::vector<std::vector<double>>& groups, const detail::GroupLocations& locations)
{
    const auto& offsets = locations.offsets;
    if (offsets.size() < 2) {
        return 0.0;
    }
    double scale = 0.0;
    std::vector<double> deviations;
    deviations.reserve(offsets.size());
    for (const auto& group : groups) {
        if (group.empty()) {
            continue;
        }
        const double sd = group.size() > 1 ? detail::subgroup_sigma(group) : 0.0;
        scale = std::max({scale, std::abs(offsets[deviations.size()]), sd});
        deviations.push_back(sd);
    }
    if (!(scale > 0.0) || !std::isfinite(scale)) {
        return 0.0;
    }
    double total = 0.0;
    double sum_n2 = 0.0;
    detail::CompensatedSum weighted;
    detail::CompensatedSum errors;
    std::size_t i = 0;
    for (const auto& group : groups) {
        if (!group.empty()) {
            const double n = static_cast<double>(group.size());
            total += n;
            sum_n2 += n * n;
            weighted.add(n * (offsets[i] / scale));
            const double sd = deviations[i++] / scale;
            errors.add((n - 1.0) * sd * sd);
        }
    }
    const double df_between = static_cast<double>(offsets.size() - 1);
    const double df_error = total - static_cast<double>(offsets.size());
    if (!(df_error > 0.0)) {
        return 0.0;
    }
    const long double grand = weighted.value() / total;
    detail::CompensatedSum between;
    i = 0;
    for (const auto& group : groups) {
        if (!group.empty()) {
            const long double d = offsets[i++] / scale - grand;
            between.add(group.size() * d * d);
        }
    }
    const double m = (total - sum_n2 / total) / df_between;
    const long double a = between.value() / df_between;
    const long double b = (m - 1.0) * errors.value() / df_error;
    const long double denominator = a * a / df_between + b * b / df_error;
    return denominator > 0.0L ? static_cast<double>((a + b) * (a + b) / denominator) : 0.0;
}

}  // namespace

double between_within_degrees_of_freedom(const std::vector<std::vector<double>>& subgroups)
{
    return combined_degrees_of_freedom(subgroups, detail::group_locations(subgroups));
}

ProcessCapabilityResult ProcessCapability::calculate_between_within(
    const std::vector<double>& observations,
    const std::vector<std::vector<double>>& subgroups,
    const SpecificationLimits& specifications)
{
    ProcessCapabilityResult failure;
    failure.evidence.method_version = "2";
    if (subgroups.size() < 2) {
        add_error(failure.diagnostics, "insufficient_subgroups",
                  "组间/组内能力至少需要两个子组。");
        failure.evidence.not_computed_reason = "insufficient_subgroups";
        return failure;
    }
    const std::size_t subgroup_size = subgroups.front().size();
    if (subgroup_size < 2) {
        add_error(failure.diagnostics, "invalid_subgroup_size",
                  "各子组必须至少包含两个观测。");
        failure.evidence.not_computed_reason = "invalid_subgroup_size";
        return failure;
    }
    for (const auto& subgroup : subgroups) {
        if (subgroup.size() != subgroup_size) {
            add_error(failure.diagnostics, "unequal_subgroups",
                      "各子组必须具有相同观测数。");
            failure.evidence.not_computed_reason = "unequal_subgroups";
            return failure;
        }
    }

    const std::optional<double> d2_pair = SpcConstants::d2(2);
    const WithinSubgroupSigmaEstimate within =
        estimate_within_subgroup_sigma(subgroups);
    if (!within.ok) {
        add_error(failure.diagnostics, within.error_code.c_str(),
                  within.error_message.c_str());
        failure.evidence.not_computed_reason = within.error_code;
        return failure;
    }
    if (!d2_pair.has_value()) {
        add_error(failure.diagnostics, "unsupported_subgroup_size",
                  "子组大小超出无偏常数表范围。");
        failure.evidence.not_computed_reason = "unsupported_subgroup_size";
        return failure;
    }

    const auto locations = detail::group_locations(subgroups);
    const auto& subgroup_means = locations.offsets;
    const double within_sigma = within.sigma;
    detail::CompensatedSum average_range;
    for (std::size_t index = 1; index < subgroup_means.size(); ++index) {
        const long double difference = static_cast<long double>(subgroup_means[index])
            - subgroup_means[index - 1];
        average_range.add(std::abs(difference) / (subgroup_means.size() - 1));
    }
    const double sigma_xbar = static_cast<double>(average_range.value() / *d2_pair);
    const auto components = detail::separate_variation(sigma_xbar, within_sigma, subgroup_size);
    const bool truncated = components.truncated;
    const double between_sigma = components.between;
    const double between_within_sigma = components.combined;

    std::vector<double> valid;
    valid.reserve(observations.size());
    std::size_t missing = 0;
    for (const double value : observations) {
        if (std::isfinite(value)) {
            valid.push_back(value);
        } else {
            ++missing;
        }
    }
    if (valid.size() < 2) {
        add_error(failure.diagnostics, "empty_data", "组间/组内能力需要有效数值观测。");
        failure.evidence.not_computed_reason = "empty_data";
        return failure;
    }

    const NormalSample sample(valid);
    ProcessCapabilityResult result = normal_capability(
        sample.center.mean(), between_within_sigma, sample.sigma(), specifications, &sample);
    result.sample_size = valid.size();
    result.evidence.valid_count = valid.size();
    result.evidence.missing_count = missing;
    result.capability_method = "between_within";
    // Variation components do not depend on specification limits.
    result.subgroup_within_standard_deviation = within_sigma;
    result.between_standard_deviation = between_sigma;
    result.between_within_standard_deviation = between_within_sigma;
    result.within_sigma_method = within.method;
    result.between_sigma_method = "MR̄(子组均值) / d2(2)";
    result.between_within_sigma_method = "sqrt(σ²_B + σ²_within)";
    result.overall_sigma_method = "sample_standard_deviation";
    if (result.specification_mode.empty()) {
        return result;
    }
    if (truncated) {
        add_warning(result.diagnostics, "between_variance_truncated",
                    "估计的组间方差为负，已截断为 0；σ_B 可能低估。");
    }
    fill_observed_ppm(result, valid, specifications);
    result.overall_degrees_of_freedom =
        result.sample_size > 1 ? static_cast<double>(result.sample_size - 1) : 0.0;
    result.within_degrees_of_freedom = combined_degrees_of_freedom(subgroups, locations);
    fill_capability_index_intervals(result);
    return result;
}

namespace {

double chi_square_tail(double value, double df, bool upper)
{
    return upper ? upper_regularized_gamma(df / 2.0, value / 2.0)
                 : lower_regularized_gamma(df / 2.0, value / 2.0);
}

double chi_square_quantile_local(double tail, double df, bool upper)
{
    const double missing = std::numeric_limits<double>::quiet_NaN();
    if (!(tail > 0.0 && tail < 1.0) || !(df > 0.0) || !std::isfinite(df)) {
        return missing;
    }
    double lo = 0.0;
    double hi = std::max(1.0, df);
    const auto below = [upper, tail](double p) { return upper ? p > tail : p < tail; };
    double p = chi_square_tail(hi, df, upper);
    while (std::isfinite(p) && below(p)) {
        hi *= 2.0;
        if (!std::isfinite(hi)) {
            return missing;
        }
        p = chi_square_tail(hi, df, upper);
    }
    if (!std::isfinite(p)) {
        return missing;
    }
    for (int i = 0; i < 180; ++i) {
        const double mid = lo + (hi - lo) / 2.0;
        if (mid == lo || mid == hi) {
            break;
        }
        p = chi_square_tail(mid, df, upper);
        if (!std::isfinite(p)) {
            return missing;
        }
        if (below(p)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo + (hi - lo) / 2.0;
}

void assign_chi_square_interval(
    const std::optional<double>& estimate,
    double nu,
    double alpha,
    std::optional<double>& lower,
    std::optional<double>& upper)
{
    lower.reset();
    upper.reset();
    if (!estimate.has_value() || !std::isfinite(*estimate) || !(nu > 0.0)
        || !(alpha > 0.0 && alpha < 1.0)) {
        return;
    }
    const double chi_low = chi_square_quantile_local(alpha / 2.0, nu, false);
    const double chi_high = chi_square_quantile_local(alpha / 2.0, nu, true);
    if (!(chi_low > 0.0) || !(chi_high > 0.0)) {
        return;
    }
    lower = finite_index(*estimate * std::sqrt(chi_low / nu));
    upper = finite_index(*estimate * std::sqrt(chi_high / nu));
}

void assign_bissell_interval(
    const std::optional<double>& estimate,
    double n,
    double nu,
    double z,
    std::optional<double>& lower,
    std::optional<double>& upper)
{
    lower.reset();
    upper.reset();
    if (!estimate.has_value() || !std::isfinite(*estimate) || !(n > 0.0) || !(nu > 0.0)
        || !std::isfinite(z)) {
        return;
    }
    const double half = z * std::hypot(1.0 / (3.0 * std::sqrt(n)),
                                       *estimate / std::sqrt(2.0 * nu));
    lower = finite_index(*estimate - half);
    upper = finite_index(*estimate + half);
}

}  // namespace

double capability_within_degrees_of_freedom(
    WithinSigmaEstimator estimator,
    std::size_t sample_count,
    std::size_t observation_count,
    int moving_range_length)
{
    if (sample_count == 0) {
        return 0.0;
    }
    const double k = static_cast<double>(sample_count);
    double nu = 0.0;
    if (estimator == WithinSigmaEstimator::moving_range) {
        nu = k - static_cast<double>(std::max(2, moving_range_length)) + 1.0;
    } else if (estimator == WithinSigmaEstimator::mssd) {
        nu = k - 1.0;
    } else {
        if (observation_count <= sample_count) {
            return 0.0;
        }
        // k·(n̄ − 1) 与 Σ(nᵢ − 1) 相等。
        const double pooled = static_cast<double>(observation_count - sample_count);
        if (estimator == WithinSigmaEstimator::pooled_standard_deviation) {
            nu = pooled;
        } else if (estimator == WithinSigmaEstimator::average_range) {
            nu = 0.9 * pooled;
        } else {
            // 文档的表按整数 n 给出；子组大小不等时 n̄ 可能不是整数，这里四舍五入后查表。
            const double average_size = std::round(static_cast<double>(observation_count) / k);
            double factor = 1.0;
            if (average_size <= 2.0) {
                factor = 0.88;
            } else if (average_size <= 3.0) {
                factor = 0.92;
            } else if (average_size <= 4.0) {
                factor = 0.94;
            } else if (average_size <= 5.0) {
                factor = 0.95;
            } else if (average_size <= 7.0) {
                factor = 0.96;
            } else if (average_size <= 9.0) {
                factor = 0.97;
            } else if (average_size <= 17.0) {
                factor = 0.98;
            } else if (average_size <= 64.0) {
                factor = 0.99;
            }
            nu = factor * pooled;
        }
    }
    return nu > 0.0 ? nu : 0.0;
}

void fill_capability_index_intervals(
    ProcessCapabilityResult& result, double confidence_level)
{
    result.capability_ci_method.clear();
    auto& messages = result.diagnostics;
    messages.erase(std::remove_if(messages.begin(), messages.end(), [](const auto& msg) {
        return msg.code == "capability_ci_not_computed" || msg.code == "nonnormal_ci_unavailable";
    }), messages.end());
    const bool distribution_fit = result.capability_method == "non_normal";
    if (distribution_fit || !(confidence_level > 0.0 && confidence_level < 1.0)
        || result.sample_size < 2) {
        // A repeat calculation with invalid inputs must not show old bounds.
        for (auto* endpoint : {&result.cp_lower, &result.cp_upper, &result.cpk_lower,
                               &result.cpk_upper, &result.cpl_lower, &result.cpl_upper,
                               &result.cpu_lower, &result.cpu_upper, &result.pp_lower,
                               &result.pp_upper, &result.ppk_lower, &result.ppk_upper,
                               &result.ppl_lower, &result.ppl_upper, &result.ppu_lower,
                               &result.ppu_upper}) {
            endpoint->reset();
        }
        if (distribution_fit) {
            if (result.pp || result.ppk || result.ppl || result.ppu) {
                add_info(result.diagnostics, "nonnormal_ci_unavailable",
                         "非正态分布拟合仅报告能力指数点估计。正态模型的卡方和 Bissell 区间不适用。");
            }
            return;
        }
        add_warning(result.diagnostics, "capability_ci_not_computed",
                    "样本量不足或置信水平非法，未计算能力指数区间。");
        return;
    }
    const double alpha = 1.0 - confidence_level;
    const double n = static_cast<double>(result.sample_size);
    if (!(result.overall_degrees_of_freedom > 0.0)) {
        result.overall_degrees_of_freedom = n - 1.0;
    }
    if (!(result.within_degrees_of_freedom > 0.0)
        && result.capability_method != "johnson"
        && result.capability_method != "non_normal") {
        result.within_degrees_of_freedom = n - 1.0;
    }
    const double z = score_from_log_tail(std::log(alpha / 2.0));
    assign_chi_square_interval(
        result.cp, result.within_degrees_of_freedom, alpha,
        result.cp_lower, result.cp_upper);
    assign_bissell_interval(
        result.cpl, n, result.within_degrees_of_freedom, z,
        result.cpl_lower, result.cpl_upper);
    assign_bissell_interval(
        result.cpu, n, result.within_degrees_of_freedom, z,
        result.cpu_lower, result.cpu_upper);
    assign_bissell_interval(
        result.cpk, n, result.within_degrees_of_freedom, z,
        result.cpk_lower, result.cpk_upper);
    assign_chi_square_interval(
        result.pp, result.overall_degrees_of_freedom, alpha,
        result.pp_lower, result.pp_upper);
    assign_bissell_interval(
        result.ppl, n, result.overall_degrees_of_freedom, z,
        result.ppl_lower, result.ppl_upper);
    assign_bissell_interval(
        result.ppu, n, result.overall_degrees_of_freedom, z,
        result.ppu_lower, result.ppu_upper);
    assign_bissell_interval(
        result.ppk, n, result.overall_degrees_of_freedom, z,
        result.ppk_lower, result.ppk_upper);
    result.capability_ci_method = "chi_square_cp_pp_bissell_cpk_ppk";
}

void apply_capability_stability_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations)
{
    if (observations.size() < 2) {
        result.stability_screen_status = "insufficient_n";
        result.stability_out_of_control_count = 0;
        add_warning(result.diagnostics, "capability_stability_insufficient_n",
                    "观测不足，无法做能力分析前的 I-MR 稳定性初筛。");
        return;
    }

    IndividualsMovingRangeOptions options;
    options.moving_range_length = 2;
    options.special_causes.enabled_tests = {1};  // Rule 1 only: preliminary screen
    options.special_causes.policy = "capability_stability_prerequisite";
    const DualControlChartResult dual =
        ControlCharts::individuals_moving_range_dual(observations, options);

    apply_individuals_stability_screen(result, dual.primary);
}

void apply_individuals_stability_screen(
    ProcessCapabilityResult& result,
    const ControlChartResult& individuals)
{
    const auto count = individuals.plotted_values.size();
    if (count < 2 || individuals.lower_control_limit.size() != count
        || individuals.upper_control_limit.size() != count
        || !std::isfinite(individuals.lower_control_limit.front())
        || !std::isfinite(individuals.upper_control_limit.front())) {
        result.stability_screen_status = "insufficient_n";
        result.stability_out_of_control_count = 0;
        add_warning(result.diagnostics, "capability_stability_insufficient_n",
                    "I 图控制限不可用，无法初筛稳定性。请检查有效观测数和移动极差跨度。");
        return;
    }
    const auto ooc = individuals.test1_points.size();
    result.stability_out_of_control_count = ooc;
    if (ooc > 0) {
        result.stability_screen_status = "signals";
        // Always demote on Rule-1 signals; never preserve a phantom "verified".
        result.evidence.assumption_status = "evidence_against";
        add_warning(result.diagnostics, "capability_stability_screen_signals",
                    "I-MR Rule-1 初筛检出 "
                        + std::to_string(ooc)
                        + " 个超限点；能力指数仅供调查，不得写成过程合格。");
    } else {
        result.stability_screen_status = "clear";
        add_warning(result.diagnostics, "capability_stability_screen_clear_not_verified",
                    "I-MR Rule-1 初筛未检出超限点；这不是完整控制图验收，"
                    "也不等于已验证稳定性/正态性，不得自动开放合格判定。");
    }
    add_warning(result.diagnostics, "capability_stability_prerequisite",
                "能力分析稳定性前置：当前仅做公式参考级 I-MR Rule-1 初筛；"
                "合格判定保持关闭，直至独立稳定性与正态性验收工作流落地。");
}

void apply_capability_bimodality_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations)
{
    std::vector<double> finite;
    finite.reserve(observations.size());
    for (double value : observations) {
        if (std::isfinite(value)) {
            finite.push_back(value);
        }
    }
    if (finite.size() < 30) {
        result.bimodality_screen_status = "insufficient_n";
        result.bimodality_peak_count = 0;
        add_warning(result.diagnostics, "capability_bimodality_insufficient_n",
                    "观测不足（n<30），无法做能力分析前的双峰直方图初筛；"
                    "不得把不足样本写成已排除双峰。");
        return;
    }

    const auto [min_it, max_it] = std::minmax_element(finite.begin(), finite.end());
    const double x_min = *min_it;
    const double x_max = *max_it;
    if (!(x_max > x_min)) {
        result.bimodality_screen_status = "clear";
        result.bimodality_peak_count = 1;
        add_warning(result.diagnostics, "capability_bimodality_clear_not_verified",
                    "直方图双峰初筛未检出可分离峰；这不是单峰证明，"
                    "不得据此开放过程合格判定。");
        return;
    }

    const std::size_t bins = static_cast<std::size_t>(std::clamp(
        std::ceil(std::sqrt(static_cast<double>(finite.size()))), 8.0, 40.0));
    std::vector<std::size_t> counts(bins, 0);
    const double span = x_max - x_min;
    for (double value : finite) {
        std::size_t index = static_cast<std::size_t>(
            std::floor((value - x_min) / span * static_cast<double>(bins)));
        if (index >= bins) {
            index = bins - 1;
        }
        ++counts[index];
    }

    std::vector<std::size_t> peaks;
    for (std::size_t i = 1; i + 1 < bins; ++i) {
        if (counts[i] >= counts[i - 1] && counts[i] >= counts[i + 1]
            && counts[i] > 0
            && (counts[i] > counts[i - 1] || counts[i] > counts[i + 1])) {
            peaks.push_back(i);
        }
    }
    // End bins as peaks only if strictly higher than neighbor.
    if (bins >= 2 && counts[0] > counts[1] && counts[0] > 0) {
        peaks.insert(peaks.begin(), 0);
    }
    if (bins >= 2 && counts[bins - 1] > counts[bins - 2] && counts[bins - 1] > 0) {
        peaks.push_back(bins - 1);
    }

    result.bimodality_peak_count = peaks.size();
    bool suspected = false;
    if (peaks.size() >= 2) {
        for (std::size_t a = 0; a + 1 < peaks.size() && !suspected; ++a) {
            for (std::size_t b = a + 1; b < peaks.size(); ++b) {
                if (peaks[b] < peaks[a] + 2) {
                    continue;
                }
                const std::size_t left = peaks[a];
                const std::size_t right = peaks[b];
                const std::size_t peak_min = std::min(counts[left], counts[right]);
                if (peak_min == 0) {
                    continue;
                }
                std::size_t valley = counts[left];
                for (std::size_t i = left; i <= right; ++i) {
                    valley = std::min(valley, counts[i]);
                }
                // Valley must be clearly below both peaks (≤ 60% of the smaller peak).
                if (valley * 5 <= peak_min * 3) {
                    suspected = true;
                    break;
                }
            }
        }
    }

    if (suspected) {
        result.bimodality_screen_status = "suspected";
        result.evidence.assumption_status = "evidence_against";
        add_warning(result.diagnostics, "capability_bimodality_suspected",
                    "直方图双峰初筛检出约 "
                        + std::to_string(result.bimodality_peak_count)
                        + " 个可分离峰；单一分布能力指数仅供调查，"
                          "不得写成过程合格（直方图初筛 ≠ Hartigan；≠ 混合模型证明）。");
    } else {
        result.bimodality_screen_status = "clear";
        add_warning(result.diagnostics, "capability_bimodality_clear_not_verified",
                    "直方图双峰初筛未检出可分离峰；这不是单峰证明，"
                    "不得据此开放过程合格判定。");
    }
    add_warning(result.diagnostics, "capability_bimodality_screen_note",
                "能力分析双峰前置：当前为公式参考级直方图峰谷初筛；"
                "Hartigan dip 与二维高斯混合另有门禁筛查；合格判定保持关闭。");
}

namespace {

// Hartigan dip（199 次蒙特卡洛）与高斯混合 EM 的耗时随样本量增长；
// 超过该样本量时跳过这两项附加筛查，保证能力分析本身及时返回。
constexpr std::size_t kMaxScreenSampleSize = 20000;

bool screen_skipped_for_large_sample(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations,
    const std::string& screen_name)
{
    if (observations.size() <= kMaxScreenSampleSize) {
        return false;
    }
    add_info(result.diagnostics, "capability_screen_skipped_large_n",
             "样本量超过 " + std::to_string(kMaxScreenSampleSize) + "，为保证响应速度已跳过"
                 + screen_name + "；能力指数不受影响。");
    return true;
}

}  // namespace

void apply_capability_hartigan_dip_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations)
{
    if (screen_skipped_for_large_sample(result, observations, "Hartigan dip 单峰筛查")) {
        return;
    }
    const HartiganDipResult dip = compute_hartigan_dip(observations, 199, 20260821ull);
    result.hartigan_dip_status = dip.status;
    result.hartigan_dip_statistic = dip.dip;
    result.hartigan_dip_p_value = dip.p_value;

    if (dip.status == "insufficient_n") {
        add_warning(result.diagnostics, "capability_hartigan_dip_insufficient_n",
                    "观测不足（n<8），无法做 Hartigan dip 单峰门禁筛查；"
                    "不得把不足样本写成已证明单峰。");
        return;
    }

    if (dip.status == "evidence_against") {
        result.evidence.assumption_status = "evidence_against";
        std::string message =
            "Hartigan dip 门禁筛查（formula_reference / hartigan_dip_1985）："
            "dip=" + std::to_string(dip.dip);
        if (dip.p_value.has_value()) {
            message += "，Uniform 零假设 MC p≈" + std::to_string(*dip.p_value)
                + "（reps=" + std::to_string(dip.mc_reps) + "）";
        }
        message += "；提示偏离单峰，单一分布能力指数仅供调查，"
                   "不得写成过程合格（非 vendor_oracle；二维高斯混合另有门禁）。";
        add_warning(result.diagnostics, "capability_hartigan_dip_evidence_against",
                    message);
    } else {
        add_warning(result.diagnostics, "capability_hartigan_dip_consistent_not_proof",
                    "Hartigan dip 门禁筛查未拒绝 Uniform 零假设下的单峰（formula_reference）；"
                    "这不是过程单峰证明，也不得开放合格判定。");
    }
    add_warning(result.diagnostics, "capability_hartigan_dip_screen_note",
                "能力分析 Hartigan dip 前置：公式参考级研究筛查（Uniform 零假设 MC）；"
                "不是商业软件对齐；二维高斯混合另有门禁；合格判定保持关闭。");
}

void apply_capability_mixture_screen(
    ProcessCapabilityResult& result,
    const std::vector<double>& observations)
{
    if (screen_skipped_for_large_sample(result, observations, "高斯混合筛查")) {
        return;
    }
    const GaussianMixtureSearchResult mix = fit_gaussian_mixture_search(observations, 4);
    result.mixture_status = mix.status;
    result.mixture_k_selected = mix.k_selected;
    result.mixture_k_max = mix.k_max;
    result.mixture_delta_bic = mix.delta_bic;
    result.mixture_algorithm_id = mix.algorithm_id;
    result.mixture_evidence_type = mix.evidence_type;
    result.mixture_components.clear();
    for (const auto& c : mix.components) {
        CapabilityMixtureComponent item;
        item.weight = c.weight;
        item.mean = c.mean;
        item.sd = c.sd;
        result.mixture_components.push_back(item);
    }
    if (mix.components.size() >= 1) {
        result.mixture_weight1 = mix.components[0].weight;
        result.mixture_mean1 = mix.components[0].mean;
        result.mixture_sd1 = mix.components[0].sd;
    }
    if (mix.components.size() >= 2) {
        result.mixture_mean2 = mix.components[1].mean;
        result.mixture_sd2 = mix.components[1].sd;
        if (mix.components.size() == 2) {
            result.mixture_weight1 = mix.components[0].weight;
        }
    }
    result.diagnostics.insert(
        result.diagnostics.end(), mix.diagnostics.begin(), mix.diagnostics.end());

    if (mix.status == "insufficient_n") {
        add_warning(result.diagnostics, "capability_mixture_insufficient_n",
                    "观测不足（n<30），无法做多 k 高斯混合门禁；"
                    "不得把不足样本写成已排除混合。");
        return;
    }
    if (mix.status == "failed") {
        add_warning(result.diagnostics, "capability_mixture_failed",
                    "多 k 高斯混合门禁未得到可用拟合；不得伪造混合结论或开放合格判定。");
        return;
    }
    if (mix.status == "preferred_2comp" || mix.status == "preferred_kcomp") {
        result.evidence.assumption_status = "evidence_against";
        add_warning(
            result.diagnostics,
            mix.status == "preferred_kcomp" ? "capability_mixture_preferred_kcomp"
                                            : "capability_mixture_preferred_2comp",
            "高斯混合门禁（formula_reference / gaussian_mixture_k_bic）："
            "BIC 更支持 k=" + std::to_string(mix.k_selected)
                + "（ΔBIC≈" + std::to_string(mix.delta_bic)
                + "；k_max=" + std::to_string(mix.k_max)
                + "）；单一分布能力指数仅供调查，不得写成过程合格（非 vendor_oracle）。");
    } else {
        add_warning(
            result.diagnostics, "capability_mixture_not_preferred",
            "多 k 高斯混合门禁未优选多成分（formula_reference / gaussian_mixture_k_bic）；"
            "这不是单峰/单成分证明，也不得开放合格判定。");
    }
    add_warning(result.diagnostics, "capability_mixture_screen_note",
                "能力分析混合模型前置：高斯 EM + BIC 搜索 k=1..k_max（formula_reference / "
                "gaussian_mixture_k_bic）；不是非高斯混合，不是商业软件对齐，合格判定保持关闭。");
}

}  // namespace datalab::domain::statistics
