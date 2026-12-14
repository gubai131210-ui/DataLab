#include "domain/statistics/hypothesis_tests.h"

#include "domain/statistics/descriptive_statistics.h"
#include "domain/statistics/normal_distribution.h"
#include "domain/statistics/normality_test.h"
#include "domain/statistics/variance_tests.h"

#include "domain/statistics/model_scale.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace datalab::domain::statistics {
namespace {

void add_error(std::vector<DiagnosticMessage>& diagnostics, const char* code, const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

bool valid_confidence(double confidence_level)
{
    return confidence_level > 0.0 && confidence_level < 1.0;
}

double beta_continued_fraction(double a, double b, double x)
{
    // 收敛所需的迭代次数大约随 sqrt(max(a, b)) 增长，自由度到 1e6 量级时 200 次不够。
    constexpr int max_iterations = 20000;
    constexpr double epsilon = 3.0e-14;
    constexpr double tiny = 1.0e-300;
    const double qab = a + b;
    const double qap = a + 1.0;
    const double qam = a - 1.0;
    double c = 1.0;
    double d = 1.0 - qab * x / qap;
    d = std::abs(d) < tiny ? tiny : d;
    d = 1.0 / d;
    double h = d;
    for (int iteration = 1; iteration <= max_iterations; ++iteration) {
        const double m = static_cast<double>(iteration);
        const double m2 = 2.0 * m;
        double numerator = m * (b - m) * x / ((qam + m2) * (a + m2));
        d = 1.0 + numerator * d;
        d = std::abs(d) < tiny ? tiny : d;
        c = 1.0 + numerator / c;
        c = std::abs(c) < tiny ? tiny : c;
        d = 1.0 / d;
        h *= d * c;
        numerator = -(a + m) * (qab + m) * x
            / ((a + m2) * (qap + m2));
        d = 1.0 + numerator * d;
        d = std::abs(d) < tiny ? tiny : d;
        c = 1.0 + numerator / c;
        c = std::abs(c) < tiny ? tiny : c;
        d = 1.0 / d;
        const double delta = d * c;
        h *= delta;
        if (std::abs(delta - 1.0) < epsilon) {
            break;
        }
    }
    return h;
}

double regularized_beta(double x, double a, double b)
{
    if (x <= 0.0) {
        return 0.0;
    }
    if (x >= 1.0) {
        return 1.0;
    }
    const double logarithm = std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b)
        + a * std::log(x) + b * std::log1p(-x);
    const double factor = std::exp(logarithm);
    if (x < (a + 1.0) / (a + b + 2.0)) {
        return factor * beta_continued_fraction(a, b, x) / a;
    }
    return 1.0 - factor * beta_continued_fraction(b, a, 1.0 - x) / b;
}

double two_sided_p_value(double statistic, double degrees_of_freedom)
{
    return std::clamp(student_t_cdf(-std::abs(statistic), degrees_of_freedom), 0.0, 1.0)
        * 2.0;
}

void fill_confidence_interval(
    TTestResult& result,
    TestAlternative alternative)
{
    if (!(result.standard_error >= 0.0) || !result.p_value.has_value()) {
        return;
    }
    const double critical = alternative == TestAlternative::two_sided
        ? -student_t_quantile((1.0 - result.confidence_level) / 2.0, result.degrees_of_freedom)
        : student_t_quantile(result.confidence_level, result.degrees_of_freedom);
    if (alternative == TestAlternative::less) {
        result.confidence_upper = result.difference + critical * result.standard_error;
    } else if (alternative == TestAlternative::greater) {
        result.confidence_lower = result.difference - critical * result.standard_error;
    } else {
        result.confidence_lower = result.difference - critical * result.standard_error;
        result.confidence_upper = result.difference + critical * result.standard_error;
    }
}

TTestResult summary(const std::vector<double>& observations, long double& correction)
{
    TTestResult result;
    result.count = observations.size();
    if (observations.size() < 2) {
        add_error(result.diagnostics, "insufficient_observations",
                  "t 检验至少需要两个有效观测。");
        return result;
    }
    if (!std::all_of(observations.begin(), observations.end(),
                     [](double x) { return std::isfinite(x); })) {
        add_error(result.diagnostics, "non_finite_input", "t 检验要求有限观测。");
        return result;
    }
    const auto center = detail::measurement_center(observations);
    const auto parts = center.mean_parts();
    result.mean = parts.first;
    correction = parts.second;
    result.sample_standard_deviation = detail::sample_sigma(observations, center);
    result.standard_error = result.sample_standard_deviation
        / std::sqrt(static_cast<double>(observations.size()));
    return result;
}

}  // namespace

double student_t_cdf(double value, double degrees_of_freedom)
{
    if (!(degrees_of_freedom > 0.0) || !std::isfinite(degrees_of_freedom)
        || std::isnan(value)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (!std::isfinite(value)) {
        return value > 0.0 ? 1.0 : 0.0;
    }
    if (value == 0.0) {
        return 0.5;
    }
    const double magnitude = std::abs(value);
    double tail = 0.0;
    if (degrees_of_freedom == 1.0) {
        tail = std::atan2(1.0, magnitude) / std::acos(-1.0);
    } else {
        const double log_ratio = std::log(degrees_of_freedom) - 2.0 * std::log(magnitude);
        const double log_x = log_ratio > 0.0
            ? -std::log1p(std::exp(-log_ratio))
            : log_ratio - std::log1p(std::exp(log_ratio));
        const double a = degrees_of_freedom / 2.0;
        if (log_ratio > 0.0 && magnitude < 1.0) {
            // At small |t| the usual beta argument rounds to 1 and erases the tail gap.
            const double ratio = std::exp(-log_ratio);
            tail = 0.5 * (1.0 - regularized_beta(ratio / (1.0 + ratio), 0.5, a));
        } else if (log_x < -36.0) {
            // I_x(a,1/2) ~ x^a/(a B(a,1/2)); x itself may underflow.
            tail = std::exp(-std::log(2.0) + a * log_x - std::log(a)
                - std::lgamma(a) - std::lgamma(0.5) + std::lgamma(a + 0.5));
        } else {
            tail = 0.5 * regularized_beta(std::exp(log_x), a, 0.5);
        }
    }
    return value > 0.0 ? 1.0 - tail : tail;
}

double student_t_upper_tail(double value, double degrees_of_freedom)
{
    return student_t_cdf(-value, degrees_of_freedom);
}

double student_t_quantile(double probability, double degrees_of_freedom)
{
    if (!(probability > 0.0 && probability < 1.0)
        || !(degrees_of_freedom > 0.0) || !std::isfinite(degrees_of_freedom)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (probability == 0.5) {
        return 0.0;
    }
    // Invert the smaller tail directly, with an actual bracket even for df=1.
    const double tail = std::min(probability, 1.0 - probability);
    double lower = 0.0;
    double upper = 1.0;
    while (student_t_cdf(-upper, degrees_of_freedom) > tail) {
        lower = upper;
        if (upper > std::numeric_limits<double>::max() / 2.0) {
            upper = std::numeric_limits<double>::max();
            if (student_t_cdf(-upper, degrees_of_freedom) > tail) {
                return probability < 0.5 ? -std::numeric_limits<double>::infinity()
                                         : std::numeric_limits<double>::infinity();
            }
            break;
        }
        upper *= 2.0;
    }
    for (int iteration = 0; iteration < 160; ++iteration) {
        const double middle = lower + 0.5 * (upper - lower);
        if (student_t_cdf(-middle, degrees_of_freedom) > tail) {
            lower = middle;
        } else {
            upper = middle;
        }
    }
    const double magnitude = lower + 0.5 * (upper - lower);
    return probability < 0.5 ? -magnitude : magnitude;
}

double f_right_tail(double value, double numerator_df, double denominator_df)
{
    if (!(value >= 0.0) || !(numerator_df > 0.0) || !(denominator_df > 0.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (!std::isfinite(numerator_df) || !std::isfinite(denominator_df)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // Form the small argument directly. Near zero, 1/(1+r) can round to
    // exactly one, even when the lower tail is still easily representable.
    const double boundary = denominator_df / numerator_df;
    if (value < std::min(1.0, boundary)) {
        const double ratio = value / boundary;
        return 1.0 - regularized_beta(
            ratio / (1.0 + ratio), numerator_df / 2.0, denominator_df / 2.0);
    }
    const double ratio = boundary / value;
    return regularized_beta(
        ratio / (1.0 + ratio), denominator_df / 2.0, numerator_df / 2.0);
}

TTestResult one_sample_t_test(
    const std::vector<double>& observations,
    double hypothesized_mean,
    double confidence_level,
    TestAlternative alternative)
{
    long double correction = 0.0L;
    TTestResult result = summary(observations, correction);
    result.hypothesized_mean = hypothesized_mean;
    result.confidence_level = confidence_level;
    if (!valid_confidence(confidence_level)) {
        add_error(result.diagnostics, "invalid_confidence_level",
                  "置信水平必须大于 0 且小于 1。");
        return result;
    }
    if (!result.diagnostics.empty()) {
        return result;
    }
    if (!std::isfinite(hypothesized_mean)) {
        add_error(result.diagnostics, "non_finite_input", "假设均值必须为有限数。");
        return result;
    }
    result.difference = static_cast<double>(
        (static_cast<long double>(result.mean) - hypothesized_mean) + correction);
    result.degrees_of_freedom = static_cast<double>(result.count - 1);
    if (!(result.standard_error > 0.0) || !std::isfinite(result.standard_error)
        || !std::isfinite(result.difference)) {
        add_error(result.diagnostics, "zero_variance",
                  "标准误为零或计算超出数值范围，无法估计 t 检验。");
        return result;
    } else {
        result.t_statistic = result.difference / result.standard_error;
        const double cdf = student_t_cdf(result.t_statistic, result.degrees_of_freedom);
        if (alternative == TestAlternative::less) {
            result.p_value = cdf;
        } else if (alternative == TestAlternative::greater) {
            result.p_value = student_t_cdf(-result.t_statistic, result.degrees_of_freedom);
        } else {
            result.p_value = two_sided_p_value(result.t_statistic, result.degrees_of_freedom);
        }
    }
    fill_confidence_interval(result, alternative);
    return result;
}

ZTestResult one_sample_z_test(
    const std::vector<double>& observations,
    double hypothesized_mean,
    double known_sigma,
    double confidence_level,
    TestAlternative alternative)
{
    ZTestResult result;
    result.hypothesized_mean = hypothesized_mean;
    result.known_sigma = known_sigma;
    result.confidence_level = confidence_level;
    if (observations.empty()) {
        add_error(result.diagnostics, "insufficient_observations",
                  "单样本 Z 检验至少需要一个有效观测。");
        return result;
    }
    if (!(known_sigma > 0.0) || !std::isfinite(known_sigma)) {
        add_error(result.diagnostics, "invalid_sigma",
                  "已知标准差必须为正有限值。");
        return result;
    }
    if (!valid_confidence(confidence_level)) {
        add_error(result.diagnostics, "invalid_confidence_level",
                  "置信水平必须大于 0 且小于 1。");
        return result;
    }
    if (!std::isfinite(hypothesized_mean)
        || !std::all_of(observations.begin(), observations.end(),
                        [](double x) { return std::isfinite(x); })) {
        add_error(result.diagnostics, "non_finite_input", "Z 检验要求有限观测和假设均值。");
        return result;
    }
    result.count = observations.size();
    const auto parts = detail::measurement_center(observations).mean_parts();
    result.mean = parts.first;
    result.standard_error = known_sigma / std::sqrt(static_cast<double>(result.count));
    result.difference = static_cast<double>(
        (static_cast<long double>(result.mean) - hypothesized_mean) + parts.second);
    if (!(result.standard_error > 0.0) || !std::isfinite(result.difference)) {
        add_error(result.diagnostics, "invalid_sigma", "均值差或标准误超出数值范围。");
        return result;
    }
    result.z_statistic = result.difference / result.standard_error;
    const double cdf = standard_normal_cdf(result.z_statistic);
    if (alternative == TestAlternative::less) {
        result.p_value = cdf;
    } else if (alternative == TestAlternative::greater) {
        result.p_value = standard_normal_cdf(-result.z_statistic);
    } else {
        result.p_value = std::clamp(
            2.0 * standard_normal_cdf(-std::abs(result.z_statistic)), 0.0, 1.0);
    }
    const double zcrit = -standard_normal_quantile((1.0 - confidence_level) / 2.0);
    if (alternative == TestAlternative::two_sided) {
        result.confidence_lower = result.difference - zcrit * result.standard_error;
        result.confidence_upper = result.difference + zcrit * result.standard_error;
    } else if (alternative == TestAlternative::less) {
        result.confidence_upper = result.difference
            + standard_normal_quantile(confidence_level) * result.standard_error;
    } else {
        result.confidence_lower = result.difference
            - standard_normal_quantile(confidence_level) * result.standard_error;
    }
    return result;
}

TwoSampleTTestResult two_sample_t_test(
    const std::vector<double>& first,
    const std::vector<double>& second,
    double confidence_level,
    TestAlternative alternative,
    VarianceMethod variance_method)
{
    TwoSampleTTestResult result;
    long double first_correction = 0.0L;
    long double second_correction = 0.0L;
    result.first = summary(first, first_correction);
    result.second = summary(second, second_correction);
    result.confidence_level = confidence_level;
    result.variance_method = variance_method;
    if (!valid_confidence(confidence_level)) {
        add_error(result.diagnostics, "invalid_confidence_level",
                  "置信水平必须大于 0 且小于 1。");
        return result;
    }
    if (!result.first.diagnostics.empty() || !result.second.diagnostics.empty()) {
        add_error(result.diagnostics, "insufficient_group_data",
                  "双样本 t 检验的每组至少需要两个有效观测。");
        return result;
    }
    result.mean_difference = static_cast<double>(
        (static_cast<long double>(result.first.mean) - result.second.mean)
        + (first_correction - second_correction));
    const double n1 = static_cast<double>(first.size());
    const double n2 = static_cast<double>(second.size());
    if (variance_method == VarianceMethod::pooled) {
        result.degrees_of_freedom = n1 + n2 - 2.0;
        const double pooled = std::hypot(
            result.first.sample_standard_deviation * std::sqrt((n1 - 1.0) / result.degrees_of_freedom),
            result.second.sample_standard_deviation * std::sqrt((n2 - 1.0) / result.degrees_of_freedom));
        result.standard_error_difference = pooled * std::sqrt(1.0 / n1 + 1.0 / n2);
    } else {
        const double se = std::hypot(result.first.standard_error, result.second.standard_error);
        result.standard_error_difference = se;
        if (se > 0.0 && std::isfinite(se)) {
            // Welch-Satterthwaite in dimensionless variance shares avoids fourth powers of the units.
            const double a = result.first.standard_error / se;
            const double b = result.second.standard_error / se;
            result.degrees_of_freedom = 1.0 / (a * a * a * a / (n1 - 1.0) + b * b * b * b / (n2 - 1.0));
        }
    }
    if (!(result.standard_error_difference > 0.0) || !std::isfinite(result.standard_error_difference)
        || !std::isfinite(result.mean_difference)) {
        add_error(result.diagnostics, "zero_variance",
                  "差值标准误为零或计算超出数值范围，无法估计双样本 t 检验。");
        return result;
    } else {
        result.t_statistic = result.mean_difference / result.standard_error_difference;
        const double cdf = student_t_cdf(result.t_statistic, result.degrees_of_freedom);
        if (alternative == TestAlternative::less) {
            result.p_value = cdf;
        } else if (alternative == TestAlternative::greater) {
            result.p_value = student_t_cdf(-result.t_statistic, result.degrees_of_freedom);
        } else {
            result.p_value = two_sided_p_value(result.t_statistic, result.degrees_of_freedom);
        }
    }
    const double critical = alternative == TestAlternative::two_sided
        ? -student_t_quantile((1.0 - confidence_level) / 2.0, result.degrees_of_freedom)
        : student_t_quantile(confidence_level, result.degrees_of_freedom);
    if (alternative == TestAlternative::less) {
        result.confidence_upper = result.mean_difference
            + critical * result.standard_error_difference;
    } else if (alternative == TestAlternative::greater) {
        result.confidence_lower = result.mean_difference
            - critical * result.standard_error_difference;
    } else {
        result.confidence_lower = result.mean_difference
            - critical * result.standard_error_difference;
        result.confidence_upper = result.mean_difference
            + critical * result.standard_error_difference;
    }
    return result;
}

AnovaResult one_way_anova(
    const std::vector<std::vector<double>>& groups,
    const std::vector<std::string>& labels)
{
    AnovaResult result;
    if (groups.size() < 2) {
        add_error(result.diagnostics, "insufficient_groups",
                  "单因素 ANOVA 至少需要两个有效组。");
        return result;
    }
    if (!labels.empty() && labels.size() != groups.size()) {
        add_error(result.diagnostics, "invalid_group_labels",
                  "组标签数量必须与有效组数量一致。");
        return result;
    }
    for (std::size_t index = 0; index < groups.size(); ++index) {
        if (groups[index].empty()) {
            add_error(result.diagnostics, "empty_group",
                      "ANOVA 不允许存在没有有效观测的组。");
            return result;
        }
        if (!std::all_of(groups[index].begin(), groups[index].end(),
                         [](double x) { return std::isfinite(x); })) {
            add_error(result.diagnostics, "non_finite_group",
                      "单因素 ANOVA 要求各组观测均为有限数值。");
            return result;
        }
    }
    const detail::OneWayMoments moments(groups);
    for (std::size_t index = 0; index < groups.size(); ++index) {
        AnovaGroupSummary summary;
        summary.label = labels.empty() ? std::to_string(index + 1) : labels[index];
        summary.count = groups[index].size();
        summary.mean = moments.centers[index].mean();
        if (summary.count > 1) {
            summary.sample_standard_deviation =
                detail::sample_sigma(groups[index], moments.centers[index]);
        }
        result.groups.push_back(summary);
        result.total_count += summary.count;
    }
    result.grand_mean = detail::grand_mean(groups);
    result.between_sum_of_squares = moments.scale.square(moments.between);
    result.error_sum_of_squares = moments.scale.square(moments.within);
    result.total_sum_of_squares = moments.scale.square(moments.between + moments.within);
    result.between_degrees_of_freedom = result.groups.size() - 1;
    result.error_degrees_of_freedom = result.total_count - result.groups.size();
    result.total_degrees_of_freedom = result.total_count - 1;
    result.residuals.reserve(result.total_count);
    result.fitted.reserve(result.total_count);
    for (std::size_t index = 0; index < groups.size(); ++index) {
        for (const double value : groups[index]) {
            result.fitted.push_back(result.groups[index].mean);
            const auto& center = moments.centers[index];
            result.residuals.push_back(center.restore(center.deviation(value)));
        }
    }
    if (result.error_degrees_of_freedom == 0 || moments.within == 0.0L) {
        add_error(result.diagnostics, "zero_error_variance",
                  "组内误差平方和为 0，无法计算有限 F 统计量。");
        result.rules.push_back({
            "estimability", "triggered",
            "误差自由度或组内平方和为 0，不输出伪造 F/P。", {},
            "增加组内重复或检查是否所有观测完全相同。"});
        return result;
    }
    const auto ms_between = moments.between / result.between_degrees_of_freedom;
    const auto ms_within = moments.within / result.error_degrees_of_freedom;
    result.between_mean_square = moments.scale.square(ms_between);
    result.error_mean_square = moments.scale.square(ms_within);
    result.residual_standard_deviation = moments.scale.distance(std::sqrt(ms_within));
    // A double cannot recover decimal differences lost while importing a large offset.
    const double magnitude = std::abs(result.grand_mean);
    const double spacing = std::nextafter(magnitude, std::numeric_limits<double>::infinity()) - magnitude;
    if (result.residual_standard_deviation > 0.0
        && spacing / result.residual_standard_deviation >= 1.0e-4) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "anova_input_resolution",
            "均值附近的浮点间距已达残差标准差的万分之一。若原始小数位重要，"
            "请在导入前用原始精度减去共同基准，再核对方差分析结果。"});
    }
    result.f_statistic = static_cast<double>(ms_between / ms_within);
    result.p_value = f_right_tail(
        result.f_statistic,
        static_cast<double>(result.between_degrees_of_freedom),
        static_cast<double>(result.error_degrees_of_freedom));
    result.evidence.method_version = "2";
    result.evidence.valid_count = result.total_count;
    result.evidence.degrees_of_freedom =
        static_cast<double>(result.error_degrees_of_freedom);
    result.evidence.assumption_status = "not_verified";
    const auto residual_normality = normality_test(result.residuals);
    result.residual_normality_p = residual_normality.p_value;
    result.assumptions.push_back({
        "residual_normality",
        residual_normality.decision == "reject" ? "evidence_against"
            : residual_normality.decision == "fail_to_reject" ? "no_evidence_against"
            : "not_computed",
        residual_normality.anderson_darling, residual_normality.p_value,
        "ANOVA 残差正态性只能拒绝或未拒绝假设，不能证明组内误差正态。"});
    const auto levene = levene_k_groups(groups);
    result.levene_p_value = levene.p_value;
    const std::string homogeneity = !levene.p_value.has_value()
        ? "not_computed"
        : *levene.p_value < 0.05 ? "evidence_against" : "no_evidence_against";
    result.assumptions.push_back({
        "homogeneity", homogeneity, levene.f_statistic, levene.p_value,
        "Levene 检验只作为方差齐性调查证据，不能单独决定模型是否可用。"});
    if (homogeneity == "evidence_against"
        || residual_normality.decision == "reject") {
        result.evidence.assumption_status = "evidence_against";
    }
    result.rules.push_back({
        "estimability", "not_triggered",
        "误差自由度大于 0，F/P 可计算。", {},
        "总体 F 显著只说明至少一组均值不同，需要多重比较。"});
    result.rules.push_back({
        "homogeneity",
        homogeneity == "evidence_against" ? "triggered" : "not_triggered",
        homogeneity == "evidence_against"
            ? "Levene 检验提供了组方差不同的证据。"
            : "当前 Levene 检验未提供组方差不同的证据。",
        {},
        "方差不齐时应结合图形和非参数替代方法，而不是直接宣称 ANOVA 无效。"});
    return result;
}

}  // namespace datalab::domain::statistics
