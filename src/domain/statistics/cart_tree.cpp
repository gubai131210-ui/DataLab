#include "domain/statistics/cart_tree.h"
#include "domain/statistics/measurement_moments.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <numeric>

namespace datalab::domain::statistics {
namespace {

double gini_impurity(const std::vector<std::size_t>& counts, std::size_t n)
{
    if (n == 0) {
        return 0.0;
    }
    double impurity = 1.0;
    for (std::size_t count : counts) {
        const double p = static_cast<double>(count) / static_cast<double>(n);
        impurity -= p * p;
    }
    return impurity;
}

struct Split {
    long double gain = 0.0L;
    std::size_t variable = 0;
    double threshold = 0.0;
};

// One sweep per sorted feature. Move one row at a time and score only gaps
// between distinct readings. Child row vectors are built once, after selection.
void scan_splits(const std::vector<std::size_t>& ordered, std::size_t variable,
                 const std::vector<std::vector<double>>& x, const std::vector<double>& y,
                 const std::vector<std::size_t>& counts, const detail::CenteredScale* center,
                 std::size_t min_leaf, long double impurity, Split& best)
{
    auto right = counts;
    std::vector<std::size_t> left(counts.size());
    long double left_sq = 0.0L;
    long double right_sq = 0.0L;
    for (const auto count : counts) {
        right_sq += static_cast<long double>(count) * count;
    }
    const long double parent_sq = right_sq;
    detail::CompensatedSum left_sum;
    const auto n = ordered.size();
    for (std::size_t pos = 1; pos <= n - min_leaf; ++pos) {
        const auto row = ordered[pos - 1];
        if (center) {
            left_sum.add(center->deviation(y[row]));
        } else {
            const auto label = static_cast<std::size_t>(y[row]);
            left_sq += 2.0L * left[label] + 1.0L;
            right_sq -= 2.0L * right[label] - 1.0L;
            ++left[label];
            --right[label];
        }
        const double lo = x[row][variable];
        const double hi = x[ordered[pos]][variable];
        if (pos < min_leaf || !(lo < hi)) {
            continue;
        }
        // Regression uses the between-child sum of squares in centered units.
        // Classification uses parent Gini minus the weighted child Gini.
        const long double gain = center
            ? left_sum.value() * left_sum.value() * n / pos / (n - pos)
            : (left_sq / pos + right_sq / (n - pos) - parent_sq / n) / n;
        if (gain > best.gain && gain > 32.0L * std::numeric_limits<double>::epsilon() * impurity) {
            const double midpoint = 0.5 * lo + 0.5 * hi;
            // Adjacent doubles may round their midpoint up to the right value.
            best = {gain, variable, midpoint >= lo && midpoint < hi ? midpoint : lo};
        }
    }
}

std::size_t majority_class(const std::vector<std::size_t>& counts)
{
    std::size_t best = 0;
    for (std::size_t index = 1; index < counts.size(); ++index) {
        if (counts[index] > counts[best]) {
            best = index;
        }
    }
    return best;
}

}  // namespace

CartTreeResult fit_cart_tree(
    const std::vector<std::vector<double>>& predictors,
    const std::vector<double>& response,
    const std::vector<std::string>& class_labels,
    const std::vector<std::string>& predictor_names,
    const CartTreeOptions& options)
{
    CartTreeResult result;
    result.task = options.task;
    result.max_depth = options.max_depth;
    result.predictor_names = predictor_names;
    result.class_labels = class_labels;

    if (predictors.empty() || predictors.size() != response.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "cart_empty",
            "CART 需要预测矩阵与响应对齐且非空。"});
        return result;
    }
    const std::size_t predictor_count = predictors.front().size();
    result.predictor_count = predictor_count;
    if (predictor_count == 0) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "cart_no_predictors",
            "至少需要一个数值预测变量。"});
        return result;
    }

    if (options.min_leaf == 0 || options.features_per_split > predictor_count) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "cart_invalid_split",
            "最小叶节点样本数须大于零，每次分裂的候选变量数不能超过总变量数。"});
        return result;
    }
    std::vector<std::size_t> keep;
    keep.reserve(response.size());
    for (std::size_t row = 0; row < response.size(); ++row) {
        if (!std::isfinite(response[row]) || predictors[row].size() != predictor_count) {
            continue;
        }
        bool finite = true;
        for (double value : predictors[row]) {
            if (!std::isfinite(value)) {
                finite = false;
                break;
            }
        }
        if (!finite) {
            continue;
        }
        if (options.task == CartTask::classification) {
            if (response[row] < 0.0 || response[row] >= static_cast<double>(class_labels.size())
                || std::trunc(response[row]) != response[row]) {
                continue;
            }
        }
        keep.push_back(row);
    }
    result.valid_rows = keep;
    result.observation_count = keep.size();
    if (keep.size() < options.min_leaf) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "cart_insufficient_n",
            "有效观测数小于最小叶节点样本数。"});
        return result;
    }

    result.variable_importance.assign(predictor_count, 0.0);
    const std::size_t class_count =
        options.task == CartTask::classification ? class_labels.size() : 0;

    struct WorkItem {
        std::vector<std::size_t> indices;
        int parent_id = -1;
        std::size_t depth = 0;
        bool is_left = true;
    };

    std::mt19937 split_rng(options.split_seed);
    std::vector<std::size_t> variables(predictor_count);
    std::iota(variables.begin(), variables.end(), 0);
    const auto mtry = options.features_per_split == 0 ? predictor_count : options.features_per_split;
    int tree_exponent = 0;
    std::vector<WorkItem> stack;
    stack.push_back({keep, -1, 0, true});

    while (!stack.empty()) {
        WorkItem item = std::move(stack.back());
        stack.pop_back();
        CartNode node;
        node.id = static_cast<int>(result.nodes.size());
        node.parent_id = item.parent_id;
        node.depth = item.depth;
        node.n = item.indices.size();

        if (item.parent_id >= 0 && item.parent_id < static_cast<int>(result.nodes.size())) {
            if (item.is_left) {
                result.nodes[static_cast<std::size_t>(item.parent_id)].left_child = node.id;
            } else {
                result.nodes[static_cast<std::size_t>(item.parent_id)].right_child = node.id;
            }
        }

        std::vector<std::size_t> counts(class_count);
        std::optional<detail::CenteredScale> center;
        long double impurity = 0.0L;
        if (options.task == CartTask::classification) {
            for (std::size_t index : item.indices) {
                ++counts[static_cast<std::size_t>(response[index])];
            }
            impurity = node.impurity = gini_impurity(counts, node.n);
            const std::size_t predicted = majority_class(counts);
            node.prediction = static_cast<double>(predicted);
            node.prediction_label = class_labels[predicted];
        } else {
            std::vector<double> values;
            values.reserve(node.n);
            for (std::size_t index : item.indices) {
                values.push_back(response[index]);
            }
            center = detail::measurement_center(values);
            if (node.id == 0) {
                tree_exponent = center->exponent();
            }
            detail::CompensatedSum squares;
            for (const double value : values) {
                const auto delta = center->deviation(value);
                squares.add(delta * delta);
            }
            impurity = squares.value();
            node.impurity = detail::restore_moment(impurity, 2 * center->exponent());
            node.prediction = center->mean();
        }

        Split best;
        if (item.depth < options.max_depth && node.n / 2 >= options.min_leaf && impurity > 0.0L) {
            if (mtry < predictor_count) {
                std::shuffle(variables.begin(), variables.end(), split_rng);
            }
            auto ordered = item.indices;
            for (std::size_t j = 0; j < mtry; ++j) {
                const auto variable = variables[j];
                std::sort(ordered.begin(), ordered.end(), [&](auto a, auto b) {
                    const double x = predictors[a][variable];
                    const double y = predictors[b][variable];
                    return x == y ? a < b : x < y;
                });
                scan_splits(ordered, variable, predictors, response, counts,
                            center ? &*center : nullptr, options.min_leaf, impurity, best);
            }
        }
        if (best.gain > 0.0L) {
            std::vector<std::size_t> best_left;
            std::vector<std::size_t> best_right;
            for (const auto row : item.indices) {
                auto& child = predictors[row][best.variable] <= best.threshold ? best_left : best_right;
                child.push_back(row);
            }
            node.is_leaf = false;
            node.split_variable = best.variable;
            node.split_threshold = best.threshold;
            // Weight Gini by node size. Regression gains already include node size;
            // put them in common units before computing relative importance.
            const long double importance = center
                ? std::ldexp(best.gain, 2 * (center->exponent() - tree_exponent))
                : best.gain * node.n;
            result.variable_importance[best.variable] += static_cast<double>(importance);
            result.nodes.push_back(node);
            stack.push_back({std::move(best_right), node.id, item.depth + 1, false});
            stack.push_back({std::move(best_left), node.id, item.depth + 1, true});
        } else {
            node.is_leaf = true;
            result.nodes.push_back(node);
            ++result.leaf_count;
        }
    }

    result.node_count = result.nodes.size();
    double importance_sum = 0.0;
    for (double value : result.variable_importance) {
        importance_sum += value;
    }
    if (importance_sum > 0.0) {
        for (double& value : result.variable_importance) {
            value /= importance_sum;
        }
        const auto top = static_cast<std::size_t>(
            std::distance(result.variable_importance.cbegin(),
                          std::max_element(result.variable_importance.cbegin(),
                                           result.variable_importance.cend())));
        if (top < predictor_names.size()) {
            result.top_variable = predictor_names[top];
        } else {
            result.top_variable = "X" + std::to_string(top + 1);
        }
    }

    auto predict_one = [&](const std::vector<double>& row) -> const CartNode& {
        const CartNode* current = &result.nodes.front();
        while (!current->is_leaf) {
            const std::size_t variable = *current->split_variable;
            const int child = row[variable] <= *current->split_threshold
                ? current->left_child : current->right_child;
            if (child < 0 || child >= static_cast<int>(result.nodes.size())) {
                break;
            }
            current = &result.nodes[static_cast<std::size_t>(child)];
        }
        return *current;
    };

    result.fitted.assign(response.size(), std::numeric_limits<double>::quiet_NaN());
    result.fitted_labels.assign(response.size(), "");
    if (options.task == CartTask::classification) {
        result.confusion.assign(class_count, std::vector<std::size_t>(class_count, 0));
    }
    std::size_t correct = 0;
    detail::ScaledSquares errors;
    for (std::size_t index : keep) {
        const CartNode& leaf = predict_one(predictors[index]);
        result.fitted[index] = leaf.prediction;
        result.fitted_labels[index] = leaf.prediction_label;
        if (options.task == CartTask::classification) {
            const auto actual = static_cast<std::size_t>(std::llround(response[index]));
            const auto predicted = static_cast<std::size_t>(std::llround(leaf.prediction));
            if (actual < class_count && predicted < class_count) {
                ++result.confusion[actual][predicted];
            }
            if (actual == predicted) {
                ++correct;
            }
        } else {
            errors.add(static_cast<long double>(response[index]) - leaf.prediction);
        }
    }
    if (options.task == CartTask::classification) {
        result.train_metric =
            keep.empty() ? 0.0
                         : static_cast<double>(correct) / static_cast<double>(keep.size());
    } else {
        result.train_metric =
            keep.empty() ? 0.0
                         : errors.root_mean(keep.size());
    }
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "cart_scope",
        "自研 CART 单树；非 Minitab TreeNet/Random Forests 数值对齐；本轮无成本复杂度剪枝。"});
    return result;
}

}  // namespace datalab::domain::statistics
