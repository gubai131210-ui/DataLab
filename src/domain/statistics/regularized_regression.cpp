#include "domain/statistics/regularized_regression.h"

#include "domain/statistics/analysis_cancellation.h"
#include "domain/statistics/centered_scale.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <limits>
#include <set>
#include <numeric>
#include <random>
#include <stdexcept>
#include <utility>

namespace datalab::domain::statistics {
namespace {

using Vector = std::vector<long double>;
using Matrix = std::vector<Vector>;
using Rows = std::vector<std::vector<double>>;

double checked(long double value)
{
    if (!std::isfinite(static_cast<double>(value))) {
        throw std::runtime_error("计算超出数值范围，请检查异常值和数据单位。");
    }
    return static_cast<double>(value);
}

double ratio_for(const RegularizedRegressionConfiguration& cfg)
{
    if (!std::isfinite(cfg.penalty) || cfg.penalty <= 0) {
        throw std::runtime_error("正则化强度 λ 必须为有限正数。");
    }
    if (cfg.method == "ridge") {
        return 0;
    }
    if (cfg.method == "lasso") {
        return 1;
    }
    if (cfg.method == "elastic_net" && cfg.l1_ratio >= 0 && cfg.l1_ratio <= 1) {
        return cfg.l1_ratio;
    }
    throw std::runtime_error("请选择有效的方法，弹性网络的 L1 占比应在 0 至 1 之间。");
}

std::vector<std::size_t> split(std::size_t n, std::size_t k,
                               const std::vector<std::size_t>& batches)
{
    if (k < 2 || k > 20 || n < k || n < 3) {
        throw std::runtime_error("需要至少 3 行有效数据。折数须在 2 至 20 之间，且不超过有效行数。");
    }
    std::vector<std::size_t> fold(n);
    if (batches.empty()) {
        // Fixed shuffle, independent of X and y. Keep sizes within one row.
        std::mt19937_64 rng(20261215);
        for (std::size_t i = 0; i < n; ++i) {
            fold[i] = i % k;
            std::swap(fold[i], fold[rng() % (i + 1)]);
        }
        return fold;
    }
    if (batches.size() != n) {
        throw std::runtime_error("批次和响应行数不一致。");
    }
    std::map<std::size_t, std::size_t> ids;
    std::vector<std::size_t> sizes;
    for (std::size_t i = 0; i < n; ++i) {
        if (i % 4096 == 0) {
            check_analysis_cancellation();
        }
        const auto [it, inserted] = ids.emplace(batches[i], sizes.size());
        if (inserted) {
            sizes.push_back(0);
        }
        fold[i] = it->second;
        ++sizes[fold[i]];
    }
    if (sizes.size() < k) {
        throw std::runtime_error("有效批次数少于折数，请减少折数或补充独立批次。");
    }
    // Larger batches first, ties in first appearance order. Never split a batch.
    std::vector<std::size_t> order(sizes.size()), assignment(sizes.size()), load(k);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return sizes[a] > sizes[b]; });
    for (const auto group : order) {
        const auto target = std::min_element(load.begin(), load.end());
        assignment[group] = static_cast<std::size_t>(target - load.begin());
        *target += sizes[group];
    }
    for (auto& index : fold) {
        index = assignment[index];
    }
    return fold;
}

// Solve (Z'Z/n + lambda I)b = Z'y/n. An exactly repeated column is allowed.
Vector ridge_solve(Matrix a, Vector b)
{
    for (std::size_t i = 0; i < a.size(); ++i) {
        check_analysis_cancellation();
        for (std::size_t j = 0; j <= i; ++j) {
            auto& entry = a[i][j];
            entry -= std::inner_product(a[i].begin(), a[i].begin() + j, a[j].begin(), 0.0L);
            if (j == i) {
                if (!(entry > 0)) {
                    throw std::runtime_error("岭回归分解失败，请增大 λ 或检查重复列。");
                }
                entry = std::sqrt(entry);
            } else {
                entry /= a[j][j];
                b[i] -= entry * b[j];
            }
        }
        b[i] /= a[i][i];
    }
    for (std::size_t i = a.size(); i-- > 0;) {
        for (std::size_t j = i + 1; j < a.size(); ++j) {
            b[i] -= a[j][i] * b[j];
        }
        b[i] /= a[i][i];
    }
    return b;
}

long double soft_threshold(long double value, long double threshold)
{
    return std::copysign(std::max(std::abs(value) - threshold, 0.0L), value);
}

long double kkt_tolerance(const Vector& cross)
{
    long double scale = 0;
    for (const auto value : cross) {
        scale = std::max(scale, std::abs(value));
    }
    return scale * 1e-13L;
}

template<class Gradient>
long double kkt_error(const Vector& beta, long double l1, Gradient gradient)
{
    long double error = 0;
    for (std::size_t j = 0; j < beta.size(); ++j) {
        const auto g = gradient(j);
        const auto violation = beta[j] == 0 ? std::max(std::abs(g) - l1, 0.0L)
                                            : std::abs(g + std::copysign(l1, beta[j]));
        checked(violation);
        error = std::max(error, violation);
    }
    return error;
}

// Correlated predictors can make coordinate descent crawl while the same
// coefficients stay active. Solve on that face, stopping at the first zero
// crossing. Singular faces continue with the ordinary coordinate sweeps.
void refine_active_set(const Matrix& gram, const Vector& cross, long double l1, Vector& beta)
{
    std::vector<std::size_t> active;
    for (std::size_t i = 0; i < beta.size(); ++i) {
        if (beta[i] != 0) active.push_back(i);
    }
    const auto n = active.size();
    if (n < 2 || n > 64) return;
    Matrix sub(n, Vector(n));
    Vector rhs(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto j = active[i];
        rhs[i] = cross[j] - std::copysign(l1, beta[j]);
        for (std::size_t k = 0; k <= i; ++k) sub[i][k] = gram[j][active[k]];
        // Regularize only the proposed step, not the fitted objective. This
        // lets a null direction reach an orthant boundary on aliased designs.
        // Acceptance and the final KKT check both use the original matrix.
        constexpr long double damping = 1e-10L;
        sub[i][i] += damping;
        rhs[i] += damping * beta[j];
    }
    Vector optimum;
    try {
        optimum = ridge_solve(std::move(sub), std::move(rhs));
    } catch (const std::runtime_error&) {
        return;
    }
    long double fraction = 1;
    std::size_t drop = n;
    for (std::size_t i = 0; i < n; ++i) {
        const auto b = beta[active[i]];
        if (!std::isfinite(optimum[i])) return;
        if (std::signbit(b) != std::signbit(optimum[i])) {
            const auto step = b / (b - optimum[i]);
            if (step < fraction) {
                fraction = step;
                drop = i;
            }
        }
    }
    // Accept only a descent direction, including on nearly singular faces.
    Vector delta(n);
    long double change = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto j = active[i];
        delta[i] = i == drop ? -beta[j] : fraction * (optimum[i] - beta[j]);
        change += l1 * (std::abs(beta[j] + delta[i]) - std::abs(beta[j])) - cross[j] * delta[i];
    }
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t k = 0; k < n; ++k) {
            change += delta[i] * gram[active[i]][active[k]] * (beta[active[k]] + delta[k] / 2);
        }
    }
    if (change < 0 && std::isfinite(change)) {
        for (std::size_t i = 0; i < n; ++i) beta[active[i]] += delta[i];
    }
}

Vector solve(const Matrix& gram, const Vector& cross, long double l1, RegularizedModel& model)
{
    const auto p = gram.size();
    Vector beta = l1 == 0 ? ridge_solve(gram, cross) : Vector(p);
    const auto tolerance = kkt_tolerance(cross);
    const auto gradient = [&](std::size_t j) {
        return std::inner_product(gram[j].begin(), gram[j].end(), beta.begin(), -cross[j]);
    };
    for (std::size_t pass = 1; pass <= 100000; ++pass) {
        check_analysis_cancellation();
        if (l1 > 0) {
            for (std::size_t j = 0; j < p; ++j) {
                if (gram[j][j] > 0) {
                    const auto z = beta[j] * gram[j][j] - gradient(j);
                    beta[j] = soft_threshold(z, l1) / gram[j][j];
                }
            }
        }
        if (l1 > 0 && pass % 32 == 0) refine_active_set(gram, cross, l1, beta);
        // Test stationarity after the whole sweep, including inactive variables.
        const auto error = kkt_error(beta, l1, gradient);
        if (error <= tolerance) {
            model.iterations = pass;
            model.kkt_error = checked(error);
            return beta;
        }
        if (l1 == 0) {
            break;
        }
    }
    throw std::runtime_error("未达到最优性精度，请增大 λ、降低 L1 占比或检查强相关列。");
}

struct Fit {
    RegularizedModel model;
    Vector origin;
    Vector offset;
    Vector slopes;
    long double y_origin = 0;
    long double y_offset = 0;

    long double predict_offset(const std::vector<double>& row) const
    {
        detail::CompensatedSum estimate;
        estimate.add(y_offset);
        for (std::size_t j = 0; j < row.size(); ++j) {
            estimate.add(((row[j] - origin[j]) - offset[j]) * slopes[j]);
        }
        return estimate.value();
    }
};

// Wide input: use Z and Z' products directly. Keep auxiliary storage linear
// in rows + features, even when only a handful of rows have thousands of columns.
struct TrainingDesign {
    const Rows& x;
    const Fit& fit;
    const Vector& sd;
    std::vector<std::size_t> rows;
    Vector columns;

    void cache_small_design()
    {
        // Use at most the space of a single dense Gram matrix, in column order.
        if (sd.size() > (512 * 512) / rows.size()) {
            return;
        }
        columns.reserve(sd.size() * rows.size());
        for (std::size_t j = 0; j < sd.size(); ++j) {
            check_analysis_cancellation();
            for (const auto row : rows) {
                columns.push_back(sd[j] == 0 ? 0 : ((x[row][j] - fit.origin[j]) - fit.offset[j]) / sd[j]);
            }
        }
    }

    long double z(std::size_t i, std::size_t j) const
    {
        if (!columns.empty()) {
            return columns[j * rows.size() + i];
        }
        return sd[j] == 0 ? 0 : ((x[rows[i]][j] - fit.origin[j]) - fit.offset[j]) / sd[j];
    }

    // Compute (Z'Z/n + l2 I)v without forming the normal matrix.
    Vector multiply(const Vector& v, long double l2) const
    {
        Vector out(v.size());
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (i % 32 == 0) {
                check_analysis_cancellation();
            }
            detail::CompensatedSum dot;
            for (std::size_t j = 0; j < v.size(); ++j) {
                dot.add(z(i, j) * v[j]);
            }
            for (std::size_t j = 0; j < v.size(); ++j) {
                out[j] += z(i, j) * dot.value();
            }
        }
        for (std::size_t j = 0; j < v.size(); ++j) {
            out[j] = out[j] / rows.size() + l2 * v[j];
        }
        return out;
    }
};

long double dot(const Vector& a, const Vector& b)
{
    detail::CompensatedSum sum;
    for (std::size_t i = 0; i < a.size(); ++i) {
        sum.add(a[i] * b[i]);
    }
    return sum.value();
}

Vector solve_wide(const TrainingDesign& design, const Vector& cross, long double l1,
                  long double l2, RegularizedModel& model)
{
    const auto p = cross.size(), n = design.rows.size();
    Vector beta(p), fitted(n), direction(cross), remainder(cross);
    long double norm = dot(cross, cross);
    const long double tolerance = kkt_tolerance(cross);
    if (norm == 0) {
        return beta;
    }
    for (std::size_t pass = 1; pass <= 100000; ++pass) {
        check_analysis_cancellation();
        if (l1 == 0) {
            // Conjugate gradients for the positive definite ridge system.
            const auto product = design.multiply(direction, l2);
            const auto denominator = dot(direction, product);
            if (!(denominator > 0)) {
                break;
            }
            const auto step = norm / denominator;
            for (std::size_t j = 0; j < p; ++j) {
                beta[j] += step * direction[j];
                remainder[j] -= step * product[j];
            }
            const auto next = dot(remainder, remainder);
            for (std::size_t j = 0; j < p; ++j) {
                direction[j] = remainder[j] + (next / norm) * direction[j];
            }
            norm = next;
            if (norm > p * tolerance * tolerance) {
                continue;
            }
        } else {
            // Between full sweeps revisit only active columns. Recheck every
            // variable before accepting the fit, including inactive columns.
            const bool full = pass <= 5 || pass % 16 == 0;
            long double max_change = 0;
            for (std::size_t j = 0; j < p; ++j) {
                if (design.sd[j] == 0 || (!full && beta[j] == 0)) {
                    continue;
                }
                const auto* column = design.columns.empty() ? nullptr : design.columns.data() + j * n;
                long double projection = 0;
                for (std::size_t i = 0; i < n; ++i) {
                    if (i % 4096 == 0) {
                        check_analysis_cancellation();
                    }
                    projection += (column ? column[i] : design.z(i, j)) * fitted[i];
                }
                const auto z = cross[j] + beta[j] - projection / n;
                const auto value = soft_threshold(z, l1) / (1 + l2);
                if (value != beta[j]) {
                    const auto delta = value - beta[j];
                    max_change = std::max(max_change, std::abs(delta));
                    for (std::size_t i = 0; i < n; ++i) {
                        fitted[i] += delta * (column ? column[i] : design.z(i, j));
                    }
                    beta[j] = value;
                }
            }
            if (!full || max_change > tolerance) {
                continue;
            }
        }
        // Recompute from scratch before accepting an iterative solution.
        const auto product = design.multiply(beta, l2);
        const auto error = kkt_error(beta, l1, [&](auto j) { return product[j] - cross[j]; });
        if (error <= tolerance) {
            model.iterations = pass;
            model.kkt_error = checked(error);
            return beta;
        }
    }
    throw std::runtime_error("宽表求解未达到最优性精度，请增大 λ 或检查强相关列。");
}

constexpr auto kOmitted = std::numeric_limits<std::size_t>::max();

// One standardized design per training fold, shared by every grid point.
// TrainingDesign borrows the vectors owned by this object.
struct FoldDesign {
    Fit base;
    Matrix gram;
    Vector cross;
    Vector sd;
    TrainingDesign design;

    FoldDesign(const Rows& x, const std::vector<double>& y,
               const std::vector<std::size_t>& fold, std::size_t held_out);
    FoldDesign(const FoldDesign&) = delete;
    FoldDesign& operator=(const FoldDesign&) = delete;
    Fit train(long double penalty, long double ratio) const;
};

FoldDesign::FoldDesign(const Rows& x, const std::vector<double>& y,
                       const std::vector<std::size_t>& fold, std::size_t held_out)
    : cross(x.front().size()), sd(x.front().size()), design{x, base, sd, {}, {}}
{
    const auto p = sd.size();
    auto& fit = base;
    fit.offset.resize(p);
    long double y0 = 0, y_offset = 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (i % 1024 == 0) {
            check_analysis_cancellation();
        }
        if (fold[i] == held_out || fold[i] == kOmitted) {
            continue;
        }
        if (n++ == 0) {
            fit.origin.assign(x[i].begin(), x[i].end());
            y0 = y[i];
        }
        y_offset += y[i] - y0;
        for (std::size_t j = 0; j < p; ++j) {
            fit.offset[j] += x[i][j] - fit.origin[j];
        }
    }
    if (n < 2) {
        throw std::runtime_error("每个训练折至少需要 2 行，请检查批次大小和折数。");
    }
    y_offset /= n;
    fit.y_origin = y0;
    fit.y_offset = y_offset;
    for (auto& value : fit.offset) {
        value /= n;
    }

    // Training-only sufficient statistics. Center at a nearby observed value
    // before subtracting the mean to retain variation on high-offset sensors.
    // Bound the dense matrix and its Cholesky copy to at most 512² elements each.
    const bool wide = p > n || p > 512;
    if (!wide) {
        gram.assign(p, Vector(p));
    }
    Vector row(p);
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (i % 256 == 0) {
            check_analysis_cancellation();
        }
        if (fold[i] == held_out || fold[i] == kOmitted) {
            continue;
        }
        if (wide) {
            design.rows.push_back(i);
        }
        const auto dy = (y[i] - y0) - y_offset;
        for (std::size_t j = 0; j < p; ++j) {
            if ((j + 1) % 256 == 0) {
                check_analysis_cancellation();
            }
            row[j] = (x[i][j] - fit.origin[j]) - fit.offset[j];
            cross[j] += row[j] * dy;
            sd[j] += row[j] * row[j];
            if (wide) {
                continue;
            }
            for (std::size_t k = 0; k <= j; ++k) {
                gram[j][k] += row[j] * row[k];
            }
        }
    }
    for (std::size_t j = 0; j < p; ++j) {
        sd[j] = std::sqrt(sd[j] / n);
        cross[j] = sd[j] == 0 ? 0 : cross[j] / n / sd[j];
        checked(cross[j]);
        if (wide) {
            continue;
        }
        for (std::size_t k = 0; k <= j; ++k) {
            const auto entry = sd[j] == 0 || sd[k] == 0 ? 0 : gram[j][k] / n / sd[j] / sd[k];
            gram[j][k] = entry;
            gram[k][j] = entry;
        }
    }
    if (wide) {
        design.cache_small_design();
    }
}

Fit FoldDesign::train(long double penalty, long double ratio) const
{
    check_analysis_cancellation();
    const auto p = sd.size();
    auto fit = base;
    auto& model = fit.model;
    Vector beta;
    if (gram.empty()) {
        beta = solve_wide(design, cross, penalty * ratio, penalty * (1 - ratio), model);
    } else {
        auto penalized = gram;
        for (std::size_t j = 0; j < p; ++j) penalized[j][j] += penalty * (1 - ratio);
        beta = solve(penalized, cross, penalty * ratio, model);
    }
    detail::CompensatedSum intercept;
    intercept.add(fit.y_offset);
    intercept.add(fit.y_origin);
    for (std::size_t j = 0; j < p; ++j) {
        const auto slope = sd[j] == 0 ? 0 : beta[j] / sd[j];
        const double coefficient = checked(slope);
        // The fitted model and exported model must agree. Do not silently
        // drop a nonzero effect when converting back to worksheet units.
        if (beta[j] != 0 && coefficient == 0) {
            throw std::runtime_error("原单位回归系数过小，无法可靠保存。请调整预测变量或响应的计量单位后重试。");
        }
        fit.slopes.push_back(slope);
        model.standardized.push_back(checked(beta[j]));
        model.coefficients.push_back(coefficient);
        model.scales.push_back(checked(sd[j]));
        intercept.add(-slope * fit.origin[j]);
        intercept.add(-slope * fit.offset[j]);
    }
    model.intercept = checked(intercept.value());
    return fit;
}

struct Errors {
    std::size_t n = 0;
    long double sse = 0, absolute = 0, origin = 0, mean = 0, total = 0;

    void add(long double y, long double residual)
    {
        sse += residual * residual;
        absolute += std::abs(residual);
        if (n++ == 0) {
            origin = y;
        }
        const auto delta = (y - origin) - mean;
        mean += delta / n;
        total += delta * ((y - origin) - mean);
    }

    RegressionValidationScore score() const
    {
        RegressionValidationScore result;
        result.count = n;
        result.rmse = checked(std::sqrt(sse / n));
        result.mae = checked(absolute / n);
        if (total > 0) {
            result.r_squared = checked(1 - sse / total);
        }
        return result;
    }
};

struct TuningRun {
    std::vector<RegularizedChoice> candidates;
    std::vector<std::size_t> winners;
    std::size_t best = 0;
};

TuningRun choose(const Rows& x, const std::vector<double>& y,
                 const std::vector<std::size_t>& batches, const std::vector<std::size_t>& outer,
                 std::size_t held, const RegularizedRegressionConfiguration& cfg)
{
    TuningRun run;
    if (cfg.tuning == "fixed") {
        run.candidates.push_back({cfg.method, cfg.penalty, ratio_for(cfg)});
        run.winners = {0};
        return run;
    }
    // Select on the outer training partition only. Keep row indices instead of
    // copying the design matrix, even for a million-row worksheet.
    std::vector<std::size_t> groups;
    std::size_t count = 0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (outer[i] == held) continue;
        if (!batches.empty()) groups.push_back(batches[i]);
        ++count;
    }
    std::size_t k = std::min<std::size_t>(3, count);
    if (!groups.empty()) {
        std::set<std::size_t> unique;
        for (const auto g : groups) {
            unique.insert(g);
            if (unique.size() == 3) break;
        }
        k = unique.size();
    }
    if (k < 2 || count < 3) {
        throw std::runtime_error("自动调参需要每个外层训练集至少 3 行，分组时至少含两个独立批次。请增加数据或使用固定参数。");
    }
    const auto sub = split(count, k, groups);
    std::vector<std::size_t> inner(y.size(), kOmitted);
    for (std::size_t i = 0, j = 0; i < y.size(); ++i) {
        if (outer[i] != held) inner[i] = sub[j++];
    }
    for (const std::string method : {"ridge", "lasso", "elastic_net"}) {
        if (cfg.tuning != "compare" && cfg.method != method) continue;
        run.winners.push_back(run.candidates.size());
        // Stable ties prefer the first family and then the larger penalty.
        for (const double factor : {100., 10., 1., 0.1, 0.01}) {
            const double penalty = cfg.penalty * factor;
            if (!std::isfinite(penalty) || penalty <= 0) {
                throw std::runtime_error("候选 λ 超出数值范围，请调整中心 λ。");
            }
            if (method == "elastic_net") {
                for (const double ratio : {0.5, 0.25, 0.75}) {
                    run.candidates.push_back({method, penalty, ratio});
                }
            } else {
                run.candidates.push_back({method, penalty, method == "ridge" ? 0.0 : 1.0});
            }
        }
    }
    Vector loss(run.candidates.size());
    for (std::size_t f = 0; f < k; ++f) {
        const FoldDesign data(x, y, inner, f);
        for (std::size_t j = 0; j < run.candidates.size(); ++j) {
            const auto& point = run.candidates[j];
            const auto fit = data.train(point.penalty, point.l1_ratio);
            for (std::size_t i = 0; i < y.size(); ++i) {
                if (i % 1024 == 0) check_analysis_cancellation();
                if (inner[i] != f) continue;
                const auto error = (y[i] - fit.y_origin) - fit.predict_offset(x[i]);
                loss[j] += error * error;
            }
        }
    }
    // Pool squared errors by row. Averaging fold RMSE would overweight small batches.
    for (std::size_t j = 0, family = 0; j < loss.size(); ++j) {
        auto& point = run.candidates[j];
        point.inner_rmse = checked(std::sqrt(loss[j] / count));
        point.inner_folds = k;
        if (j && point.method != run.candidates[j - 1].method) ++family;
        auto& winner = run.winners[family];
        if (loss[j] < loss[winner]) winner = j;
        if (loss[j] < loss[run.best]) run.best = j;
    }
    return run;
}

}  // namespace

RegularizedRegressionResult regularized_regression(
    const Rows& x, const std::vector<double>& y, const std::vector<std::size_t>& batches,
    const RegularizedRegressionConfiguration& options)
{
    try {
        check_analysis_cancellation();
        RegularizedRegressionResult result;
        if (options.tuning != "fixed" && options.tuning != "auto" && options.tuning != "compare") {
            throw std::runtime_error("未知的调参模式。");
        }
        result.l1_ratio = ratio_for(options);
        if (x.size() != y.size() || x.empty() || x.front().empty()) {
            throw std::runtime_error("请提供行数相同的响应和至少一个数值预测变量。");
        }
        for (std::size_t i = 0; i < x.size(); ++i) {
            if (i % 1024 == 0) {
                check_analysis_cancellation();
            }
            if (x[i].size() != x.front().size() || !std::isfinite(y[i])
                || !std::all_of(x[i].begin(), x[i].end(), [](double v) { return std::isfinite(v); })) {
                throw std::runtime_error("行宽不一致或存在非有限值。");
            }
        }
        result.fold = split(y.size(), options.folds, batches);
        result.predictions.resize(y.size());
        result.residuals.resize(y.size());
        Errors pooled;
        std::vector<Errors> per_family;
        for (std::size_t f = 0; f <= options.folds; ++f) {
            // The final pass repeats selection using all rows for deployment.
            const bool refit = f == options.folds;
            const auto selection = choose(x, y, batches, result.fold, f, options);
            const auto& best = selection.candidates[selection.best];
            if (refit) {
                result.chosen = best;
                result.l1_ratio = best.l1_ratio;
                if (options.tuning != "fixed") {
                    for (std::size_t j = 0; j < selection.winners.size(); ++j) {
                        result.comparison.push_back(
                            {selection.candidates[selection.winners[j]], per_family[j].score()});
                    }
                }
            } else if (options.tuning != "fixed") {
                result.fold_choices.push_back(best);
            }
            per_family.resize(selection.winners.size());
            const FoldDesign design(x, y, result.fold, f);
            for (std::size_t j = 0; j < selection.winners.size(); ++j) {
                const auto index = selection.winners[j];
                const bool selected = index == selection.best;
                if (refit && !selected) continue;
                const auto& candidate = selection.candidates[index];
                auto fit = design.train(candidate.penalty, candidate.l1_ratio);
                Errors errors;
                for (std::size_t i = 0; i < x.size(); ++i) {
                    if (i % 1024 == 0) check_analysis_cancellation();
                    if (!refit && result.fold[i] != f) continue;
                    const auto offset = fit.predict_offset(x[i]);
                    const auto residual = (y[i] - fit.y_origin) - offset;
                    if (!refit && options.tuning != "fixed") per_family[j].add(y[i], residual);
                    if (!selected) continue;
                    errors.add(y[i], residual);
                    if (!refit) {
                        pooled.add(y[i], residual);
                        result.predictions[i] = checked(fit.y_origin + offset);
                        result.residuals[i] = checked(residual);
                    }
                }
                if (refit) {
                    result.training = errors.score();
                    result.model = std::move(fit.model);
                    result.model.response_center = RegressionCenter::from_offsets(fit.y_origin, fit.y_offset);
                    result.model.feature_centers.reserve(fit.origin.size());
                    for (std::size_t i = 0; i < fit.origin.size(); ++i) {
                        result.model.feature_centers.push_back(
                            RegressionCenter::from_offsets(fit.origin[i], fit.offset[i]));
                    }
                } else if (selected) {
                    result.validation.push_back(errors.score());
                }
            }
        }
        result.pooled = pooled.score();
        return result;
    } catch (const std::runtime_error& e) {
        RegularizedRegressionResult failed;
        failed.error = e.what();
        return failed;
    }
}

}  // namespace datalab::domain::statistics
