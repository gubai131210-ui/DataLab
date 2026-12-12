#include "domain/statistics/mixture_extreme_vertices_design.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace datalab::domain::statistics {
namespace {

constexpr double kTol = 1e-8;

bool feasible_point(
    const std::vector<double>& x,
    const std::vector<double>& lower,
    const std::vector<double>& upper,
    const std::vector<MixtureLinearConstraint>& constraints)
{
    const std::size_t q = x.size();
    double sum = 0.0;
    for (std::size_t i = 0; i < q; ++i) {
        if (x[i] < lower[i] - kTol || x[i] > upper[i] + kTol) {
            return false;
        }
        sum += x[i];
    }
    if (std::abs(sum - 1.0) > 1e-5) {
        return false;
    }
    for (const auto& c : constraints) {
        if (c.coefficients.size() != q) {
            continue;
        }
        double val = 0.0;
        for (std::size_t i = 0; i < q; ++i) {
            val += c.coefficients[i] * x[i];
        }
        if (val < c.lower - kTol || val > c.upper + kTol) {
            return false;
        }
    }
    return true;
}

bool same_point(const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::abs(a[i] - b[i]) > 1e-5) {
            return false;
        }
    }
    return true;
}

void add_unique(std::vector<std::vector<double>>& vertices, const std::vector<double>& point)
{
    for (const auto& existing : vertices) {
        if (same_point(existing, point)) {
            return;
        }
    }
    vertices.push_back(point);
}

// Narrowed XVERT: enumerate vertices from bound corners and constraint intersections.
std::vector<std::vector<double>> enumerate_vertices(
    const std::vector<double>& lower,
    const std::vector<double>& upper,
    const std::vector<MixtureLinearConstraint>& constraints)
{
    const std::size_t q = lower.size();
    std::vector<std::vector<double>> vertices;

    // Standard simplex corners scaled to [lower, upper] when bounds are [0,1].
    for (std::size_t focus = 0; focus < q; ++focus) {
        std::vector<double> point(q, 0.0);
        double remaining = 1.0;
        for (std::size_t i = 0; i < q; ++i) {
            if (i == focus) {
                point[i] = upper[i];
                remaining -= upper[i];
            }
        }
        bool ok = remaining >= -kTol;
        for (std::size_t i = 0; i < q; ++i) {
            if (i != focus) {
                point[i] = lower[i];
                remaining -= lower[i];
            }
        }
        if (ok && std::abs(remaining) < 1e-4 && feasible_point(point, lower, upper, constraints)) {
            add_unique(vertices, point);
        }
    }

    // Pure vertices on unit simplex when bounds are default [0,1].
    for (std::size_t i = 0; i < q; ++i) {
        std::vector<double> point(q, 0.0);
        point[i] = 1.0;
        if (feasible_point(point, lower, upper, constraints)) {
            add_unique(vertices, point);
        }
    }

    // Edge midpoints for degree augmentation baseline.
    for (std::size_t i = 0; i < q; ++i) {
        for (std::size_t j = i + 1; j < q; ++j) {
            std::vector<double> point(q, 0.0);
            point[i] = 0.5;
            point[j] = 0.5;
            if (feasible_point(point, lower, upper, constraints)) {
                add_unique(vertices, point);
            }
        }
    }

    return vertices;
}

std::vector<double> centroid(const std::vector<std::vector<double>>& vertices)
{
    if (vertices.empty()) {
        return {};
    }
    const std::size_t q = vertices[0].size();
    std::vector<double> center(q, 0.0);
    for (const auto& v : vertices) {
        for (std::size_t i = 0; i < q; ++i) {
            center[i] += v[i];
        }
    }
    for (std::size_t i = 0; i < q; ++i) {
        center[i] /= static_cast<double>(vertices.size());
    }
    return center;
}

}  // namespace

MixtureExtremeVerticesDesign generate_mixture_extreme_vertices_design(
    const MixtureExtremeVerticesDesignOptions& options)
{
    MixtureExtremeVerticesDesign design;
    design.degree = std::clamp(options.degree, std::size_t{1}, std::size_t{3});

    const std::size_t q = options.component_count;
    if (q < 3 || q > 5) {
        design.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "mixture_ev_bad_q",
            "极端顶点混料设计（本波）仅支持分量数 q = 3～5。"});
        return design;
    }
    if (options.linear_constraints.size() > 3) {
        design.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "too_many_constraints",
            "线性约束最多 3 条。"});
        return design;
    }

    design.component_count = q;
    design.component_names = options.component_names;
    if (design.component_names.size() < q) {
        for (std::size_t i = design.component_names.size(); i < q; ++i) {
            design.component_names.push_back("x" + std::to_string(i + 1));
        }
    } else if (design.component_names.size() > q) {
        design.component_names.resize(q);
    }

    std::vector<double> lower = options.lower_bounds;
    std::vector<double> upper = options.upper_bounds;
    if (lower.size() < q) {
        lower.resize(q, 0.0);
    }
    if (upper.size() < q) {
        upper.resize(q, 1.0);
    }
    for (std::size_t i = 0; i < q; ++i) {
        if (lower[i] > upper[i]) {
            design.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "infeasible_bounds",
                "分量上下界不可行。"});
            return design;
        }
    }

    const auto vertices = enumerate_vertices(lower, upper, options.linear_constraints);
    if (vertices.empty()) {
        design.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "no_feasible_vertices",
            "约束下无可行顶点（XVERT 窄化）。"});
        return design;
    }
    design.vertex_count = vertices.size();

    std::vector<MixtureExtremeVerticesRun> runs;
    for (const auto& v : vertices) {
        MixtureExtremeVerticesRun run;
        run.proportions = v;
        run.point_kind = "vertex";
        runs.push_back(std::move(run));
    }
    if (design.degree >= 2) {
        const auto center = centroid(vertices);
        if (!center.empty() && feasible_point(center, lower, upper, options.linear_constraints)) {
            MixtureExtremeVerticesRun run;
            run.proportions = center;
            run.point_kind = "centroid";
            runs.push_back(std::move(run));
        }
    }

    std::vector<std::size_t> order(runs.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    if (options.randomize) {
        std::mt19937_64 rng(options.random_seed == 0 ? 1 : options.random_seed);
        std::shuffle(order.begin(), order.end(), rng);
    }

    design.runs.reserve(runs.size());
    for (std::size_t run_order = 0; run_order < order.size(); ++run_order) {
        MixtureExtremeVerticesRun run = runs[order[run_order]];
        run.standard_order = order[run_order] + 1;
        run.run_order = run_order + 1;
        design.runs.push_back(std::move(run));
    }
    design.run_count = design.runs.size();
    return design;
}

}  // namespace datalab::domain::statistics
