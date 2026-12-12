#include "domain/statistics/discriminant.h"

#include "domain/statistics/model_scale.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace datalab::domain::statistics {
namespace {

bool invert_matrix(
    std::vector<std::vector<double>> matrix,
    std::vector<std::vector<double>>& inverse)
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

}  // namespace

DiscriminantResult linear_discriminant(
    const std::vector<std::size_t>& class_index,
    const std::vector<std::vector<double>>& raw,
    const std::vector<std::string>& class_labels)
{
    DiscriminantResult result;
    result.class_labels = class_labels;
    if (class_index.size() < 4 || raw.size() != class_index.size()
        || raw.empty() || raw.front().empty()
        || class_labels.size() < 2) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "lda_invalid",
            "线性判别需要 ≥2 类、≥1 预测变量与足够观测。"});
        return result;
    }
    const std::size_t p = raw.front().size();
    const std::size_t c = class_labels.size();
    result.predictor_count = p;
    result.class_count = c;
    result.observation_count = class_index.size();
    result.class_sizes.assign(c, 0);
    result.class_means.assign(c, std::vector<double>(p, 0.0));
    for (std::size_t i = 0; i < class_index.size(); ++i) {
        const std::size_t cls = class_index[i];
        if (cls >= c || raw[i].size() != p) {
            result.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "lda_bad_row",
                "类别编码或预测行列不一致。"});
            return result;
        }
        ++result.class_sizes[cls];
        for (std::size_t j = 0; j < p; ++j) {
            if (!std::isfinite(raw[i][j])) {
                result.diagnostics.push_back({
                    DiagnosticMessage::Severity::error, "lda_non_finite",
                    "预测变量包含非有限值。"});
                return result;
            }
        }
    }
    for (std::size_t cls = 0; cls < c; ++cls) {
        if (result.class_sizes[cls] < 2) {
            result.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "lda_small_class",
                "每个类至少需要 2 个观测。"});
            return result;
        }
    }

    // Work in nearby binary coordinates per column. The absolute pivot test
    // and discriminant scores must be insensitive to units and instrument zero.
    auto predictors = raw;
    auto means = result.class_means;
    auto anchors = result.class_means;
    std::vector<std::vector<long double>> offsets(c, std::vector<long double>(p));
    std::vector<double> column(raw.size());
    std::vector<std::vector<double>> values(c);
    for (std::size_t j = 0; j < p; ++j) {
        for (std::size_t i = 0; i < raw.size(); ++i) {
            column[i] = raw[i][j];
        }
        const detail::ModelScale scale(column);
        for (std::size_t i = 0; i < raw.size(); ++i) {
            predictors[i][j] = scale(raw[i][j]);
            values[class_index[i]].push_back(raw[i][j]);
        }
        for (std::size_t cls = 0; cls < c; ++cls) {
            // Retain the fraction smaller than one ULP of a displayed mean.
            // A distant third class can put two local means in the same double.
            const auto center = detail::measurement_center(values[cls]);
            const auto [main, remainder] = center.mean_parts();
            anchors[cls][j] = scale(main);
            offsets[cls][j] = std::ldexp(remainder, -scale.exponent);
            means[cls][j] = static_cast<double>(anchors[cls][j] + offsets[cls][j]);
            result.class_means[cls][j] = center.mean();
            values[cls].clear();
        }
    }

    const auto difference = [&](std::size_t row, std::size_t cls, std::size_t j) {
        const auto delta = static_cast<long double>(predictors[row][j]) - anchors[cls][j];
        return delta - offsets[cls][j];
    };
    std::vector<double> delta(p);
    std::vector<std::vector<double>> pooled(p, std::vector<double>(p, 0.0));
    for (std::size_t i = 0; i < class_index.size(); ++i) {
        for (std::size_t j = 0; j < p; ++j) {
            delta[j] = static_cast<double>(difference(i, class_index[i], j));
        }
        for (std::size_t a = 0; a < p; ++a) {
            for (std::size_t b = 0; b <= a; ++b) {
                pooled[a][b] += delta[a] * delta[b];
            }
        }
    }
    const double denom =
        static_cast<double>(class_index.size() - c);
    if (!(denom > 0.0)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "lda_df",
            "合并协方差自由度不足。"});
        return result;
    }
    for (std::size_t a = 0; a < p; ++a) {
        for (std::size_t b = 0; b <= a; ++b) {
            pooled[a][b] /= denom;
            pooled[b][a] = pooled[a][b];
        }
    }
    // Factor the within-class correlation matrix, so a large separation
    // between classes does not masquerade as a singular within-class fit.
    std::vector<double> within(p);
    for (std::size_t j = 0; j < p; ++j) {
        within[j] = std::sqrt(pooled[j][j]);
        if (!(within[j] > 0.0)) {
            result.diagnostics.push_back({
                DiagnosticMessage::Severity::error, "lda_singular",
                "有预测列在每个类别内均无波动，请移除该列。"});
            return result;
        }
        for (auto& mean : means) {
            mean[j] /= within[j];
        }
    }
    for (std::size_t a = 0; a < p; ++a) {
        for (std::size_t b = 0; b < p; ++b) {
            pooled[a][b] = (pooled[a][b] / within[a]) / within[b];
        }
    }
    std::vector<std::vector<double>> inv;
    if (!invert_matrix(pooled, inv)) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "lda_singular",
            "合并协方差奇异。"});
        return result;
    }

    result.predicted.assign(class_index.size(), 0);
    result.confusion.assign(c, std::vector<std::size_t>(c, 0));
    std::size_t correct = 0;
    // A single two-class Fisher direction cannot describe a multiclass projection.
    std::vector<double> fisher(p, 0.0);
    if (c == 2) {
        result.ld1.assign(class_index.size(), 0.0);
        std::vector<double> diff(p, 0.0);
        for (std::size_t j = 0; j < p; ++j) {
            diff[j] = means[1][j] - means[0][j];
        }
        for (std::size_t a = 0; a < p; ++a) {
            for (std::size_t b = 0; b < p; ++b) {
                fisher[a] += inv[a][b] * diff[b];
            }
        }
    }
    // Class-specific squared distances avoid subtracting large, almost
    // equal linear scores when another class lies far from a close pair.
    std::vector<double> log_prior(c);
    for (std::size_t cls = 0; cls < c; ++cls) {
        log_prior[cls] = std::log(static_cast<double>(result.class_sizes[cls]) / class_index.size());
    }
    for (std::size_t i = 0; i < class_index.size(); ++i) {
        std::size_t best = 0;
        double best_score = -std::numeric_limits<double>::infinity();
        for (std::size_t cls = 0; cls < c; ++cls) {
            for (std::size_t j = 0; j < p; ++j) {
                delta[j] = static_cast<double>(difference(i, cls, j) / within[j]);
            }
            detail::CompensatedSum distance;
            for (std::size_t j = 0; j < p; ++j) {
                distance.add(delta[j] * std::inner_product(
                    inv[j].begin(), inv[j].end(), delta.begin(), 0.0L));
            }
            const auto score = static_cast<double>(log_prior[cls] - 0.5L * distance.value());
            if (!std::isfinite(score)) {
                result.predicted.clear();
                result.confusion.clear();
                result.ld1.clear();
                result.ld2.clear();
                result.diagnostics.push_back({
                    DiagnosticMessage::Severity::error, "lda_range", "判别得分超出可计算范围。"});
                return result;
            }
            if (score > best_score) {
                best_score = score;
                best = cls;
            }
        }
        result.predicted[i] = best;
        ++result.confusion[class_index[i]][best];
        if (best == class_index[i]) {
            ++correct;
        }
        if (!result.ld1.empty()) {
            for (std::size_t j = 0; j < p; ++j) {
                result.ld1[i] += fisher[j] * (predictors[i][j] / within[j]);
            }
        }
    }
    const auto useful_axis = [](const std::vector<double>& scores) {
        if (scores.empty() || !std::all_of(scores.begin(), scores.end(),
                [](double value) { return std::isfinite(value); })) {
            return false;
        }
        const auto bounds = std::minmax_element(scores.begin(), scores.end());
        return *bounds.first < *bounds.second;
    };
    if (!useful_axis(result.ld1)) {
        result.ld1.clear();
        result.ld2.clear();
    } else if (!useful_axis(result.ld2)) {
        result.ld2.clear();
    }
    result.train_accuracy =
        static_cast<double>(correct) / static_cast<double>(class_index.size());
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "lda_scope",
        "线性判别（等协方差）；非 Minitab golden；不做 QDA。"});
    return result;
}

}  // namespace datalab::domain::statistics
