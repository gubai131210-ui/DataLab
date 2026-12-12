// Standalone numerical probe for scripts/verify_quality_numeric.py.
#include "domain/statistics/control_charts.h"
#include "domain/statistics/correlation.h"
#include "domain/statistics/descriptive_statistics.h"
#include "domain/statistics/process_capability.h"

#include <iomanip>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace datalab::domain;
using namespace datalab::domain::statistics;

constexpr double missing = std::numeric_limits<double>::quiet_NaN();

std::vector<double> read_values(std::size_t n)
{
    std::vector<double> values(n);
    for (auto& x : values) {
        std::cin >> x;
    }
    return values;
}

void emit_values(std::initializer_list<std::optional<double>> values)
{
    for (const auto& value : values) {
        std::cout << value.value_or(missing) << ' ';
    }
    std::cout << '\n';
}

double first(const std::vector<double>& values)
{
    return values.empty() ? missing : values.front();
}

void emit_capability(const ProcessCapabilityResult& r)
{
    emit_values({r.cp, r.cpk, r.pp, r.ppk, r.cpm, r.z_bench, r.expected_ppm_overall_total,
                 r.observed_ppm_total, r.within_standard_deviation,
                 r.overall_standard_deviation, r.between_standard_deviation,
                 r.within_degrees_of_freedom, r.cp_lower, r.cp_upper});
}

bool run_case(const std::string& command, std::size_t n)
{
    if (command == "desc") {
        const auto d = DescriptiveStatistics::calculate(read_values(n));
        if (!d) {
            return false;
        }
        emit_values({d->mean, d->sample_standard_deviation, d->skewness, d->excess_kurtosis});
    } else if (command == "pearson" || command == "spearman") {
        const auto x = read_values(n);
        const auto y = read_values(n);
        const auto r = correlation_matrix({x, y}, command == "spearman"
            ? CorrelationMethod::spearman : CorrelationMethod::pearson);
        emit_values({r.coefficients[0][1], r.covariances[0][1], r.p_value_matrix()[0][1]});
    } else if (command == "imr" || command == "mssd" || command == "split"
               || command == "omit" || command == "historical") {
        IndividualsMovingRangeOptions options;
        if (command != "imr") {
            options.method = SigmaEstimateMethod::mssd;
        }
        if (command == "split") {
            options.phase_labels = {"A", "A", "B", "B"};
        } else if (command == "omit") {
            options.omit_from_estimate = {2};
        } else if (command == "historical") {
            options.historical_sigma = 1.5;
        }
        const auto r = ControlCharts::individuals_moving_range_dual(read_values(n), options);
        emit_values({r.sigma, first(r.primary.center_line), first(r.primary.lower_control_limit),
                     first(r.primary.upper_control_limit)});
    } else if (command == "ci") {
        const auto a = read_values(3);
        ProcessCapabilityResult result;
        result.sample_size = n;
        result.cp = a[0];
        result.cpk = a[1];
        result.pp = a[0];
        result.ppk = a[1];
        if (a[2] == 1.0) {
            fill_capability_index_intervals(result, 0.95);
        }
        fill_capability_index_intervals(result, a[2]);
        emit_values({result.cp_lower, result.cp_upper, result.cpk_lower, result.cpk_upper,
                     result.pp_lower, result.pp_upper, result.ppk_lower, result.ppk_upper});
    } else if (command == "xbar" || command == "between" || command == "ring"
               || command == "triple") {
        std::size_t count = 0;
        std::cin >> count;
        std::vector<std::vector<double>> groups;
        for (std::size_t i = 0; i < count; ++i) {
            groups.push_back(read_values(n));
        }
        if (command == "triple") {
            const auto r = ControlCharts::imr_rs_triple(groups);
            emit_values({r.sigma_within, r.sigma_between, r.sigma_between_within,
                         first(r.individuals.plotted_values), first(r.individuals.center_line)});
        } else if (command == "between" || command == "ring") {
            std::vector<double> all;
            for (const auto& group : groups) {
                all.insert(all.end(), group.begin(), group.end());
            }
            const auto spec = read_values(3);
            const SpecificationLimits limits{spec[0], spec[1], spec[2]};
            if (command == "ring") {
                const auto within = estimate_within_subgroup_sigma(groups);
                emit_capability(ProcessCapability::calculate(all, within.sigma, limits));
            } else {
                emit_capability(ProcessCapability::calculate_between_within(all, groups, limits));
            }
        } else {
            const auto r = ControlCharts::xbar_s_dual(groups);
            const auto est = estimate_within_subgroup_sigma(groups);
            emit_values({r.sigma, first(r.primary.center_line), first(r.primary.lower_control_limit),
                         first(r.primary.upper_control_limit), first(r.secondary.center_line),
                         first(r.secondary.lower_control_limit), first(r.secondary.upper_control_limit),
                         est.sigma});
        }
    } else if (command == "cap" || command == "observed") {
        int sides = 0;
        std::cin >> sides;
        const auto a = read_values(6);
        SpecificationLimits spec;
        if (sides & 1) {
            spec.lower = a[3];
        }
        if (sides & 2) {
            spec.upper = a[4];
        }
        spec.target = a[5];
        if (command == "cap") {
            emit_capability(ProcessCapability::calculate(a[0], a[1], a[2], spec));
        } else {
            emit_capability(ProcessCapability::calculate(read_values(n), a[1], spec));
        }
    } else {
        return false;
    }
    return static_cast<bool>(std::cin);
}
}  // namespace

int main()
{
    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
    std::string command;
    std::size_t n = 0;
    while (std::cin >> command >> n) {
        if (!run_case(command, n)) {
            std::cerr << "Invalid numerical case: " << command << '\n';
            return 1;
        }
    }
    return std::cin.eof() ? 0 : 1;
}
