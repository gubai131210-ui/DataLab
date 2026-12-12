#include "domain/statistics/cox_counting_process.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <vector>

namespace datalab::domain::statistics {
namespace {

using Matrix = std::vector<std::vector<double>>;

constexpr double kPivotTolerance = 1.0e-12;

void add_diagnostic(
    std::vector<DiagnosticMessage>& diagnostics,
    DiagnosticMessage::Severity severity,
    const char* code,
    const char* message)
{
    diagnostics.push_back({severity, code, message});
}

double normal_quantile(double probability)
{
    double lower = -9.0;
    double upper = 9.0;
    for (int iteration = 0; iteration < 80; ++iteration) {
        const double middle = (lower + upper) / 2.0;
        const double cdf = 0.5 * std::erfc(-middle / std::sqrt(2.0));
        if (cdf < probability) {
            lower = middle;
        } else {
            upper = middle;
        }
    }
    return (lower + upper) / 2.0;
}

double two_sided_normal_p(double z)
{
    return std::erfc(std::abs(z) / std::sqrt(2.0));
}

bool invert_matrix(const Matrix& input, Matrix& inverse, double ridge = 0.0)
{
    const std::size_t size = input.size();
    if (size == 0) {
        return false;
    }
    Matrix working = input;
    if (ridge > 0.0) {
        for (std::size_t index = 0; index < size; ++index) {
            working[index][index] += ridge;
        }
    }
    Matrix augmented(size, std::vector<double>(size * 2, 0.0));
    double scale = 0.0;
    for (std::size_t row = 0; row < size; ++row) {
        if (working[row].size() != size) {
            return false;
        }
        for (std::size_t column = 0; column < size; ++column) {
            augmented[row][column] = working[row][column];
            scale = std::max(scale, std::abs(working[row][column]));
        }
        augmented[row][size + row] = 1.0;
    }
    const double pivot_limit = std::max(1.0, scale) * kPivotTolerance;
    for (std::size_t column = 0; column < size; ++column) {
        std::size_t pivot = column;
        for (std::size_t row = column + 1; row < size; ++row) {
            if (std::abs(augmented[row][column])
                > std::abs(augmented[pivot][column])) {
                pivot = row;
            }
        }
        if (!std::isfinite(augmented[pivot][column])
            || std::abs(augmented[pivot][column]) <= pivot_limit) {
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

double linear_predictor(
    const std::vector<double>& covariates,
    const std::vector<double>& beta)
{
    return std::inner_product(covariates.cbegin(), covariates.cend(),
                              beta.cbegin(), 0.0);
}

struct IntervalRow {
    double start = 0.0;
    double end = 0.0;
    bool event = false;
    std::string case_id;
    std::vector<double> covariates;
    std::size_t source_row = 0;
    std::size_t original_index = 0;
};

bool at_risk(const IntervalRow& row, double time)
{
    return row.start < time && time <= row.end;
}

struct RiskSetSummary {
    double risk_sum = 0.0;
    std::vector<double> weighted_mean;
    Matrix weighted_outer;
};

RiskSetSummary summarize_risk_set(
    const std::vector<IntervalRow>& rows,
    const std::vector<double>& beta,
    double time,
    std::size_t predictor_count,
    bool events_only = false)
{
    RiskSetSummary summary;
    summary.weighted_mean.assign(predictor_count, 0.0);
    summary.weighted_outer.assign(predictor_count, std::vector<double>(predictor_count, 0.0));
    for (const IntervalRow& row : rows) {
        if (!at_risk(row, time) || (events_only && (!row.event || row.end != time))) {
            continue;
        }
        const double weight = std::exp(std::clamp(
            linear_predictor(row.covariates, beta), -700.0, 700.0));
        if (!std::isfinite(weight)) {
            summary.risk_sum = std::numeric_limits<double>::quiet_NaN();
            return summary;
        }
        summary.risk_sum += weight;
        for (std::size_t k = 0; k < predictor_count; ++k) {
            summary.weighted_mean[k] += weight * row.covariates[k];
            for (std::size_t l = 0; l < predictor_count; ++l) {
                summary.weighted_outer[k][l] += weight * row.covariates[k]
                    * row.covariates[l];
            }
        }
    }
    if (summary.risk_sum > 0.0) {
        for (std::size_t k = 0; k < predictor_count; ++k) {
            summary.weighted_mean[k] /= summary.risk_sum;
        }
    }
    return summary;
}

std::string covariate_term(
    std::size_t index, const std::vector<std::string>& labels)
{
    return labels.empty() ? "X" + std::to_string(index + 1) : labels[index];
}

}  // namespace

CoxCountingProcessResult fit_cox_counting_process(
    const std::vector<CoxCountingProcessInterval>& intervals,
    const CoxCountingProcessOptions& options)
{
    CoxCountingProcessResult result;
    result.ties_method = options.ties_method;
    result.robust_variance = options.robust_variance;
    result.evidence_type = "formula_reference";
    result.algorithm_id = "cox_counting_process";

    if (intervals.size() < 2) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "invalid_cp_shape",
                       "Cox 计数过程至少需要 2 个区间行。");
        return result;
    }
    if (options.ties_method != "efron" && options.ties_method != "breslow") {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "invalid_cp_ties",
                       "ties_method 必须为 efron 或 breslow。");
        return result;
    }
    if (!(options.confidence_level > 0.0 && options.confidence_level < 1.0)
        || !(options.tolerance > 0.0) || options.max_iterations == 0) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "invalid_cp_options",
                       "置信水平、收敛容差和最大迭代次数必须有效。");
        return result;
    }

    std::vector<IntervalRow> rows;
    rows.reserve(intervals.size());
    std::map<std::string, std::size_t> subject_ids;
    const std::size_t predictor_count = intervals.front().covariates.size();
    if (predictor_count == 0) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "invalid_cp_covariates",
                       "Cox 计数过程至少需要一个协变量。");
        return result;
    }
    if (!options.covariate_labels.empty()
        && options.covariate_labels.size() != predictor_count) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "invalid_cp_labels",
                       "协变量标签数量必须与协变量列数一致。");
        return result;
    }

    for (std::size_t index = 0; index < intervals.size(); ++index) {
        const auto& interval = intervals[index];
        if (!std::isfinite(interval.start) || !std::isfinite(interval.end)
            || interval.start < 0.0 || interval.end <= interval.start) {
            add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                           "invalid_cp_interval",
                           "区间必须满足 0 ≤ Start < End 且为有限数值。");
            return result;
        }
        if (interval.covariates.size() != predictor_count) {
            add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                           "ragged_cp_covariates",
                           "每行协变量必须具有相同列数。");
            return result;
        }
        for (double value : interval.covariates) {
            if (!std::isfinite(value)) {
                add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                               "invalid_cp_covariate",
                               "协变量必须全部为有限数值。");
                return result;
            }
        }
        IntervalRow row;
        row.start = interval.start;
        row.end = interval.end;
        row.event = interval.event;
        row.case_id = interval.case_id.empty()
            ? "S" + std::to_string(index + 1) : interval.case_id;
        row.covariates = interval.covariates;
        row.source_row = interval.source_row;
        row.original_index = index;
        subject_ids[row.case_id]++;
        rows.push_back(std::move(row));
        result.source_rows.push_back(interval.source_row);
    }

    result.interval_count = rows.size();
    result.subject_count = subject_ids.size();
    result.events = static_cast<std::size_t>(std::count_if(
        rows.cbegin(), rows.cend(), [](const IntervalRow& row) { return row.event; }));
    result.censored = rows.size() - result.events;
    if (result.events == 0) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "cp_no_events",
                       "Cox 计数过程至少需要一次失效事件。");
        return result;
    }
    if (rows.size() <= predictor_count) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "insufficient_cp_degrees_of_freedom",
                       "Cox 计数过程需要多于协变量数量的区间。");
        return result;
    }

    std::sort(rows.begin(), rows.end(), [](const IntervalRow& left, const IntervalRow& right) {
        if (left.end != right.end) {
            return left.end < right.end;
        }
        return left.event && !right.event;
    });

    std::vector<IntervalRow> subject_order = rows;
    std::sort(subject_order.begin(), subject_order.end(), [](const IntervalRow& left,
                                                              const IntervalRow& right) {
        if (left.case_id != right.case_id) {
            return left.case_id < right.case_id;
        }
        if (left.start != right.start) {
            return left.start < right.start;
        }
        return left.end < right.end;
    });
    for (std::size_t index = 1; index < subject_order.size(); ++index) {
        const auto& previous = subject_order[index - 1];
        const auto& current = subject_order[index];
        if (previous.case_id == current.case_id && current.start < previous.end) {
            add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                           "cp_overlapping_intervals",
                           "同一 case_id 的计数过程区间不能重叠。重叠会导致风险集重复计入同一受试者。");
            return result;
        }
    }

    auto for_each_event_group = [&](const auto& callback) {
        std::size_t begin = 0;
        while (begin < rows.size()) {
            while (begin < rows.size() && !rows[begin].event) {
                ++begin;
            }
            if (begin == rows.size()) {
                break;
            }
            const double time = rows[begin].end;
            std::size_t end = begin;
            while (end < rows.size() && rows[end].event && rows[end].end == time) {
                ++end;
            }
            callback(begin, end, time);
            begin = end;
        }
    };

    std::vector<double> beta(predictor_count, 0.0);
    bool converged = false;
    bool information_regularized = false;
    for (std::size_t iteration = 0; iteration < options.max_iterations; ++iteration) {
        std::vector<double> score(predictor_count, 0.0);
        Matrix information(predictor_count, std::vector<double>(predictor_count, 0.0));

        bool valid_risk = true;
        for_each_event_group([&](std::size_t begin, std::size_t end, double event_time) {
            const RiskSetSummary risk = summarize_risk_set(
                rows, beta, event_time, predictor_count);
            const RiskSetSummary event_risk = summarize_risk_set(
                rows, beta, event_time, predictor_count, true);
            if (!(risk.risk_sum > 0.0) || !std::isfinite(risk.risk_sum)
                || !(event_risk.risk_sum > 0.0)
                || !std::isfinite(event_risk.risk_sum)) {
                valid_risk = false;
                return;
            }
            const std::size_t event_count = end - begin;
            std::vector<double> event_sum(predictor_count, 0.0);
            for (std::size_t i = begin; i < end; ++i) {
                for (std::size_t k = 0; k < predictor_count; ++k) {
                    event_sum[k] += rows[i].covariates[k];
                }
            }
            const std::size_t tie_steps = options.ties_method == "efron"
                ? event_count : 1;
            const double step_weight = options.ties_method == "efron"
                ? 1.0 : static_cast<double>(event_count);
            for (std::size_t tie = 0; tie < tie_steps; ++tie) {
                const double fraction = options.ties_method == "efron"
                    ? static_cast<double>(tie) / static_cast<double>(event_count) : 0.0;
                const double denominator = risk.risk_sum - fraction * event_risk.risk_sum;
                if (!(denominator > 0.0) || !std::isfinite(denominator)) {
                    valid_risk = false;
                    return;
                }
                std::vector<double> mean(predictor_count, 0.0);
                for (std::size_t k = 0; k < predictor_count; ++k) {
                    mean[k] = (risk.weighted_mean[k] * risk.risk_sum
                               - fraction * event_risk.weighted_mean[k] * event_risk.risk_sum)
                        / denominator;
                    score[k] += event_sum[k] / static_cast<double>(tie_steps)
                        - step_weight * mean[k];
                    for (std::size_t l = 0; l < predictor_count; ++l) {
                        const double second_moment =
                            (risk.weighted_outer[k][l]
                             - fraction * event_risk.weighted_outer[k][l]) / denominator;
                        information[k][l] += step_weight * (second_moment - mean[k] * mean[l]);
                    }
                }
            }
        });
        if (!valid_risk) {
            add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                           "cp_singular_risk_set",
                           "事件时刻风险集为空或非有限。");
            return result;
        }

        Matrix inverse;
        if (!invert_matrix(information, inverse)) {
            if (!invert_matrix(information, inverse, 1.0e-8)) {
                add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                               "cp_singular_information",
                               "Cox 计数过程信息矩阵不可逆。");
                return result;
            }
            information_regularized = true;
        }
        std::vector<double> step(predictor_count, 0.0);
        double maximum_step = 0.0;
        for (std::size_t k = 0; k < predictor_count; ++k) {
            for (std::size_t l = 0; l < predictor_count; ++l) {
                step[k] += inverse[k][l] * score[l];
            }
            maximum_step = std::max(maximum_step, std::abs(step[k]));
        }
        for (std::size_t k = 0; k < predictor_count; ++k) {
            beta[k] += step[k];
        }
        if (maximum_step < options.tolerance) {
            converged = true;
            break;
        }
    }

    result.converged = converged;

    double loglik = 0.0;
    for_each_event_group([&](std::size_t begin, std::size_t end, double event_time) {
        const RiskSetSummary risk = summarize_risk_set(rows, beta, event_time, predictor_count);
        const RiskSetSummary event_risk = summarize_risk_set(
            rows, beta, event_time, predictor_count, true);
        if (!(risk.risk_sum > 0.0) || !(event_risk.risk_sum > 0.0)) {
            loglik = std::numeric_limits<double>::quiet_NaN();
            return;
        }
        double event_lp = 0.0;
        for (std::size_t i = begin; i < end; ++i) {
            event_lp += linear_predictor(rows[i].covariates, beta);
        }
        const std::size_t event_count = end - begin;
        if (options.ties_method == "breslow") {
            loglik += event_lp - static_cast<double>(event_count) * std::log(risk.risk_sum);
            return;
        }
        for (std::size_t tie = 0; tie < event_count; ++tie) {
            const double fraction = static_cast<double>(tie)
                / static_cast<double>(event_count);
            const double denominator = risk.risk_sum - fraction * event_risk.risk_sum;
            if (!(denominator > 0.0) || !std::isfinite(denominator)) {
                loglik = std::numeric_limits<double>::quiet_NaN();
                return;
            }
            loglik -= std::log(denominator);
        }
        loglik += event_lp;
    });
    result.log_likelihood = loglik;

    std::vector<double> final_score(predictor_count, 0.0);
    Matrix final_information(predictor_count, std::vector<double>(predictor_count, 0.0));
    std::vector<std::vector<double>> event_residuals;
    std::vector<std::string> event_case_ids;

    bool valid_final = true;
    for_each_event_group([&](std::size_t begin, std::size_t end, double event_time) {
        const RiskSetSummary risk = summarize_risk_set(rows, beta, event_time, predictor_count);
        const RiskSetSummary event_risk = summarize_risk_set(
            rows, beta, event_time, predictor_count, true);
        if (!(risk.risk_sum > 0.0) || !(event_risk.risk_sum > 0.0)) {
            valid_final = false;
            return;
        }
        const std::size_t event_count = end - begin;
        const std::size_t tie_steps = options.ties_method == "efron" ? event_count : 1;
        const double step_weight = options.ties_method == "efron"
            ? 1.0 : static_cast<double>(event_count);
        std::vector<std::vector<double>> means;
        means.reserve(tie_steps);
        for (std::size_t tie = 0; tie < tie_steps; ++tie) {
            const double fraction = options.ties_method == "efron"
                ? static_cast<double>(tie) / static_cast<double>(event_count) : 0.0;
            const double denominator = risk.risk_sum - fraction * event_risk.risk_sum;
            if (!(denominator > 0.0) || !std::isfinite(denominator)) {
                valid_final = false;
                return;
            }
            std::vector<double> mean(predictor_count, 0.0);
            for (std::size_t k = 0; k < predictor_count; ++k) {
                mean[k] = (risk.weighted_mean[k] * risk.risk_sum
                           - fraction * event_risk.weighted_mean[k] * event_risk.risk_sum)
                    / denominator;
                final_score[k] -= step_weight * mean[k];
                for (std::size_t l = 0; l < predictor_count; ++l) {
                    const double second_moment =
                        (risk.weighted_outer[k][l]
                         - fraction * event_risk.weighted_outer[k][l]) / denominator;
                    final_information[k][l] += step_weight * (second_moment - mean[k] * mean[l]);
                }
            }
            means.push_back(std::move(mean));
        }
        for (std::size_t i = begin; i < end; ++i) {
            const std::size_t mean_index = options.ties_method == "efron" ? i - begin : 0;
            std::vector<double> residual(predictor_count, 0.0);
            for (std::size_t k = 0; k < predictor_count; ++k) {
                residual[k] = rows[i].covariates[k] - means[mean_index][k];
                final_score[k] += rows[i].covariates[k];
            }
            event_residuals.push_back(std::move(residual));
            event_case_ids.push_back(rows[i].case_id);
        }
    });
    if (!valid_final) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "cp_singular_information",
                       "收敛后无法计算 Cox 系数标准误。");
        return result;
    }

    Matrix covariance;
    if (!invert_matrix(final_information, covariance)) {
        if (!invert_matrix(final_information, covariance, 1.0e-8)) {
            add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                           "cp_singular_information",
                           "无法求 Cox 信息矩阵逆以计算标准误。");
            return result;
        }
        information_regularized = true;
    }

    if (options.robust_variance && !event_residuals.empty()) {
        std::map<std::string, std::vector<double>> cluster_scores;
        for (std::size_t index = 0; index < event_residuals.size(); ++index) {
            auto& cluster = cluster_scores[event_case_ids[index]];
            if (cluster.empty()) {
                cluster.assign(predictor_count, 0.0);
            }
            for (std::size_t k = 0; k < predictor_count; ++k) {
                cluster[k] += event_residuals[index][k];
            }
        }
        Matrix meat(predictor_count, std::vector<double>(predictor_count, 0.0));
        for (const auto& entry : cluster_scores) {
            for (std::size_t k = 0; k < predictor_count; ++k) {
                for (std::size_t l = 0; l < predictor_count; ++l) {
                    meat[k][l] += entry.second[k] * entry.second[l];
                }
            }
        }
        Matrix sandwich(predictor_count, std::vector<double>(predictor_count, 0.0));
        for (std::size_t k = 0; k < predictor_count; ++k) {
            for (std::size_t l = 0; l < predictor_count; ++l) {
                for (std::size_t a = 0; a < predictor_count; ++a) {
                    for (std::size_t b = 0; b < predictor_count; ++b) {
                        sandwich[k][l] += covariance[k][a] * meat[a][b] * covariance[b][l];
                    }
                }
            }
        }
        covariance = std::move(sandwich);
    }

    const double critical = normal_quantile(0.5 + options.confidence_level / 2.0);
    result.coefficients.reserve(predictor_count);
    for (std::size_t index = 0; index < predictor_count; ++index) {
        CoxRegressionCoefficient coefficient;
        coefficient.term = covariate_term(index, options.covariate_labels);
        coefficient.beta = beta[index];
        coefficient.standard_error = std::sqrt(std::max(0.0, covariance[index][index]));
        coefficient.z_statistic = coefficient.standard_error > 0.0
            ? coefficient.beta / coefficient.standard_error : 0.0;
        coefficient.p_value = two_sided_normal_p(coefficient.z_statistic);
        coefficient.hazard_ratio = std::exp(std::clamp(coefficient.beta, -700.0, 700.0));
        coefficient.confidence_lower = std::exp(
            std::clamp(coefficient.beta - critical * coefficient.standard_error,
                       -700.0, 700.0));
        coefficient.confidence_upper = std::exp(
            std::clamp(coefficient.beta + critical * coefficient.standard_error,
                       -700.0, 700.0));
        result.coefficients.push_back(coefficient);
    }

    if (!converged) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::warning,
                       "cp_not_converged",
                       "Cox 计数过程 Newton–Raphson 未在最大迭代次数内收敛。");
    }
    add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::info,
                   "cp_scope",
                   "Cox 计数过程（Efron ties + Lin–Wei 稳健 VC 窄化）；"
                   "formula_reference ≠ Minitab golden。");
    if (information_regularized) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::warning,
                       "cp_information_regularized",
                       "信息矩阵接近奇异，系数或标准误使用了显式微小正则化；请检查完全/准完全分离。");
    }
    add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::warning,
                   "assumption_not_verified",
                   "比例风险与区间不重叠未全面验证；HR 为相对风险证据。");
    return result;
}

}  // namespace datalab::domain::statistics
