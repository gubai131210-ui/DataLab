#include "domain/statistics/classification_cv.h"

#include "domain/statistics/measurement_moments.h"

#if __has_include("domain/statistics/analysis_cancellation.h")
#include "domain/statistics/analysis_cancellation.h"
#endif

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <queue>
#include <utility>

namespace datalab::domain::statistics {
namespace {

using Indices = std::vector<std::size_t>;
using Matrix = std::vector<std::vector<double>>;

void check_cancelled()
{
#if __has_include("domain/statistics/analysis_cancellation.h")
    check_analysis_cancellation();
#endif
}

ClassificationValidation failure(const char* code, const std::string& text)
{
    ClassificationValidation error;
    error.diagnostics.push_back({DiagnosticMessage::Severity::error, code, text});
    return error;
}

// Round-robin allocation on the class-sorted labels, then consecutive blocks
// within each class. Original worksheet order is retained in the output.
Indices stratified_folds(const Indices& labels, const Indices& counts, std::size_t folds)
{
    // Allocate folds in first-appearance order, independently of the
    // fixed class IDs used by the two estimators for tie breaking.
    Indices offset(counts.size(), labels.size());
    std::size_t start = 0;
    for (const auto c : labels) {
        if (offset[c] == labels.size()) {
            offset[c] = start;
            start += counts[c];
        }
    }
    Indices seen(counts.size());
    Indices fold(labels.size());
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto c = labels[i];
        auto position = seen[c]++;
        for (std::size_t f = 0; f < folds; ++f) {
            const auto delta = (f + folds - offset[c] % folds) % folds;
            const auto n = counts[c] / folds + (delta < counts[c] % folds ? 1 : 0);
            if (position < n) {
                fold[i] = f;
                break;
            }
            position -= n;
        }
    }
    return fold;
}

Indices grouped_folds(const Indices& groups, std::size_t folds)
{
    std::map<std::size_t, std::size_t> index;
    Indices sizes;
    Indices fold;
    fold.reserve(groups.size());
    for (const auto group : groups) {
        const auto [it, inserted] = index.emplace(group, sizes.size());
        if (inserted) {
            sizes.push_back(0);
        }
        ++sizes[it->second];
        fold.push_back(it->second);
    }
    if (sizes.size() < folds) {
        return {};
    }
    Indices order(sizes.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
        [&](auto a, auto b) { return sizes[a] > sizes[b]; });
    Indices load(folds);
    Indices assigned(sizes.size());
    for (const auto group : order) {
        const auto lightest = std::min_element(load.begin(), load.end());
        assigned[group] = static_cast<std::size_t>(lightest - load.begin());
        *lightest += sizes[group];
    }
    for (auto& f : fold) {
        f = assigned[f];
    }
    return fold;
}

// Estimate population variance on training rows only. Dropping a feature
// constant in training also avoids learning its range from held-out rows.
bool standardize(const Matrix& x, const Indices& train, Matrix& z, bool& dropped)
{
    std::vector<double> column(train.size());
    for (auto& row : z) {
        row.clear();
    }
    for (std::size_t j = 0; j < x.front().size(); ++j) {
        check_cancelled();
        for (std::size_t i = 0; i < train.size(); ++i) {
            column[i] = x[train[i]][j];
        }
        const auto center = detail::measurement_center(column);
        detail::CompensatedSum squares;
        for (const auto value : column) {
            const auto delta = center.deviation(value);
            squares.add(delta * delta);
        }
        const auto sd = std::sqrt(squares.value() / train.size());
        if (sd == 0.0L) {
            dropped = true;
            continue;
        }
        for (std::size_t i = 0; i < x.size(); ++i) {
            const double value = static_cast<double>(center.deviation(x[i][j]) / sd);
            if (!std::isfinite(value)) {
                return false;
            }
            z[i].push_back(value);
        }
    }
    return true;
}

bool gaussian_nb(const Matrix& z, const Indices& y, const Indices& train,
                 const Indices& test, const Indices& counts, Indices& predictions)
{
    const auto p = z.front().size();
    Matrix mean(counts.size(), std::vector<double>(p));
    Matrix variance(counts.size(), std::vector<double>(p));
    for (const auto i : train) {
        for (std::size_t j = 0; j < p; ++j) {
            mean[y[i]][j] += z[i][j];
        }
    }
    for (std::size_t c = 0; c < counts.size(); ++c) {
        for (auto& value : mean[c]) {
            value /= counts[c];
        }
    }
    for (const auto i : train) {
        for (std::size_t j = 0; j < p; ++j) {
            const double delta = z[i][j] - mean[y[i]][j];
            variance[y[i]][j] += delta * delta;
        }
    }
    std::vector<double> intercept(counts.size());
    for (std::size_t c = 0; c < counts.size(); ++c) {
        intercept[c] = std::log(static_cast<double>(counts[c]) / train.size());
        for (auto& value : variance[c]) {
            // Largest training feature variance after standardization is one.
            value = value / counts[c] + 1.0e-9;
            intercept[c] -= 0.5 * std::log(value);
        }
    }
    // A density shared by all classes cancels in every posterior ratio.
    // Retaining a huge common term can round genuinely different scores to a tie.
    Indices informative;
    for (std::size_t j = 0; j < p; ++j) {
        for (std::size_t c = 1; c < counts.size(); ++c) {
            if (mean[c][j] != mean[0][j] || variance[c][j] != variance[0][j]) {
                informative.push_back(j);
                break;
            }
        }
    }
    for (const auto i : test) {
        check_cancelled();
        double best = -std::numeric_limits<double>::infinity();
        for (std::size_t c = 0; c < counts.size(); ++c) {
            double score = intercept[c];
            for (const auto j : informative) {
                const double delta = z[i][j] - mean[c][j];
                score -= 0.5 * delta * delta / variance[c][j];
            }
            if (score > best) {
                predictions[i] = c;
                best = score;
            }
        }
        if (!std::isfinite(best)) {
            return false;
        }
    }
    return true;
}

// Exact kd-tree search for low-dimensional readings. Partition only row
// indices and use the same bounded heap for leaves and the linear fallback.
class NeighborSearch {
public:
    NeighborSearch(const Matrix& z, const Indices& train, std::size_t k)
        : z_(z), order_(train), k_(k),
          indexed_(z.front().size() <= 12 && train.size() >= 128 && k <= train.size() / 4)
    {
        if (indexed_) {
            partition(0, order_.size(), 0);
        }
    }

    // Reuse one exact neighbour search for every prefix of the ordered K grid.
    bool score_grid(const std::vector<double>& x, const Indices& labels, std::size_t truth,
                    const Indices& grid, Indices& votes, std::vector<Indices>& hits) const
    {
        Heap nearest;
        visit(0, order_.size(), 0, x, nearest);
        if (!std::isfinite(nearest.top().distance)) {
            return false;
        }
        std::fill(votes.begin(), votes.end(), 0);
        Indices ranked(nearest.size());
        while (!nearest.empty()) {
            ranked[nearest.size() - 1] = labels[nearest.top().row];
            nearest.pop();
        }
        std::size_t used = 0;
        for (std::size_t j = 0; j < grid.size(); ++j) {
            while (used < grid[j]) {
                ++votes[ranked[used++]];
            }
            const auto predicted = std::max_element(votes.begin(), votes.end()) - votes.begin();
            hits[j][truth] += static_cast<std::size_t>(predicted) == truth;
        }
        return true;
    }

    bool predict(const std::vector<double>& x, const Indices& labels, Indices& votes,
                 std::size_t& prediction) const
    {
        Heap nearest;
        visit(0, order_.size(), 0, x, nearest);
        if (!std::isfinite(nearest.top().distance)) {
            return false;
        }
        std::fill(votes.begin(), votes.end(), 0);
        while (!nearest.empty()) {
            ++votes[labels[nearest.top().row]];
            nearest.pop();
        }
        prediction = static_cast<std::size_t>(
            std::max_element(votes.begin(), votes.end()) - votes.begin());
        return true;
    }

private:
    struct Neighbor {
        double distance;
        double remainder;
        std::size_t row;

        bool operator<(const Neighbor& other) const
        {
            if (distance != other.distance) {
                return distance < other.distance;
            }
            if (remainder != other.remainder) {
                return remainder < other.remainder;
            }
            return row < other.row;
        }
    };
    using Heap = std::priority_queue<Neighbor>;
    static constexpr std::size_t leaf_size = 24;

    void partition(std::size_t first, std::size_t end, std::size_t axis)
    {
        if (end - first <= leaf_size) {
            return;
        }
        check_cancelled();
        const auto mid = first + (end - first) / 2;
        std::nth_element(order_.begin() + first, order_.begin() + mid, order_.begin() + end,
            [&](auto a, auto b) { return z_[a][axis] < z_[b][axis]; });
        const auto next = (axis + 1) % z_.front().size();
        partition(first, mid, next);
        partition(mid + 1, end, next);
    }

    void consider(std::size_t row, const std::vector<double>& x, Heap& nearest) const
    {
        // Store the low part as a secondary key. Adding it back to a large
        // common distance alone can erase the distinction between two neighbours.
        double squared = 0.0;
        double correction = 0.0;
        for (std::size_t j = 0; j < x.size(); ++j) {
            const double delta = x[j] - z_[row][j];
            const double term = delta * delta;
            const double next = squared + term;
            if (!std::isfinite(next)) {
                squared = std::numeric_limits<double>::infinity();
                correction = 0.0;
                break;
            }
            correction += squared >= term ? (squared - next) + term : (term - next) + squared;
            squared = next;
            if (nearest.size() == k_ && squared + correction > nearest.top().distance) {
                return;
            }
        }
        const double distance = squared + correction;
        const double remainder = std::isfinite(distance) ? (squared - distance) + correction : 0.0;
        const Neighbor candidate{distance, remainder, row};
        if (nearest.size() < k_) {
            nearest.push(candidate);
        } else if (candidate < nearest.top()) {
            nearest.pop();
            nearest.push(candidate);
        }
    }

    void visit(std::size_t first, std::size_t end, std::size_t axis,
               const std::vector<double>& x, Heap& nearest) const
    {
        if (!indexed_ || end - first <= leaf_size) {
            for (auto pos = first; pos < end; ++pos) {
                consider(order_[pos], x, nearest);
            }
            return;
        }
        const auto mid = first + (end - first) / 2;
        const auto row = order_[mid];
        const double delta = x[axis] - z_[row][axis];
        const auto next = (axis + 1) % x.size();
        const bool left = delta <= 0.0;
        visit(left ? first : mid + 1, left ? mid : end, next, x, nearest);
        consider(row, x, nearest);
        // Equality must explore the opposite side to preserve worksheet-order ties.
        if (nearest.size() < k_ || delta * delta <= nearest.top().distance) {
            visit(left ? mid + 1 : first, left ? end : mid, next, x, nearest);
        }
    }

    const Matrix& z_;
    Indices order_;
    std::size_t k_;
    bool indexed_;
};

bool knn(const Matrix& z, const Indices& y, const Indices& train, const Indices& test,
         std::size_t classes, std::size_t k, Indices& predictions)
{
    const NeighborSearch search(z, train, k);
    Indices votes(classes);
    for (const auto i : test) {
        check_cancelled();
        if (!search.predict(z[i], y, votes, predictions[i])) {
            return false;
        }
    }
    return true;
}

// The outer test rows never enter this workspace, even during scaling.
bool select_neighbors(const Matrix& x, const Indices& y, const Indices& groups,
                      const Indices& outer_train, const Indices& support, std::size_t& selected)
{
    Matrix local;
    Indices labels, batches;
    local.reserve(outer_train.size());
    labels.reserve(outer_train.size());
    for (const auto i : outer_train) {
        local.push_back(x[i]);
        labels.push_back(y[i]);
        if (!groups.empty()) {
            batches.push_back(groups[i]);
        }
    }
    const std::size_t n = local.size();
    auto folds = std::min<std::size_t>(3, *std::min_element(support.begin(), support.end()));
    if (folds < 2) {
        return false;
    }
    Indices fold;
    if (batches.empty()) {
        fold = stratified_folds(labels, support, folds);
    } else {
        fold = grouped_folds(batches, folds);
        if (fold.empty() && folds == 3) {
            folds = 2;
            fold = grouped_folds(batches, folds);
        }
        if (fold.empty()) {
            return false;
        }
    }

    Indices held(folds);
    for (const auto f : fold) {
        ++held[f];
    }
    const auto limit = n - *std::max_element(held.begin(), held.end());
    Indices grid{1, 3, 5, 9, 15, 25};
    grid.erase(std::upper_bound(grid.begin(), grid.end(), limit), grid.end());
    if (grid.empty()) {
        return false;
    }
    const auto classes = support.size();
    std::vector<Indices> hits(grid.size(), Indices(classes));
    Matrix z(n);
    Indices votes(classes);
    for (std::size_t f = 0; f < folds; ++f) {
        Indices train, test;
        auto remaining = support;
        for (std::size_t i = 0; i < n; ++i) {
            if (fold[i] == f) {
                test.push_back(i);
                --remaining[labels[i]];
            } else {
                train.push_back(i);
            }
        }
        bool dropped = false;
        if (std::find(remaining.begin(), remaining.end(), 0) != remaining.end()
            || !standardize(local, train, z, dropped) || z.front().empty()) {
            return false;
        }
        const NeighborSearch search(z, train, grid.back());
        for (const auto i : test) {
            check_cancelled();
            if (!search.score_grid(z[i], labels, labels[i], grid, votes, hits)) {
                return false;
            }
        }
    }
    // Compare pooled out-of-fold recall, even for validation folds missing a class.
    long double best = -1.0L;
    for (std::size_t j = 0; j < grid.size(); ++j) {
        long double recall = 0.0L;
        for (std::size_t c = 0; c < classes; ++c) {
            recall += static_cast<long double>(hits[j][c]) / support[c];
        }
        const long double score = recall / classes;
        if (score > best + 1.0e-14L) {
            best = score;
            selected = grid[j];
        }
    }
    return true;
}

void summarize(ValidatedClassifier& model, const Indices& labels, std::size_t count)
{
    model.classes.resize(count);
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto actual = labels[i];
        const auto predicted = model.predictions[i];
        ++model.confusion[{actual, predicted}];
        ++model.classes[actual].support;
        ++model.classes[predicted].predicted;
        if (actual == predicted) {
            ++model.classes[actual].correct;
        } else {
            ++model.score.errors;
        }
    }
    model.score.accuracy = static_cast<double>(labels.size() - model.score.errors) / labels.size();
    for (auto& metrics : model.classes) {
        metrics.recall = static_cast<double>(metrics.correct) / metrics.support;
        metrics.f1 = 2.0 * metrics.correct / (metrics.support + metrics.predicted);
        model.score.balanced_accuracy += metrics.recall;
        model.score.macro_f1 += metrics.f1;
    }
    model.score.balanced_accuracy /= count;
    model.score.macro_f1 /= count;
}

}  // namespace

ClassificationValidation validate_classifiers(
    const Matrix& x, const Indices& y, const Indices& batches,
    const DiscriminantConfiguration& options)
{
    const auto n = x.size();
    const auto folds = options.folds;
    const bool automatic = options.method == "knn_auto";
    const bool use_knn = automatic || options.method == "compare" || options.method == "knn";
    const bool use_nb = options.method == "compare" || options.method == "gaussian_nb";
    if (!use_knn && !use_nb) {
        return failure("cv_method", "请选择分类验证方法。");
    }
    if (n == 0 || n != y.size() || x.front().empty()
        || (!batches.empty() && batches.size() != n)) {
        return failure("cv_rows", "需要完整且对齐的类别、数值特征和可选批次。");
    }
    if (folds < 2 || folds > 20 || folds > n) {
        return failure("cv_folds", "折数须为 2 至 20 的整数，且不能超过有效样本量。");
    }
    const auto largest = *std::max_element(y.begin(), y.end());
    if (largest == 0 || largest >= n) {
        return failure("cv_classes", "有效数据至少需要两个类别，请检查类别列。");
    }
    Indices counts(largest + 1);
    for (std::size_t i = 0; i < n; ++i) {
        if (x[i].size() != x.front().size()
            || !std::all_of(x[i].begin(), x[i].end(), [](double v) { return std::isfinite(v); })) {
            return failure("cv_input", "特征列数不一致或含无效数值。");
        }
        ++counts[y[i]];
    }
    const auto smallest = *std::min_element(counts.begin(), counts.end());
    if (smallest < (batches.empty() ? folds : 2)) {
        return failure("cv_small_class", "最少的类别有 " + std::to_string(smallest)
            + " 行。分层验证要求每类至少达到折数，按批次验证要求每类覆盖多个批次。");
    }
    ClassificationValidation result;
    result.fold = batches.empty() ? stratified_folds(y, counts, folds)
                                  : grouped_folds(batches, folds);
    if (result.fold.empty()) {
        return failure("cv_batches", "有效批次数少于折数，请减少折数或补充不同批次。");
    }
    for (const auto* method : {"gaussian_nb", "knn"}) {
        if (options.method == "compare" || options.method == method
            || (automatic && std::string(method) == "knn")) {
            auto& model = result.models.emplace_back();
            model.score.method = method;
            model.predictions.resize(n);
        }
    }
    bool dropped = false;
    Matrix z(n);
    for (std::size_t f = 0; f < folds; ++f) {
        Indices train;
        Indices test;
        auto sizes = counts;
        for (std::size_t i = 0; i < n; ++i) {
            if (result.fold[i] == f) {
                test.push_back(i);
                --sizes[y[i]];
            } else {
                train.push_back(i);
            }
        }
        const auto prefix = "第 " + std::to_string(f + 1) + " 折";
        if (std::find(sizes.begin(), sizes.end(), 0) != sizes.end()) {
            return failure("cv_missing_class", prefix + "训练集缺少类别，请检查各批次的类别分布。");
        }
        auto k = options.neighbors;
        if (automatic) {
            if (!select_neighbors(x, y, batches, train, sizes, k)) {
                return failure("cv_inner_unavailable", prefix
                    + "无法在训练数据内部选 K。请检查类别和批次覆盖、常量列及数值范围，或指定固定 K。");
            }
            result.selected_neighbors.push_back(k);
        }
        if (use_knn && (k == 0 || k > train.size())) {
            return failure("cv_neighbors", prefix + "训练集有 " + std::to_string(train.size())
                + " 行。邻居数须为正整数且不能超过训练行数。");
        }
        const auto range_error = [&]() {
            return failure("cv_range", prefix + "数值超出计算范围，请核对异常读数。");
        };
        if (!standardize(x, train, z, dropped)) {
            return range_error();
        }
        if (z.front().empty()) {
            return failure("cv_constant", prefix + "训练集的所有特征均为常量，无法区分类别。");
        }
        if (use_nb && !gaussian_nb(z, y, train, test, sizes, result.models.front().predictions)) {
            return range_error();
        }
        if (use_knn && !knn(z, y, train, test, counts.size(), k,
                            result.models.back().predictions)) {
            return range_error();
        }
    }
    for (auto& model : result.models) {
        summarize(model, y, counts.size());
    }
    if (dropped) {
        result.diagnostics.push_back({DiagnosticMessage::Severity::info, "cv_constant_column",
            "部分特征在训练折内无变化，已在相应折中忽略。"});
    }
    return result;
}

}  // namespace datalab::domain::statistics
