#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <vector>

namespace datalab::domain::statistics::likelihood {

using Vector = std::vector<double>;
using Matrix = std::vector<Vector>;
// Dense observed information uses O(d²) memory and O(d³) factorization.
// Bound a fit to 512 parameters (2 MiB matrix) before allocating it.
constexpr std::size_t max_parameters = 512;
constexpr double invalid = -std::numeric_limits<double>::infinity();

// A coefficient can be estimable even when its exponential cannot be represented.
inline double odds_ratio(double coefficient)
{
    const double value = std::exp(coefficient);
    return std::isfinite(value) && value > 0.0 ? value : std::numeric_limits<double>::quiet_NaN();
}

struct Derivatives {
    Vector score;
    Matrix information;

    explicit Derivatives(std::size_t n) : score(n), information(n, Vector(n)) {}
};

// Factor the observed information I = L L' in place. An unidentifiable
// model must not yield zero standard errors or a successful fit.
inline bool factor(Matrix& lower)
{
    double scale = 0.0;
    for (std::size_t i = 0; i < lower.size(); ++i) {
        scale = std::max(scale, lower[i][i]);
    }
    const double floor = std::max(1.0, scale) * 1.0e-12;
    for (std::size_t i = 0; i < lower.size(); ++i) {
        for (std::size_t j = 0; j <= i; ++j) {
            double v = lower[i][j];
            for (std::size_t k = 0; k < j; ++k) {
                v -= lower[i][k] * lower[j][k];
            }
            if (!std::isfinite(v) || (i == j && v <= floor)) {
                return false;
            }
            lower[i][j] = i == j ? std::sqrt(v) : v / lower[j][j];
        }
    }
    return true;
}

inline void forward_solve(const Matrix& lower, Vector& rhs)
{
    for (std::size_t i = 0; i < rhs.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            rhs[i] -= lower[i][j] * rhs[j];
        }
        rhs[i] /= lower[i][i];
    }
}

struct Fit {
    std::size_t iterations = 0;
    double log_likelihood = invalid;
    Matrix lower;

    // Delta method for coefficients transformed back to the input units.
    double standard_error(Vector gradient) const
    {
        forward_solve(lower, gradient);
        double norm = 0.0;
        for (const double value : gradient) {
            norm = std::hypot(norm, value);
        }
        return norm;
    }
};

// evaluate(params, nullptr) computes only the log likelihood during line search.
template<class Evaluate>
bool maximize(Vector& params, Fit& fit, std::size_t limit, double tolerance, Evaluate evaluate)
{
    if (!(tolerance > 0.0) || !std::isfinite(tolerance)) {
        return false;
    }
    for (std::size_t iteration = 0; iteration < limit; ++iteration) {
        fit.iterations = iteration + 1;
        Derivatives d(params.size());
        const double ll = evaluate(params, &d);
        if (!std::isfinite(ll) || !factor(d.information)) {
            return false;
        }
        const auto& lower = d.information;
        Vector delta = d.score;
        forward_solve(lower, delta);
        double max_change = 0.0;
        for (std::size_t i = delta.size(); i-- > 0;) {
            for (std::size_t j = i + 1; j < delta.size(); ++j) {
                delta[i] -= lower[j][i] * delta[j];
            }
            delta[i] /= lower[i][i];
            if (!std::isfinite(delta[i])) {
                return false;
            }
            max_change = std::max(max_change, std::abs(delta[i]));
        }
        // Small likelihood changes alone also occur under complete separation.
        if (max_change <= tolerance) {
            fit.log_likelihood = ll;
            fit.lower.swap(d.information);
            return true;
        }
        Vector trial(params.size());
        bool accepted = false;
        for (double step = 1.0; step >= 1.0e-10; step *= 0.5) {
            for (std::size_t i = 0; i < params.size(); ++i) {
                trial[i] = params[i] + step * delta[i];
            }
            const double next = evaluate(trial, nullptr);
            if (std::isfinite(next) && next >= ll) {
                params.swap(trial);
                accepted = true;
                break;
            }
        }
        if (!accepted) {
            return false;
        }
    }
    return false;
}

// Center and scale before iteration. The slopes for an intercept/threshold
// start at slope_index; ordinal thresholds share the same slope vector.
struct Design {
    Matrix rows;
    Vector center;
    Vector scale;

    bool prepare(const Matrix& input)
    {
        const std::size_t p = input.front().size();
        Vector low = input.front(), high = low;
        for (const auto& row : input) {
            if (row.size() != p) {
                return false;
            }
            for (std::size_t j = 0; j < p; ++j) {
                if (!std::isfinite(row[j])) {
                    return false;
                }
                low[j] = std::min(low[j], row[j]);
                high[j] = std::max(high[j], row[j]);
            }
        }
        rows = input;
        center.resize(p);
        scale.resize(p);
        for (std::size_t j = 0; j < p; ++j) {
            center[j] = low[j] * 0.5 + high[j] * 0.5;
            scale[j] = std::max(high[j] - center[j], center[j] - low[j]);
            if (!(scale[j] > 0.0) || low[j] == high[j]) {
                return false;
            }
            for (auto& row : rows) {
                row[j] = (row[j] - center[j]) / scale[j];
            }
        }
        return true;
    }

    Vector intercept_gradient(std::size_t dim, std::size_t index, std::size_t slope_index) const
    {
        Vector g(dim);
        g[index] = 1.0;
        for (std::size_t j = 0; j < center.size(); ++j) {
            g[slope_index + j] = -center[j] / scale[j];
        }
        return g;
    }

    Vector slope_gradient(std::size_t dim, std::size_t index, std::size_t j) const
    {
        Vector g(dim);
        g[index] = 1.0 / scale[j];
        return g;
    }
};

}  // namespace datalab::domain::statistics::likelihood
