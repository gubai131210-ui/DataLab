#include "domain/statistics/correlation.h"

#include "domain/statistics/centered_scale.h"
#include "domain/statistics/hypothesis_tests.h"
#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <utility>

namespace datalab::domain::statistics {
namespace {

void add_error(std::vector<DiagnosticMessage>& diagnostics, const char* code, const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

std::vector<double> average_ranks(const std::vector<double>& values)
{
    std::vector<std::size_t> order(values.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) {
        return values[left] < values[right];
    });
    std::vector<double> ranks(values.size());
    std::size_t index = 0;
    while (index < order.size()) {
        std::size_t end = index + 1;
        while (end < order.size() && values[order[end]] == values[order[index]]) {
            ++end;
        }
        const double rank = 0.5 * static_cast<double>(index + end - 1) + 1.0;
        for (std::size_t position = index; position < end; ++position) {
            ranks[order[position]] = rank;
        }
        index = end;
    }
    return ranks;
}

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();
using Matrix = std::vector<std::vector<double>>;

struct CenteredColumn {
    std::vector<double> values;
    long double squares = 0.0L;
    int exponent = 0;
    // Only allocated for mixed magnitudes too far apart for a safe dot product.
    std::vector<int> shifts;
    double deferred_mean = 0.0;
};

CenteredColumn prepare(std::vector<double> values, CorrelationMethod method)
{
    if (values.empty()) {
        return {};
    }
    if (method == CorrelationMethod::spearman) {
        values = average_ranks(values);
    }
    const auto limits = std::minmax_element(values.begin(), values.end());
    const detail::CenteredScale scale(values, *limits.first, *limits.second);
    detail::CompensatedSum squares;
    std::vector<int> shifts;
    const double mean = scale.mean();
    // A tiny nonzero mean would be subtracted only from the small readings
    // and rounded away on large ones. Defer the whole correction in this case.
    const double rounding_unit = std::ldexp(std::numeric_limits<double>::epsilon(),
                                            scale.exponent());
    const bool defer = mean != 0.0 && std::abs(mean) <= rounding_unit;
    const double origin = defer ? 0.0 : mean;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double original = values[i];
        const long double centered = scale.deviation(original);
        squares.add(centered * centered);
        const long double delta = defer ? std::ldexp(original, -scale.exponent()) : centered;
        // Two ordinary scaled factors can be multiplied without underflow.
        // For smaller deviations store a mantissa and its extra binary shift.
        if (std::abs(delta) < 0x1p-480L && original != origin) {
            if (shifts.empty()) {
                shifts.resize(values.size());
            }
            int exponent = 0;
            values[i] = std::frexp(original - origin, &exponent);
            shifts[i] = exponent - scale.exponent();
        } else {
            values[i] = static_cast<double>(delta);
        }
    }
    return {std::move(values), squares.value(), scale.exponent(), std::move(shifts),
            defer ? mean : 0.0};
}

struct ScaledProduct {
    long double value;
    int exponent;
};

ScaledProduct cross_product(const CenteredColumn& x, const CenteredColumn& y)
{
    if (&x == &y) {
        return {x.squares, 0};
    }
    detail::CompensatedSum products;
    const bool correct_mean = x.deferred_mean != 0.0 && y.deferred_mean != 0.0;
    if (x.shifts.empty() && y.shifts.empty() && !correct_mean) {
        for (std::size_t i = 0; i < x.values.size(); ++i) {
            products.add(static_cast<long double>(x.values[i]) * y.values[i]);
        }
        return {products.value(), 0};
    }

    // Combine matching exponents first. When the largest terms cancel,
    // smaller products can still yield a representable covariance.
    std::map<int, detail::CompensatedSum> bins;
    for (std::size_t i = 0; i < x.values.size(); ++i) {
        const long double product = static_cast<long double>(x.values[i]) * y.values[i];
        if (product != 0.0L) {
            int exponent = 0;
            const long double mantissa = std::frexp(product, &exponent);
            exponent += (x.shifts.empty() ? 0 : x.shifts[i])
                + (y.shifts.empty() ? 0 : y.shifts[i]);
            bins[exponent].add(mantissa);
        }
    }
    // One centered column already sums to zero. When neither column was
    // centered, subtract n * mean(x) * mean(y) in the same scaled units.
    if (correct_mean) {
        int ex = 0;
        int ey = 0;
        const long double mx = std::frexp(x.deferred_mean, &ex);
        const long double my = std::frexp(y.deferred_mean, &ey);
        int adjustment = 0;
        const long double mantissa = std::frexp(-mx * my * x.values.size(), &adjustment);
        bins[ex + ey + adjustment - x.exponent - y.exponent].add(mantissa);
    }
    int exponent = 0;
    for (auto it = bins.rbegin(); it != bins.rend(); ++it) {
        if (products.value() == 0.0L) {
            products = {};
            exponent = it->first;
        }
        products.add(std::ldexp(it->second.value(), it->first - exponent));
    }
    return {products.value(), exponent};
}

struct PairMoments {
    std::size_t count;
    double coefficient;
    double covariance;
    bool out_of_range = false;
};

PairMoments moments(const CenteredColumn& x, const CenteredColumn& y)
{
    const std::size_t n = x.values.size();
    PairMoments result{n, kMissing, kMissing};
    if (n < 2) {
        return result;
    }
    const auto cross = cross_product(x, y);
    result.covariance = detail::restore_moment(
        cross.value / (n - 1), x.exponent + y.exponent + cross.exponent);
    if (n >= 3 && x.squares > 0.0L && y.squares > 0.0L) {
        const long double r = cross.value / std::sqrt(x.squares * y.squares);
        const double coefficient = detail::restore_moment(r, cross.exponent);
        result.out_of_range = !std::isfinite(coefficient);
        result.coefficient = &x == &y ? 1.0 : std::clamp(coefficient, -1.0, 1.0);
    }
    return result;
}

// With missing data Spearman ranks must be recomputed on each pair's common rows.
PairMoments pairwise_moments(const std::vector<double>& first,
                             const std::vector<double>& second, CorrelationMethod method)
{
    const std::size_t n = std::min(first.size(), second.size());
    std::vector<double> x;
    std::vector<double> y;
    x.reserve(n);
    y.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (std::isfinite(first[i]) && std::isfinite(second[i])) {
            x.push_back(first[i]);
            y.push_back(second[i]);
        }
    }
    const CenteredColumn a = prepare(std::move(x), method);
    return &first == &second ? moments(a, a) : moments(a, prepare(std::move(y), method));
}

// Compute a single critical value per matrix. Work in the smaller tail to
// avoid rounding (1 + level) / 2 to 1 at very high confidence.
double critical_value(double level)
{
    if (!(level > 0.0 && level < 1.0)) {
        return kMissing;
    }
    const double tail = (1.0 - level) / 2.0;
    double lower = 0.0;
    double upper = 9.0;
    for (int iteration = 0; iteration < 60; ++iteration) {
        const double middle = 0.5 * (lower + upper);
        if (standard_normal_cdf(-middle) > tail) {
            lower = middle;
        } else {
            upper = middle;
        }
    }
    return 0.5 * (lower + upper);
}

void infer(CorrelationPairResult& result, double critical)
{
    if (result.count < 3) {
        add_error(result.diagnostics, "insufficient_pairs",
                  "相关分析至少需要三个有效配对观测。");
        return;
    }
    if (!std::isfinite(result.coefficient)) {
        add_error(result.diagnostics, "constant_column",
                  "相关分析不支持有效配对数据中的常量列。");
        return;
    }
    const double r = std::abs(result.coefficient);
    if (r == 1.0) {
        result.p_value = 0.0;
    } else {
        const double df = static_cast<double>(result.count - 2);
        const double t = r * std::sqrt(df / ((1.0 - r) * (1.0 + r)));
        result.p_value = std::clamp(2.0 * student_t_cdf(-t, df), 0.0, 1.0);
    }
    if (!std::isfinite(critical)) {
        add_error(result.diagnostics, "invalid_confidence_level",
                  "置信水平必须大于 0 且小于 1。");
        return;
    }
    if (result.count > 3 && r < 1.0) {
        const double transformed = std::atanh(result.coefficient);
        const double width = critical / std::sqrt(static_cast<double>(result.count - 3));
        result.confidence_lower = std::tanh(transformed - width);
        result.confidence_upper = std::tanh(transformed + width);
    }
}

std::vector<std::vector<double>> invert_symmetric(
    std::vector<std::vector<double>> matrix)
{
    const std::size_t n = matrix.size();
    std::vector<std::vector<double>> inverse(n, std::vector<double>(n, 0.0));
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
            return {};
        }
        std::swap(matrix[col], matrix[pivot]);
        std::swap(inverse[col], inverse[pivot]);
        const double diag = matrix[col][col];
        for (std::size_t j = 0; j < n; ++j) {
            matrix[col][j] /= diag;
            inverse[col][j] /= diag;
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
    return inverse;
}

// Precision matrices require one common sample. Never invert the pairwise
// matrix if individual pairs used different subsets.
Matrix complete_correlations(const Matrix& columns, std::size_t& count)
{
    const std::size_t p = columns.size();
    std::size_t limit = columns.front().size();
    for (const auto& column : columns) {
        limit = std::min(limit, column.size());
    }
    Matrix complete(p);
    for (std::size_t row = 0; row < limit; ++row) {
        if (std::all_of(columns.begin(), columns.end(), [row](const auto& column) {
                return std::isfinite(column[row]);
            })) {
            for (std::size_t i = 0; i < p; ++i) {
                complete[i].push_back(columns[i][row]);
            }
        }
    }
    count = complete.front().size();
    if (count < p + 2) {
        return {};
    }
    std::vector<CenteredColumn> prepared;
    Matrix matrix(p, std::vector<double>(p));
    for (std::size_t i = 0; i < p; ++i) {
        prepared.push_back(prepare(std::move(complete[i]), CorrelationMethod::pearson));
        for (std::size_t j = 0; j <= i; ++j) {
            matrix[i][j] = matrix[j][i] = moments(prepared[i], prepared[j]).coefficient;
        }
    }
    return matrix;
}

Matrix partial_correlations(const Matrix& corr)
{
    for (const auto& row : corr) {
        if (!std::all_of(row.begin(), row.end(), [](double x) { return std::isfinite(x); })) {
            return {};
        }
    }
    const Matrix precision = invert_symmetric(corr);
    if (precision.empty()) {
        return {};
    }
    Matrix partial(corr.size(), std::vector<double>(corr.size()));
    for (std::size_t i = 0; i < corr.size(); ++i) {
        if (!(precision[i][i] > 0.0) || !std::isfinite(precision[i][i])) {
            return {};
        }
        partial[i][i] = 1.0;
        for (std::size_t j = 0; j < i; ++j) {
            const double r = -precision[i][j] / std::sqrt(precision[i][i])
                / std::sqrt(precision[j][j]);
            if (!std::isfinite(r) || std::abs(r) > 1.0 + 1.0e-12) {
                return {};
            }
            partial[i][j] = partial[j][i] = std::clamp(r, -1.0, 1.0);
        }
    }
    return partial;
}

}  // namespace

std::vector<std::vector<double>> CorrelationResult::p_value_matrix() const
{
    Matrix values(coefficients.size(), std::vector<double>(coefficients.size(), kMissing));
    for (const auto& pair : pairs) {
        if (pair.first_column != pair.second_column && pair.p_value.has_value()
            && pair.first_column < values.size() && pair.second_column < values.size()) {
            values[pair.first_column][pair.second_column] = *pair.p_value;
            values[pair.second_column][pair.first_column] = *pair.p_value;
        }
    }
    return values;
}

CorrelationResult correlation_matrix(
    const std::vector<std::vector<double>>& columns,
    CorrelationMethod method,
    double confidence_level,
    bool compute_partial)
{
    CorrelationResult result;
    result.method = method;
    result.confidence_level = confidence_level;
    const std::size_t p = columns.size();
    result.coefficients.assign(p, std::vector<double>(p, kMissing));
    result.covariances.assign(p, std::vector<double>(p, kMissing));
    result.counts.assign(p, std::vector<std::size_t>(p, 0));

    // The worksheet and graph services already align rows. Rank and center
    // each complete column once, then reuse it for covariance and correlation.
    const std::size_t n = columns.empty() ? 0 : columns.front().size();
    const bool aligned = std::all_of(columns.begin(), columns.end(), [n](const auto& column) {
        return column.size() == n && std::all_of(column.begin(), column.end(),
                                                 [](double x) { return std::isfinite(x); });
    });
    std::vector<CenteredColumn> prepared;
    if (aligned) {
        prepared.reserve(p);
        for (const auto& column : columns) {
            prepared.push_back(prepare(column, method));
        }
    }
    const double critical = critical_value(confidence_level);
    for (std::size_t i = 0; i < p; ++i) {
        for (std::size_t j = i; j < p; ++j) {
            const PairMoments stats = aligned ? moments(prepared[i], prepared[j])
                : pairwise_moments(columns[i], columns[j], method);
            result.coefficients[i][j] = result.coefficients[j][i] = stats.coefficient;
            result.covariances[i][j] = result.covariances[j][i] = stats.covariance;
            result.counts[i][j] = result.counts[j][i] = stats.count;
            result.covariance_available |= std::isfinite(stats.covariance);
            CorrelationPairResult pair;
            pair.first_column = i;
            pair.second_column = j;
            pair.count = stats.count;
            pair.coefficient = stats.coefficient;
            if (stats.out_of_range) {
                add_error(pair.diagnostics, "correlation_out_of_range",
                          "相关系数超出可表示范围，无法计算显著性和置信区间。");
            } else {
                infer(pair, critical);
            }
            for (const auto& diagnostic : pair.diagnostics) {
                const auto same_code = [&](const DiagnosticMessage& d) {
                    return d.code == diagnostic.code;
                };
                if (std::none_of(result.diagnostics.begin(), result.diagnostics.end(), same_code)) {
                    result.diagnostics.push_back(diagnostic);
                }
            }
            result.pairs.push_back(std::move(pair));
        }
    }

    if (!compute_partial) {
        return result;
    }
    if (method != CorrelationMethod::pearson) {
        add_error(result.diagnostics, "partial_pearson_only", "本轮偏相关仅支持 Pearson。");
    } else if (p < 3) {
        add_error(result.diagnostics, "partial_need_three", "偏相关至少需要三列。");
    } else {
        std::size_t count = n;
        Matrix complete;
        if (!aligned) {
            complete = complete_correlations(columns, count);
        }
        if (count < p + 2) {
            add_error(result.diagnostics, "partial_insufficient_n",
                      "偏相关需要完整行数至少为变量数+2。");
        } else {
            result.partial_coefficients = partial_correlations(
                aligned ? result.coefficients : complete);
            result.partial_available = !result.partial_coefficients.empty();
            if (!result.partial_available) {
                add_error(result.diagnostics, "partial_singular",
                          "相关矩阵不可逆，无法计算偏相关。");
            }
        }
    }
    return result;
}

}  // namespace datalab::domain::statistics
