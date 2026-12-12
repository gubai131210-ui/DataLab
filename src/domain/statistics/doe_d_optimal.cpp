#include "domain/statistics/doe_d_optimal.h"
#include "domain/statistics/analysis_cancellation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <utility>

namespace datalab::domain::statistics {
namespace {

using Matrix = std::vector<std::vector<double>>;

void add_diagnostic(
    std::vector<DiagnosticMessage>& diagnostics,
    DiagnosticMessage::Severity severity,
    const char* code,
    const char* message)
{
    diagnostics.push_back({severity, code, message});
}

std::size_t model_term_count(std::size_t factor_count, bool include_interactions)
{
    std::size_t terms = 1 + factor_count;
    if (include_interactions && factor_count >= 2) {
        terms += factor_count * (factor_count - 1) / 2;
    }
    return terms;
}

std::vector<double> model_row(const std::vector<int>& coded_levels, bool include_interactions)
{
    std::vector<double> row;
    row.push_back(1.0);
    for (const int level : coded_levels) {
        row.push_back(static_cast<double>(level));
    }
    if (include_interactions) {
        const std::size_t k = coded_levels.size();
        for (std::size_t i = 0; i < k; ++i) {
            for (std::size_t j = i + 1; j < k; ++j) {
                row.push_back(static_cast<double>(coded_levels[i] * coded_levels[j]));
            }
        }
    }
    return row;
}

Matrix transpose_multiply(const std::vector<std::vector<double>>& rows)
{
    const std::size_t n = rows.size();
    if (n == 0) {
        return {};
    }
    const std::size_t p = rows.front().size();
    Matrix xtx(p, std::vector<double>(p, 0.0));
    for (const auto& row : rows) {
        for (std::size_t i = 0; i < p; ++i) {
            for (std::size_t j = 0; j < p; ++j) {
                xtx[i][j] += row[i] * row[j];
            }
        }
    }
    return xtx;
}

bool invert_matrix(Matrix matrix, Matrix& inverse)
{
    const std::size_t n = matrix.size();
    if (n == 0) {
        return false;
    }
    inverse.assign(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        inverse[i][i] = 1.0;
    }
    for (std::size_t col = 0; col < n; ++col) {
        std::size_t pivot = col;
        double best = std::abs(matrix[col][col]);
        for (std::size_t row = col + 1; row < n; ++row) {
            const double value = std::abs(matrix[row][col]);
            if (value > best) {
                best = value;
                pivot = row;
            }
        }
        if (best < 1.0e-12) {
            return false;
        }
        if (pivot != col) {
            std::swap(matrix[col], matrix[pivot]);
            std::swap(inverse[col], inverse[pivot]);
        }
        const double scale = matrix[col][col];
        for (std::size_t j = 0; j < n; ++j) {
            matrix[col][j] /= scale;
            inverse[col][j] /= scale;
        }
        for (std::size_t row = 0; row < n; ++row) {
            if (row == col) {
                continue;
            }
            const double factor = matrix[row][col];
            if (factor == 0.0) {
                continue;
            }
            for (std::size_t j = 0; j < n; ++j) {
                matrix[row][j] -= factor * matrix[col][j];
                inverse[row][j] -= factor * inverse[col][j];
            }
        }
    }
    return true;
}

bool log_det_xtx(const Matrix& xtx, double& log_det)
{
    const std::size_t p = xtx.size();
    if (p == 0) {
        return false;
    }
    // X'X is symmetric positive semidefinite.  A Cholesky factorization
    // therefore gives log(det(X'X)) without tracking row-swap signs.  The
    // previous Gaussian-elimination implementation used log(-1) after a
    // pivot swap, which converted a valid design into NaN.
    if (xtx.front().size() != p) {
        return false;
    }
    Matrix lower(p, std::vector<double>(p, 0.0));
    log_det = 0.0;
    for (std::size_t row = 0; row < p; ++row) {
        for (std::size_t column = 0; column <= row; ++column) {
            double value = xtx[row][column];
            for (std::size_t k = 0; k < column; ++k) {
                value -= lower[row][k] * lower[column][k];
            }
            if (row == column) {
                if (!(value > 1.0e-12) || !std::isfinite(value)) {
                    return false;
                }
                lower[row][column] = std::sqrt(value);
                log_det += 2.0 * std::log(lower[row][column]);
            } else {
                if (!(lower[column][column] > 0.0)) {
                    return false;
                }
                lower[row][column] = value / lower[column][column];
            }
        }
    }
    return std::isfinite(log_det);
}

double quadratic_form(const std::vector<double>& x, const Matrix& inverse)
{
    double value = 0.0;
    const std::size_t p = x.size();
    for (std::size_t i = 0; i < p; ++i) {
        for (std::size_t j = 0; j < p; ++j) {
            value += x[i] * inverse[i][j] * x[j];
        }
    }
    return value;
}

double bilinear_form(
    const std::vector<double>& x,
    const Matrix& inverse,
    const std::vector<double>& y)
{
    double value = 0.0;
    const std::size_t p = x.size();
    for (std::size_t i = 0; i < p; ++i) {
        for (std::size_t j = 0; j < p; ++j) {
            value += x[i] * inverse[i][j] * y[j];
        }
    }
    return value;
}

double exchange_det_ratio(
    const std::vector<double>& row_in,
    const std::vector<double>& row_out,
    const Matrix& inverse)
{
    const double d_in = quadratic_form(row_in, inverse);
    const double d_out = quadratic_form(row_out, inverse);
    const double d_cross = bilinear_form(row_in, inverse, row_out);
    return (1.0 - d_in) * (1.0 + d_out) + d_cross * d_cross;
}

bool fedorov_exchange(
    std::vector<std::size_t>& selected,
    const std::vector<std::vector<double>>& candidate_rows,
    std::size_t& exchange_iterations,
    double& log_det)
{
    const std::size_t candidate_count = candidate_rows.size();
    bool improved = false;
    for (;;) {
        check_analysis_cancellation();
        std::vector<std::vector<double>> design_rows;
        design_rows.reserve(selected.size());
        for (const std::size_t index : selected) {
            design_rows.push_back(candidate_rows[index]);
        }
        Matrix xtx = transpose_multiply(design_rows);
        Matrix inverse;
        if (!invert_matrix(xtx, inverse)) {
            return false;
        }
        if (!log_det_xtx(xtx, log_det)) {
            return false;
        }

        double best_ratio = 1.0;
        std::size_t best_in = 0;
        std::size_t best_out = 0;
        bool found = false;

        for (std::size_t in_pos = 0; in_pos < selected.size(); ++in_pos) {
            const std::size_t in_index = selected[in_pos];
            for (std::size_t out_index = 0; out_index < candidate_count; ++out_index) {
                if (std::find(selected.cbegin(), selected.cend(), out_index) != selected.cend()) {
                    continue;
                }
                const double ratio = exchange_det_ratio(
                    candidate_rows[in_index], candidate_rows[out_index], inverse);
                if (ratio > best_ratio + 1.0e-12) {
                    best_ratio = ratio;
                    best_in = in_pos;
                    best_out = out_index;
                    found = true;
                }
            }
        }
        // 每次交换都让 |X'X| 严格变大，理论上必然停止。上限只防逆矩阵的舍入误差
        // 让两个设计来回交换；正常设计的交换次数远小于它。
        constexpr std::size_t kMaxExchangeIterations = 10'000;
        if (!found || exchange_iterations >= kMaxExchangeIterations) {
            break;
        }
        selected[best_in] = best_out;
        ++exchange_iterations;
        improved = true;
        log_det += std::log(best_ratio);
    }
    return improved || exchange_iterations == 0;
}

double coded_to_actual(double coded, double low, double high)
{
    return 0.5 * (high + low) + 0.5 * coded * (high - low);
}

}  // namespace

DoeDOptimalResult generate_d_optimal_design(const DoeDOptimalOptions& options)
{
    DoeDOptimalResult result;
    result.factors = options.factors;
    result.include_interactions = options.include_interactions;
    result.random_seed = options.random_seed;
    result.randomized = options.randomize;

    const std::size_t k = options.factors.size();
    if (k < 2 || k > 6) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "d_optimal_factor_count",
                       "D-optimal 需要 2～6 个 2 水平因子。");
        return result;
    }

    DoeDesignOptions factorial_options;
    factorial_options.factors = options.factors;
    const DoeFactorialDesign candidate_design = generate_2_level_factorial(factorial_options);
    if (candidate_design.runs.empty()) {
        result.diagnostics.insert(result.diagnostics.end(),
                                  candidate_design.diagnostics.cbegin(),
                                  candidate_design.diagnostics.cend());
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "d_optimal_candidate_empty", "2^k 候选集生成失败。");
        return result;
    }

    const std::size_t candidate_count = candidate_design.runs.size();
    const std::size_t terms = model_term_count(k, options.include_interactions);
    result.factor_count = k;
    result.candidate_count = candidate_count;
    result.model_term_count = terms;

    if (options.run_count < terms) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "d_optimal_run_count_low",
                       "运行数须不少于模型项数（截距+主效应+可选 2FI）。");
        return result;
    }
    if (options.run_count >= candidate_count) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "d_optimal_run_count_high",
                       "运行数须小于 2^k 全因子候选点数。");
        return result;
    }

    std::vector<std::vector<double>> candidate_rows;
    candidate_rows.reserve(candidate_count);
    for (const DoeRun& run : candidate_design.runs) {
        candidate_rows.push_back(model_row(run.coded_levels, options.include_interactions));
    }

    const std::size_t starts = std::max<std::size_t>(1, options.random_starts);
    std::mt19937_64 rng(options.random_seed);
    std::vector<std::size_t> best_selected;
    double best_log_det = -std::numeric_limits<double>::infinity();
    std::size_t best_iterations = 0;

    for (std::size_t start = 0; start < starts; ++start) {
        check_analysis_cancellation();
        std::vector<std::size_t> indices(candidate_count);
        std::iota(indices.begin(), indices.end(), 0);
        std::shuffle(indices.begin(), indices.end(), rng);
        std::vector<std::size_t> selected(indices.begin(),
                                          indices.begin()
                                              + static_cast<std::ptrdiff_t>(options.run_count));

        std::size_t iterations = 0;
        double log_det = 0.0;
        if (!fedorov_exchange(selected, candidate_rows, iterations, log_det)) {
            add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::warning,
                           "d_optimal_rank_degenerate",
                           "某随机起点模型矩阵秩退化，已跳过。");
            continue;
        }
        if (log_det > best_log_det) {
            best_log_det = log_det;
            best_selected = std::move(selected);
            best_iterations = iterations;
        }
    }

    if (best_selected.empty()) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "d_optimal_all_starts_failed",
                       "所有随机起点均秩退化；请减少模型项或调整运行数。");
        return result;
    }

    result.random_starts_used = starts;
    result.exchange_iterations = best_iterations;
    result.log_det = best_log_det;
    result.run_count = options.run_count;

    std::sort(best_selected.begin(), best_selected.end());
    std::size_t standard_order = 1;
    for (const std::size_t candidate_index : best_selected) {
        const DoeRun& candidate = candidate_design.runs[candidate_index];
        DoeDOptimalRun run;
        run.candidate_index = candidate_index;
        run.standard_order = standard_order++;
        run.run_order = run.standard_order;
        run.coded_levels = candidate.coded_levels;
        run.actual_levels.resize(k);
        for (std::size_t factor_index = 0; factor_index < k; ++factor_index) {
            const double low =
                factor_index < options.low_levels.size() ? options.low_levels[factor_index] : -1.0;
            const double high =
                factor_index < options.high_levels.size() ? options.high_levels[factor_index] : 1.0;
            run.actual_levels[factor_index] = coded_to_actual(
                static_cast<double>(candidate.coded_levels[factor_index]), low, high);
        }
        result.runs.push_back(std::move(run));
    }

    if (options.randomize && result.runs.size() > 1) {
        std::mt19937_64 order_rng(options.random_seed + 1);
        std::vector<std::size_t> order(result.runs.size());
        std::iota(order.begin(), order.end(), 0);
        std::shuffle(order.begin(), order.end(), order_rng);
        for (std::size_t index = 0; index < order.size(); ++index) {
            result.runs[order[index]].run_order = index + 1;
        }
    }

    return result;
}

}  // namespace datalab::domain::statistics
