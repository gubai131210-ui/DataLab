#include "domain/statistics/regularized_regression.h"

#include "domain/statistics/analysis_cancellation.h"
#include "domain/statistics/centered_scale.h"

#include <algorithm>
#include <cmath>
#include <map>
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

Fit train(const Rows& x, const std::vector<double>& y, const std::vector<std::size_t>& fold,
          std::size_t held_out, long double penalty, long double ratio)
{
    const auto p = x.front().size();
    Fit fit;
    fit.offset.resize(p);
    long double y0 = 0, y_offset = 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (i % 1024 == 0) {
            check_analysis_cancellation();
        }
        if (fold[i] == held_out) {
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
    Matrix gram;
    if (!wide) {
        gram.assign(p, Vector(p));
    }
    Vector cross(p), row(p), sd(p);
    TrainingDesign design{x, fit, sd, {}, {}};
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (i % 256 == 0) {
            check_analysis_cancellation();
        }
        if (fold[i] == held_out) {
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
        gram[j][j] += penalty * (1 - ratio);
    }
    if (wide) {
        design.cache_small_design();
    }
    auto& model = fit.model;
    const auto beta = wide
        ? solve_wide(design, cross, penalty * ratio, penalty * (1 - ratio), model)
        : solve(gram, cross, penalty * ratio, model);
    detail::CompensatedSum intercept;
    intercept.add(y_offset);
    intercept.add(y0);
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

}  // namespace

RegularizedRegressionResult regularized_regression(
    const Rows& x, const std::vector<double>& y, const std::vector<std::size_t>& batches,
    const RegularizedRegressionConfiguration& options)
{
    try {
        check_analysis_cancellation();
        RegularizedRegressionResult result;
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
        for (std::size_t f = 0; f <= options.folds; ++f) {
            // No row has fold == options.folds. The last pass refits all observations.
            const bool refit = f == options.folds;
            auto fit = train(x, y, result.fold, f, options.penalty, result.l1_ratio);
            Errors errors;
            for (std::size_t i = 0; i < x.size(); ++i) {
                if (i % 1024 == 0) {
                    check_analysis_cancellation();
                }
                if (refit || result.fold[i] == f) {
                    const auto offset = fit.predict_offset(x[i]);
                    const auto residual = (y[i] - fit.y_origin) - offset;
                    errors.add(y[i], residual);
                    if (!refit) {
                        pooled.add(y[i], residual);
                        result.predictions[i] = checked(fit.y_origin + offset);
                        result.residuals[i] = checked(residual);
                    }
                }
            }
            if (refit) {
                result.training = errors.score();
                result.model = std::move(fit.model);
                result.model.response_center = RegressionCenter::from_offsets(fit.y_origin, fit.y_offset);
                result.model.feature_centers.reserve(fit.origin.size());
                for (std::size_t j = 0; j < fit.origin.size(); ++j) {
                    result.model.feature_centers.push_back(
                        RegressionCenter::from_offsets(fit.origin[j], fit.offset[j]));
                }
            } else {
                result.validation.push_back(errors.score());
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
