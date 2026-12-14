// Whitespace-delimited test adapter. All estimates come from the production domain.
#include "domain/statistics/hypothesis_tests.h"
#include "domain/statistics/inference_extensions.h"
#include "domain/statistics/reliability.h"

#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace stats = datalab::domain::statistics;

namespace {

std::vector<double> sample()
{
    std::size_t n = 0;
    std::cin >> n;
    std::vector<double> values(n);
    for (auto& value : values) {
        std::cin >> value;
    }
    return values;
}

void emit_value(double value)
{
    std::cout << value << ' ';
}

void emit_value(const std::optional<double>& value)
{
    emit_value(value.value_or(std::numeric_limits<double>::quiet_NaN()));
}

void infer(const std::string& kind)
{
    int side = 0;
    double level = 0.0;
    double mu = 0.0;
    double sigma = 0.0;
    std::cin >> side >> level >> mu >> sigma;
    const auto alternative = static_cast<stats::TestAlternative>(side);
    const auto x = sample();
    if (kind == "one") {
        const auto t = stats::one_sample_t_test(x, mu, level, alternative);
        const auto z = stats::one_sample_z_test(x, mu, sigma, level, alternative);
        emit_value(t.difference);
        emit_value(t.sample_standard_deviation);
        emit_value(t.t_statistic);
        emit_value(t.p_value);
        emit_value(t.confidence_lower);
        emit_value(t.confidence_upper);
        emit_value(z.difference);
        emit_value(z.z_statistic);
        emit_value(z.p_value);
        emit_value(z.confidence_lower);
        emit_value(z.confidence_upper);
    } else if (kind == "paired") {
        const auto t = stats::paired_t_test(x, sample(), level, alternative);
        emit_value(t.mean_difference);
        emit_value(t.standard_error);
        emit_value(t.degrees_of_freedom);
        emit_value(t.t_statistic);
        emit_value(t.p_value);
        emit_value(t.confidence_lower);
        emit_value(t.confidence_upper);
    } else {
        const auto y = sample();
        const auto method = kind == "pooled" ? stats::VarianceMethod::pooled
                                              : stats::VarianceMethod::welch;
        const auto t = stats::two_sample_t_test(x, y, level, alternative, method);
        emit_value(t.mean_difference);
        emit_value(t.standard_error_difference);
        emit_value(t.degrees_of_freedom);
        emit_value(t.t_statistic);
        emit_value(t.p_value);
        emit_value(t.confidence_lower);
        emit_value(t.confidence_upper);
    }
}

void reliability(double level, bool multigroup_only)
{
    const auto times = sample();
    std::vector<bool> events;
    std::vector<int> groups(times.size());
    for (auto& group : groups) {
        int failed = 0;
        std::cin >> failed >> group;
        events.push_back(failed != 0);
    }
    const auto multi = stats::log_rank_k_groups(times, events, groups);
    if (multigroup_only) {
        emit_value(multi.df);
        emit_value(multi.chi_square);
        emit_value(multi.p_value);
        return;
    }
    const auto km = stats::kaplan_meier(times, events, level);
    const auto rank = stats::log_rank_test(times, events, groups);
    const auto fit = stats::fit_weibull(times, events);
    emit_value(rank.group_one_failures);
    emit_value(rank.group_two_failures);
    emit_value(rank.group_one_censored);
    emit_value(rank.group_two_censored);
    emit_value(rank.chi_square);
    emit_value(rank.p_value);
    emit_value(multi.chi_square);
    emit_value(multi.p_value);
    emit_value(fit.shape);
    emit_value(fit.scale);
    emit_value(fit.log_likelihood);
    emit_value(fit.aic);
    const auto lognormal = stats::fit_lognormal(times, events);
    emit_value(lognormal.location);
    emit_value(lognormal.scale);
    emit_value(lognormal.log_likelihood);
    emit_value(lognormal.aic);
    emit_value(km.median_life);
    for (const auto& point : km.points) {
        emit_value(point.time);
        emit_value(point.at_risk);
        emit_value(point.failures);
        emit_value(point.censored);
        emit_value(point.survival);
        emit_value(point.standard_error);
        emit_value(point.confidence_lower);
        emit_value(point.confidence_upper);
    }
}

}  // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout << std::setprecision(17);
    std::string kind;
    while (std::cin >> kind) {
        if (kind == "anova") {
            std::size_t n = 0;
            std::cin >> n;
            std::vector<std::vector<double>> groups;
            for (std::size_t i = 0; i < n; ++i) {
                groups.push_back(sample());
            }
            const auto result = stats::one_way_anova(groups);
            emit_value(result.between_sum_of_squares);
            emit_value(result.error_sum_of_squares);
            emit_value(result.f_statistic);
            emit_value(result.p_value);
            emit_value(result.levene_p_value);
        } else if (kind == "life" || kind == "multi") {
            double level = 0.0;
            std::cin >> level;
            reliability(level, kind == "multi");
        } else if (kind == "one" || kind == "paired" || kind == "pooled" || kind == "welch") {
            infer(kind);
        } else {
            return 2;
        }
        if (!std::cin) {
            return 1;
        }
        std::cout << '\n';
    }
}
