#include "domain/statistics/mixed_effects_reml.h"

#include "domain/statistics/hypothesis_tests.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>
#include <set>

namespace datalab::domain::statistics {
namespace {

using Matrix = std::vector<std::vector<double>>;

void add_diagnostic(
    std::vector<DiagnosticMessage>& diagnostics,
    DiagnosticMessage::Severity severity,
    const char* code,
    const std::string& message)
{
    diagnostics.push_back({severity, std::string{code}, message, {}});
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
        for (std::size_t row = col + 1; row < n; ++row) {
            if (std::abs(matrix[row][col]) > std::abs(matrix[pivot][col])) {
                pivot = row;
            }
        }
        if (std::abs(matrix[pivot][col]) < 1.0e-12) {
            return false;
        }
        std::swap(matrix[pivot], matrix[col]);
        std::swap(inverse[pivot], inverse[col]);
        const double div = matrix[col][col];
        for (std::size_t j = 0; j < n; ++j) {
            matrix[col][j] /= div;
            inverse[col][j] /= div;
        }
        for (std::size_t row = 0; row < n; ++row) {
            if (row == col) {
                continue;
            }
            const double factor = matrix[row][col];
            for (std::size_t j = 0; j < n; ++j) {
                matrix[row][j] -= factor * matrix[col][j];
                inverse[row][j] -= factor * inverse[col][j];
            }
        }
    }
    return true;
}

Matrix build_fixed_design(
    const std::vector<std::string>& fixed_a,
    const std::vector<std::string>& fixed_b,
    const std::vector<double>& covariate,
    std::vector<std::string>& term_labels)
{
    const std::size_t n = fixed_a.empty() ? 0 : fixed_a.size();
    std::set<std::string> la;
    std::set<std::string> lb;
    for (std::size_t i = 0; i < n; ++i) {
        if (!fixed_a.empty()) {
            la.insert(fixed_a[i]);
        }
        if (!fixed_b.empty() && i < fixed_b.size()) {
            lb.insert(fixed_b[i]);
        }
    }
    std::vector<std::string> levels_a(la.cbegin(), la.cend());
    std::vector<std::string> levels_b(lb.cbegin(), lb.cend());
    std::sort(levels_a.begin(), levels_a.end());
    std::sort(levels_b.begin(), levels_b.end());

    term_labels.clear();
    term_labels.push_back("Intercept");
    std::size_t k = 1;
    for (std::size_t i = 1; i < levels_a.size(); ++i) {
        term_labels.push_back("FA[" + levels_a[i] + "]");
        ++k;
    }
    for (std::size_t i = 1; i < levels_b.size(); ++i) {
        term_labels.push_back("FB[" + levels_b[i] + "]");
        ++k;
    }
    if (!covariate.empty()) {
        term_labels.push_back("Covariate");
        ++k;
    }
    (void)k;

    Matrix X(n, std::vector<double>(term_labels.size(), 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        X[i][0] = 1.0;
        for (std::size_t j = 1; j < levels_a.size(); ++j) {
            if (!fixed_a.empty() && fixed_a[i] == levels_a[j]) {
                X[i][j] = 1.0;
            }
        }
        const std::size_t base_b = levels_a.size();
        for (std::size_t j = 1; j < levels_b.size(); ++j) {
            if (i < fixed_b.size() && fixed_b[i] == levels_b[j]) {
                X[i][base_b + j - 1] = 1.0;
            }
        }
        if (!covariate.empty() && i < covariate.size()) {
            X[i][term_labels.size() - 1] = covariate[i];
        }
    }
    return X;
}

bool cholesky_decompose(const Matrix& a, Matrix& lower, double& log_det)
{
    const std::size_t n = a.size();
    if (n == 0 || a.front().size() != n) {
        return false;
    }
    lower.assign(n, std::vector<double>(n, 0.0));
    log_det = 0.0;
    for (std::size_t row = 0; row < n; ++row) {
        for (std::size_t col = 0; col <= row; ++col) {
            long double item = static_cast<long double>(a[row][col]);
            for (std::size_t k = 0; k < col; ++k) {
                item -= static_cast<long double>(lower[row][k])
                    * static_cast<long double>(lower[col][k]);
            }
            if (row == col) {
                if (!(item > 1.0e-14L) || !std::isfinite(static_cast<double>(item))) {
                    return false;
                }
                const double diag = std::sqrt(static_cast<double>(item));
                lower[row][col] = diag;
                log_det += 2.0 * std::log(diag);
            } else {
                lower[row][col] = static_cast<double>(item) / lower[col][col];
            }
        }
    }
    return true;
}

std::vector<double> forward_solve(const Matrix& lower, const std::vector<double>& rhs)
{
    const std::size_t n = lower.size();
    std::vector<double> sol(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        long double val = static_cast<long double>(rhs[i]);
        for (std::size_t k = 0; k < i; ++k) {
            val -= static_cast<long double>(lower[i][k]) * static_cast<long double>(sol[k]);
        }
        sol[i] = static_cast<double>(val) / lower[i][i];
    }
    return sol;
}

std::vector<double> backward_solve_transpose(const Matrix& lower, const std::vector<double>& rhs)
{
    const std::size_t n = lower.size();
    std::vector<double> sol(n, 0.0);
    for (std::size_t i = n; i-- > 0;) {
        long double val = static_cast<long double>(rhs[i]);
        for (std::size_t k = i + 1; k < n; ++k) {
            val -= static_cast<long double>(lower[k][i]) * static_cast<long double>(sol[k]);
        }
        sol[i] = static_cast<double>(val) / lower[i][i];
    }
    return sol;
}

bool invert_spd_from_cholesky(const Matrix& lower, Matrix& inverse)
{
    const std::size_t n = lower.size();
    inverse.assign(n, std::vector<double>(n, 0.0));
    for (std::size_t col = 0; col < n; ++col) {
        std::vector<double> e(n, 0.0);
        e[col] = 1.0;
        const std::vector<double> y_vec = forward_solve(lower, e);
        const std::vector<double> x_vec = backward_solve_transpose(lower, y_vec);
        for (std::size_t row = 0; row < n; ++row) {
            if (!std::isfinite(x_vec[row])) {
                return false;
            }
            inverse[row][col] = x_vec[row];
        }
    }
    return true;
}

struct WoodburyRemlSummary {
    bool ok = false;
    double log_likelihood = -1.0e30;
    Matrix xtv_inv_x_inv;
    std::vector<double> beta;
};

// Woodbury 恒等式 + q×q Cholesky 分解：
//   V = σ² (I_n + B Bᵀ)，A = I_q + BᵀB = L Lᵀ（q 仅为随机因子水平总数，远小于 N），
//   ln|V| = n ln(σ²) + 2 Σ ln(L_jj)，
//   Wᵀ V⁻¹ W = σ⁻² (WᵀW - (L⁻¹ Bᵀ W)ᵀ (L⁻¹ Bᵀ W))。
// 复杂度由 O(N³) 降至 O(N p² + q³)，且 σ_u² = 0 边界处 A = I_q 恒正定无除零。
WoodburyRemlSummary evaluate_reml_woodbury(
    double sigma2,
    double sigma_u1_2,
    double sigma_u2_2,
    const std::vector<double>& y,
    const Matrix& X,
    const std::vector<std::size_t>& group1_index,
    std::size_t q1,
    const std::vector<std::size_t>& group2_index,
    std::size_t q2,
    bool dual_random,
    bool compute_gls_details)
{
    WoodburyRemlSummary out;
    const std::size_t n = y.size();
    const std::size_t p = X.empty() ? 0 : X.front().size();
    if (n == 0 || p == 0 || !(sigma2 > 0.0) || sigma_u1_2 < 0.0
        || (dual_random && sigma_u2_2 < 0.0)
        || !std::isfinite(sigma2) || !std::isfinite(sigma_u1_2)
        || (dual_random && !std::isfinite(sigma_u2_2))) {
        return out;
    }

    const std::size_t q = dual_random ? (q1 + q2) : q1;
    const double s1 = std::sqrt(sigma_u1_2 / sigma2);
    const double s2 = dual_random ? std::sqrt(sigma_u2_2 / sigma2) : 0.0;
    const double s1_sq = sigma_u1_2 / sigma2;
    const double s2_sq = dual_random ? (sigma_u2_2 / sigma2) : 0.0;
    const double s12 = s1 * s2;

    Matrix a(q, std::vector<double>(q, 0.0));
    for (std::size_t j = 0; j < q; ++j) {
        a[j][j] = 1.0;
    }
    Matrix btx(q, std::vector<double>(p, 0.0));
    std::vector<double> bty(q, 0.0);
    Matrix xtx(p, std::vector<double>(p, 0.0));
    std::vector<double> xty(p, 0.0);
    double yty = 0.0;

    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t g1 = group1_index[i];
        a[g1][g1] += s1_sq;
        bty[g1] += s1 * y[i];
        for (std::size_t c = 0; c < p; ++c) {
            btx[g1][c] += s1 * X[i][c];
        }
        if (dual_random) {
            const std::size_t g2 = q1 + group2_index[i];
            a[g2][g2] += s2_sq;
            a[g1][g2] += s12;
            a[g2][g1] += s12;
            bty[g2] += s2 * y[i];
            for (std::size_t c = 0; c < p; ++c) {
                btx[g2][c] += s2 * X[i][c];
            }
        }
        yty += y[i] * y[i];
        for (std::size_t c = 0; c < p; ++c) {
            xty[c] += X[i][c] * y[i];
            for (std::size_t d = c; d < p; ++d) {
                xtx[c][d] += X[i][c] * X[i][d];
            }
        }
    }
    for (std::size_t c = 0; c < p; ++c) {
        for (std::size_t d = 0; d < c; ++d) {
            xtx[c][d] = xtx[d][c];
        }
    }

    Matrix l_a;
    double log_det_a = 0.0;
    if (!cholesky_decompose(a, l_a, log_det_a)) {
        return out;
    }

    const std::vector<double> u_y = forward_solve(l_a, bty);
    Matrix u_x(p, std::vector<double>(q, 0.0));
    for (std::size_t c = 0; c < p; ++c) {
        std::vector<double> col(q, 0.0);
        for (std::size_t j = 0; j < q; ++j) {
            col[j] = btx[j][c];
        }
        u_x[c] = forward_solve(l_a, col);
    }

    const double inv_s2 = 1.0 / sigma2;
    Matrix xtv_inv_x(p, std::vector<double>(p, 0.0));
    std::vector<double> xtv_inv_y(p, 0.0);
    double ytv_inv_y = yty;
    for (std::size_t j = 0; j < q; ++j) {
        ytv_inv_y -= u_y[j] * u_y[j];
    }
    ytv_inv_y *= inv_s2;

    for (std::size_t c = 0; c < p; ++c) {
        double dot_y = xty[c];
        for (std::size_t j = 0; j < q; ++j) {
            dot_y -= u_x[c][j] * u_y[j];
        }
        xtv_inv_y[c] = dot_y * inv_s2;
        for (std::size_t d = c; d < p; ++d) {
            double dot_x = xtx[c][d];
            for (std::size_t j = 0; j < q; ++j) {
                dot_x -= u_x[c][j] * u_x[d][j];
            }
            const double val = dot_x * inv_s2;
            xtv_inv_x[c][d] = val;
            xtv_inv_x[d][c] = val;
        }
    }

    Matrix l_x;
    double log_det_x = 0.0;
    if (!cholesky_decompose(xtv_inv_x, l_x, log_det_x)) {
        return out;
    }

    const std::vector<double> z_beta = forward_solve(l_x, xtv_inv_y);
    double beta_quad = 0.0;
    for (double v : z_beta) {
        beta_quad += v * v;
    }
    const double quad = std::max(0.0, ytv_inv_y - beta_quad);
    const double log_det_v = static_cast<double>(n) * std::log(sigma2) + log_det_a;
    out.log_likelihood = -0.5 * (
        static_cast<double>(n - p) * std::log(2.0 * 3.14159265358979323846)
        + log_det_v + quad + log_det_x);
    if (!std::isfinite(out.log_likelihood)) {
        out.log_likelihood = -1.0e30;
        return out;
    }

    if (compute_gls_details) {
        out.beta = backward_solve_transpose(l_x, z_beta);
        if (!invert_spd_from_cholesky(l_x, out.xtv_inv_x_inv)) {
            return out;
        }
    }
    out.ok = true;
    return out;
}

double reml_log_likelihood(
    double sigma2,
    double sigma_u2,
    const std::vector<double>& y,
    const Matrix& X,
    const std::vector<std::size_t>& group_index,
    std::size_t group_count)
{
    const auto summary = evaluate_reml_woodbury(
        sigma2, sigma_u2, 0.0, y, X, group_index, group_count,
        group_index, 0, false, false);
    return summary.ok ? summary.log_likelihood : -1.0e30;
}

double reml_log_likelihood_dual(
    double sigma2,
    double sigma_u1_2,
    double sigma_u2_2,
    const std::vector<double>& y,
    const Matrix& X,
    const std::vector<std::size_t>& group1_index,
    std::size_t group1_count,
    const std::vector<std::size_t>& group2_index,
    std::size_t group2_count)
{
    const auto summary = evaluate_reml_woodbury(
        sigma2, sigma_u1_2, sigma_u2_2, y, X, group1_index, group1_count,
        group2_index, group2_count, true, false);
    return summary.ok ? summary.log_likelihood : -1.0e30;
}

std::map<std::string, std::size_t> build_group_map(const std::vector<std::string>& factor)
{
    std::map<std::string, std::size_t> group_map;
    for (const auto& g : factor) {
        if (!group_map.count(g)) {
            group_map[g] = group_map.size();
        }
    }
    return group_map;
}

std::vector<std::size_t> build_group_index(
    const std::vector<std::string>& factor,
    const std::map<std::string, std::size_t>& group_map)
{
    std::vector<std::size_t> group_index;
    group_index.reserve(factor.size());
    for (const auto& g : factor) {
        group_index.push_back(group_map.at(g));
    }
    return group_index;
}

struct VarianceOptimizationResult {
    std::vector<double> variances;
    bool converged = false;
};

VarianceOptimizationResult optimize_reml_newton(
    const std::vector<double>& initial,
    const std::function<double(const std::vector<double>&)>& objective)
{
    std::vector<double> log_variances;
    log_variances.reserve(initial.size());
    for (double value : initial) {
        log_variances.push_back(std::log(std::max(1.0e-8, value)));
    }
    double current = objective(log_variances);
    if (!std::isfinite(current)) {
        return {initial, false};
    }
    for (int iteration = 0; iteration < 40; ++iteration) {
        constexpr double h = 0.01;
        std::vector<double> gradient(log_variances.size(), 0.0);
        std::vector<double> curvature(log_variances.size(), 0.0);
        for (std::size_t index = 0; index < log_variances.size(); ++index) {
            auto plus = log_variances;
            auto minus = log_variances;
            plus[index] += h;
            minus[index] -= h;
            const double f_plus = objective(plus);
            const double f_minus = objective(minus);
            if (!std::isfinite(f_plus) || !std::isfinite(f_minus)) {
                return {initial, false};
            }
            gradient[index] = (f_plus - f_minus) / (2.0 * h);
            curvature[index] = (f_plus - 2.0 * current + f_minus) / (h * h);
        }
        double maximum_step = 0.0;
        std::vector<double> direction(log_variances.size(), 0.0);
        for (std::size_t index = 0; index < log_variances.size(); ++index) {
            const double denominator = curvature[index] < -1.0e-8
                ? -curvature[index] : 1.0;
            direction[index] = std::clamp(gradient[index] / denominator, -1.0, 1.0);
            maximum_step = std::max(maximum_step, std::abs(direction[index]));
        }
        if (maximum_step < 1.0e-5) {
            std::vector<double> variances;
            for (double value : log_variances) variances.push_back(std::exp(value));
            return {variances, true};
        }
        bool improved = false;
        double step_scale = 1.0;
        while (step_scale >= 1.0 / 64.0) {
            auto candidate = log_variances;
            for (std::size_t index = 0; index < candidate.size(); ++index) {
                candidate[index] += step_scale * direction[index];
            }
            const double candidate_value = objective(candidate);
            if (std::isfinite(candidate_value) && candidate_value > current) {
                log_variances = std::move(candidate);
                current = candidate_value;
                improved = true;
                break;
            }
            step_scale *= 0.5;
        }
        if (!improved) {
            std::vector<double> variances;
            for (double value : log_variances) variances.push_back(std::exp(value));
            return {variances, false};
        }
    }
    std::vector<double> variances;
    for (double value : log_variances) variances.push_back(std::exp(value));
    return {variances, false};
}

}  // namespace

MixedEffectsRemlResult mixed_effects_reml_analyze(
    const std::vector<double>& response,
    const std::vector<std::string>& random_factor,
    const std::vector<std::string>& fixed_a,
    const std::vector<std::string>& fixed_b,
    const std::vector<double>& covariate,
    const std::vector<std::size_t>& source_rows,
    const std::vector<std::string>& random_factor_b,
    const MixedEffectsRemlOptions& options)
{
    MixedEffectsRemlResult result;
    if (options.reml_method != "newton" && options.reml_method != "grid") {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "invalid_reml_method", "REML method 必须为 newton 或 grid。");
        return result;
    }
    const bool has_random_b = !random_factor_b.empty()
        && random_factor_b.size() == response.size();
    if (response.empty() || random_factor.empty()
        || response.size() != random_factor.size()) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "length_mismatch", "响应与随机因子列长度须一致。");
        return result;
    }
    if (has_random_b && random_factor_b.size() != response.size()) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "length_mismatch", "第二随机因子列长度须与响应一致。");
        return result;
    }

    std::vector<double> y;
    std::vector<std::string> rf;
    std::vector<std::string> rf_b;
    std::vector<std::string> fa;
    std::vector<std::string> fb;
    std::vector<double> cov;
    const bool has_fixed_a = !fixed_a.empty() && fixed_a.size() == response.size();
    const bool has_fixed_b = !fixed_b.empty() && fixed_b.size() == response.size();
    const bool has_cov = !covariate.empty() && covariate.size() == response.size();

    for (std::size_t i = 0; i < response.size(); ++i) {
        if (random_factor[i].empty() || !std::isfinite(response[i])) {
            continue;
        }
        if (has_random_b && random_factor_b[i].empty()) {
            continue;
        }
        if (has_fixed_a && fixed_a[i].empty()) {
            continue;
        }
        if (has_cov && !std::isfinite(covariate[i])) {
            continue;
        }
        y.push_back(response[i]);
        rf.push_back(random_factor[i]);
        if (has_random_b) {
            rf_b.push_back(random_factor_b[i]);
        }
        if (has_fixed_a) {
            fa.push_back(fixed_a[i]);
        } else {
            fa.push_back("All");
        }
        if (has_fixed_b) {
            fb.push_back(fixed_b[i]);
        }
        if (has_cov) {
            cov.push_back(covariate[i]);
        }
        const std::size_t source = i < source_rows.size() ? source_rows[i] : i;
        result.observation_source_rows.push_back(source);
    }

    result.observation_count = y.size();
    if (result.observation_count < 4) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "insufficient_observations", "有效观测不足。");
        return result;
    }

    const auto group_map = build_group_map(rf);
    const std::vector<std::size_t> group_index = build_group_index(rf, group_map);
    result.random_level_count = group_map.size();
    if (result.random_level_count < 2) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "insufficient_random_levels", "随机因子至少需要 2 个水平。");
        return result;
    }

    std::vector<std::size_t> group2_index;
    std::size_t random_b_level_count = 0;
    const bool dual_random = has_random_b && !rf_b.empty();
    if (dual_random) {
        const auto group2_map = build_group_map(rf_b);
        group2_index = build_group_index(rf_b, group2_map);
        random_b_level_count = group2_map.size();
        if (random_b_level_count < 2) {
            add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                           "insufficient_random_b_levels", "第二随机因子至少需要 2 个水平。");
            return result;
        }
        result.random_factor_count = 2;
        result.algorithm_id = "mixed_effects_reml_dual_variance";
    }

    std::vector<std::string> term_labels;
    const Matrix X = build_fixed_design(fa, fb, cov, term_labels);

    double sigma2 = 1.0;
    double sigma_u2 = 0.5;
    double sigma_u2_b = 0.25;
    bool converged = false;

    if (options.reml_method == "newton") {
        if (!dual_random) {
            const auto optimized = optimize_reml_newton(
                {sigma2, sigma_u2}, [&](const std::vector<double>& log_variances) {
                    return reml_log_likelihood(
                        std::exp(log_variances[0]), std::exp(log_variances[1]),
                        y, X, group_index, result.random_level_count);
                });
            sigma2 = optimized.variances[0];
            sigma_u2 = optimized.variances[1];
            converged = optimized.converged;
        } else {
            const auto optimized = optimize_reml_newton(
                {sigma2, sigma_u2, sigma_u2_b}, [&](const std::vector<double>& log_variances) {
                    return reml_log_likelihood_dual(
                        std::exp(log_variances[0]), std::exp(log_variances[1]),
                        std::exp(log_variances[2]), y, X, group_index,
                        result.random_level_count, group2_index, random_b_level_count);
                });
            sigma2 = optimized.variances[0];
            sigma_u2 = optimized.variances[1];
            sigma_u2_b = optimized.variances[2];
            converged = optimized.converged;
        }
    } else if (!dual_random) {
        double best_ll = reml_log_likelihood(sigma2, sigma_u2, y, X, group_index,
                                             result.random_level_count);
        for (int iter = 0; iter < 30; ++iter) {
            double best_local = best_ll;
            double best_s2 = sigma2;
            double best_su2 = sigma_u2;
            for (double ds2 : {-0.2, -0.1, 0.0, 0.1, 0.2}) {
                for (double dsu : {-0.2, -0.1, 0.0, 0.1, 0.2}) {
                    const double trial_s2 = std::max(1.0e-6, sigma2 * std::exp(ds2));
                    const double trial_su2 = std::max(0.0, sigma_u2 * std::exp(dsu));
                    const double ll = reml_log_likelihood(
                        trial_s2, trial_su2, y, X, group_index, result.random_level_count);
                    if (ll > best_local) {
                        best_local = ll;
                        best_s2 = trial_s2;
                        best_su2 = trial_su2;
                    }
                }
            }
            sigma2 = best_s2;
            sigma_u2 = best_su2;
            if (best_local - best_ll < 1.0e-4) {
                converged = true;
                break;
            }
            best_ll = best_local;
        }
    } else {
        double best_ll = reml_log_likelihood_dual(
            sigma2, sigma_u2, sigma_u2_b, y, X, group_index,
            result.random_level_count, group2_index, random_b_level_count);
        for (int iter = 0; iter < 40; ++iter) {
            double best_local = best_ll;
            double best_s2 = sigma2;
            double best_su1 = sigma_u2;
            double best_su2 = sigma_u2_b;
            for (double ds2 : {-0.2, -0.1, 0.0, 0.1, 0.2}) {
                for (double dsu1 : {-0.2, -0.1, 0.0, 0.1, 0.2}) {
                    for (double dsu2 : {-0.2, -0.1, 0.0, 0.1, 0.2}) {
                        const double trial_s2 = std::max(1.0e-6, sigma2 * std::exp(ds2));
                        const double trial_su1 = std::max(0.0, sigma_u2 * std::exp(dsu1));
                        const double trial_su2 = std::max(0.0, sigma_u2_b * std::exp(dsu2));
                        const double ll = reml_log_likelihood_dual(
                            trial_s2, trial_su1, trial_su2, y, X, group_index,
                            result.random_level_count, group2_index, random_b_level_count);
                        if (ll > best_local) {
                            best_local = ll;
                            best_s2 = trial_s2;
                            best_su1 = trial_su1;
                            best_su2 = trial_su2;
                        }
                    }
                }
            }
            sigma2 = best_s2;
            sigma_u2 = best_su1;
            sigma_u2_b = best_su2;
            if (best_local - best_ll < 1.0e-4) {
                converged = true;
                break;
            }
            best_ll = best_local;
        }
    }

    result.converged = converged;
    result.residual_variance = sigma2;
    result.random_variance = sigma_u2;
    result.random_variance_b = dual_random ? sigma_u2_b : 0.0;

    const std::size_t p = X.front().size();
    const WoodburyRemlSummary gls = evaluate_reml_woodbury(
        sigma2, sigma_u2, dual_random ? sigma_u2_b : 0.0,
        y, X, group_index, result.random_level_count,
        dual_random ? group2_index : group_index,
        dual_random ? random_b_level_count : 0,
        dual_random, true);
    if (!gls.ok || gls.beta.size() != p || gls.xtv_inv_x_inv.size() != p) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "singular_fixed_model", "固定效应模型奇异。");
        return result;
    }
    const Matrix& XtVinvX_inv = gls.xtv_inv_x_inv;
    const std::vector<double>& beta = gls.beta;

    const double total_var = sigma2 + sigma_u2 + (dual_random ? sigma_u2_b : 0.0);

    MixedEffectsVarianceRow residual_row;
    residual_row.source = "Residual";
    residual_row.variance_component = sigma2;
    residual_row.percent_contribution = total_var > 0.0 ? 100.0 * sigma2 / total_var : 0.0;
    result.variance_components.push_back(residual_row);

    MixedEffectsVarianceRow random_row;
    random_row.source = dual_random ? "Random Factor A" : "Random Factor";
    random_row.variance_component = sigma_u2;
    random_row.percent_contribution = total_var > 0.0 ? 100.0 * sigma_u2 / total_var : 0.0;
    result.variance_components.push_back(random_row);

    if (dual_random) {
        MixedEffectsVarianceRow random_b_row;
        random_b_row.source = "Random Factor B";
        random_b_row.variance_component = sigma_u2_b;
        random_b_row.percent_contribution =
            total_var > 0.0 ? 100.0 * sigma_u2_b / total_var : 0.0;
        result.variance_components.push_back(random_b_row);
    }

    for (std::size_t c = 0; c < p; ++c) {
        MixedEffectsFixedRow row;
        row.term = term_labels[c];
        row.coefficient = beta[c];
        row.standard_error = std::sqrt(std::max(0.0, XtVinvX_inv[c][c]));
        if (row.standard_error > 0.0) {
            row.t_statistic = row.coefficient / row.standard_error;
            const double t_abs = std::abs(row.t_statistic);
            row.p_value = std::erfc(t_abs / std::sqrt(2.0));
        }
        result.fixed_effects.push_back(row);
    }

    if (!result.converged) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::warning,
                       "reml_not_converged", "REML 迭代未完全收敛。");
    }

    return result;
}

}  // namespace datalab::domain::statistics
