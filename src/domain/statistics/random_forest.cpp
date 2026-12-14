#include "domain/statistics/random_forest.h"
#include "domain/statistics/measurement_moments.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace datalab::domain::statistics {
namespace {

std::size_t majority_index(const std::vector<std::size_t>& votes)
{
    std::size_t best = 0;
    for (std::size_t index = 1; index < votes.size(); ++index) {
        if (votes[index] > votes[best]) {
            best = index;
        }
    }
    return best;
}

}  // namespace

RandomForestResult fit_random_forest(
    const std::vector<std::vector<double>>& predictors,
    const std::vector<double>& response,
    const std::vector<std::string>& class_labels,
    const std::vector<std::string>& predictor_names,
    const RandomForestOptions& options)
{
    RandomForestResult result;
    result.task = options.task;
    result.max_depth = options.max_depth;
    result.predictor_names = predictor_names;
    result.class_labels = class_labels;

    if (predictors.empty() || predictors.size() != response.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "rf_empty",
            "随机森林需要预测矩阵与响应对齐且非空。"});
        return result;
    }
    const std::size_t predictor_count = predictors.front().size();
    result.predictor_count = predictor_count;
    if (predictor_count == 0 || options.n_trees == 0 || options.min_leaf == 0
        || options.features_per_split > predictor_count) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "rf_invalid",
            "预测列数、树数和最小叶节点样本数须为正数，每次抽取的特征数不能超过预测列数。"});
        return result;
    }

    const bool classification = options.task == CartTask::classification;
    const auto default_count = classification
        ? static_cast<std::size_t>(std::sqrt(static_cast<double>(predictor_count)))
        : std::max<std::size_t>(1, predictor_count / 3);
    result.features_per_split = options.features_per_split == 0 ? default_count : options.features_per_split;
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
            DiagnosticMessage::Severity::error, "rf_insufficient_n",
            "有效观测过少，无法拟合随机森林。"});
        return result;
    }

    if (classification && std::all_of(keep.begin(), keep.end(), [&](std::size_t i) {
            return response[i] == response[keep.front()];
        })) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "rf_single_class",
            "剔除无效行后，分类任务至少需要两个响应类别。"});
        return result;
    }
    // Scale the votes only for aggregation, leaving the bootstrap fits independent.
    int sum_exponent = 0;
    if (!classification) {
        for (const auto i : keep) {
            int exponent = 0;
            std::frexp(response[i], &exponent);
            sum_exponent = std::max(sum_exponent, exponent - 900);
        }
    }
    result.variable_importance.assign(predictor_count, 0.0);
    result.fitted.assign(keep.size(), 0.0);
    if (options.task == CartTask::classification) {
        result.fitted_labels.assign(keep.size(), "");
        result.confusion.assign(
            class_labels.size(), std::vector<std::size_t>(class_labels.size(), 0));
    }

    std::vector<std::vector<std::size_t>> class_votes;
    std::vector<detail::CompensatedSum> regression_sum;
    if (options.task == CartTask::classification) {
        class_votes.assign(keep.size(), std::vector<std::size_t>(class_labels.size(), 0));
    } else {
        regression_sum.resize(keep.size());
    }

    std::vector<std::vector<std::size_t>> oob_class_votes;
    std::vector<detail::CompensatedSum> oob_reg_sum;
    if (options.compute_oob) {
        result.oob_counts.assign(keep.size(), 0);
        result.oob_predictions.resize(keep.size());
        if (options.task == CartTask::classification) {
            oob_class_votes.assign(
                keep.size(), std::vector<std::size_t>(class_labels.size(), 0));
        } else {
            oob_reg_sum.resize(keep.size());
        }
    }

    CartTreeOptions tree_options;
    tree_options.task = options.task;
    tree_options.max_depth = options.max_depth;
    tree_options.min_leaf = options.min_leaf;
    tree_options.features_per_split = result.features_per_split;

    std::mt19937 rng(options.seed);
    std::mt19937 split_seeds(options.seed ^ 0x9e3779b9u);
    std::uniform_int_distribution<std::size_t> pick(0, keep.size() - 1);

    std::size_t trees_ok = 0;
    for (std::size_t tree = 0; tree < options.n_trees; ++tree) {
        std::vector<std::size_t> bootstrap_local;
        bootstrap_local.reserve(keep.size());
        std::vector<char> in_bag(keep.size(), 0);
        for (std::size_t i = 0; i < keep.size(); ++i) {
            const std::size_t local = pick(rng);
            bootstrap_local.push_back(local);
            in_bag[local] = 1;
        }

        std::vector<std::vector<double>> boot_x;
        std::vector<double> boot_y;
        boot_x.reserve(bootstrap_local.size());
        boot_y.reserve(bootstrap_local.size());
        for (std::size_t local : bootstrap_local) {
            const std::size_t global = keep[local];
            boot_x.push_back(predictors[global]);
            boot_y.push_back(response[global]);
        }

        tree_options.split_seed = split_seeds();
        const CartTreeResult tree_fit = fit_cart_tree(
            boot_x, boot_y, class_labels, predictor_names, tree_options);
        if (tree_fit.nodes.empty()) {
            continue;
        }
        ++trees_ok;
        for (std::size_t v = 0; v < tree_fit.variable_importance.size()
             && v < result.variable_importance.size();
             ++v) {
            result.variable_importance[v] += tree_fit.variable_importance[v];
        }

        // Predict every original keep-row with this tree (train aggregate).
        for (std::size_t local = 0; local < keep.size(); ++local) {
            const std::size_t global = keep[local];
            // Walk tree on full row.
            int node_id = 0;
            double prediction = 0.0;
            while (node_id >= 0
                   && static_cast<std::size_t>(node_id) < tree_fit.nodes.size()) {
                const CartNode& node = tree_fit.nodes[static_cast<std::size_t>(node_id)];
                if (node.is_leaf || !node.split_variable.has_value()
                    || !node.split_threshold.has_value()) {
                    prediction = node.prediction;
                    break;
                }
                const std::size_t var = *node.split_variable;
                const double x =
                    var < predictors[global].size() ? predictors[global][var] : 0.0;
                node_id = x <= *node.split_threshold ? node.left_child : node.right_child;
            }

            if (options.task == CartTask::classification) {
                const auto cls = static_cast<std::size_t>(std::llround(prediction));
                if (cls < class_votes[local].size()) {
                    ++class_votes[local][cls];
                }
                if (options.compute_oob && !in_bag[local] && cls < oob_class_votes[local].size()) {
                    ++oob_class_votes[local][cls];
                    ++result.oob_counts[local];
                }
            } else {
                const long double vote = std::ldexp(static_cast<long double>(prediction), -sum_exponent);
                regression_sum[local].add(vote);
                if (options.compute_oob && !in_bag[local]) {
                    oob_reg_sum[local].add(vote);
                    ++result.oob_counts[local];
                }
            }
        }
    }

    if (trees_ok == 0) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::error, "rf_no_trees",
            "所有 bootstrap 树拟合失败。"});
        return result;
    }
    result.n_trees = trees_ok;

    const double total_importance = std::accumulate(
        result.variable_importance.begin(), result.variable_importance.end(), 0.0);
    if (total_importance > 0.0) {
        for (double& importance : result.variable_importance) {
            importance /= total_importance;
        }
        const auto top = static_cast<std::size_t>(std::max_element(
            result.variable_importance.begin(), result.variable_importance.end())
            - result.variable_importance.begin());
        result.top_variable = top < predictor_names.size() ? predictor_names[top]
                                                           : ("X" + std::to_string(top + 1));
    } else {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "rf_no_splits",
            "所有树都只有根节点，未识别出重要变量。请检查样本量、叶节点限制和特征变异。"});
    }

    if (options.task == CartTask::classification) {
        std::size_t correct = 0;
        for (std::size_t local = 0; local < keep.size(); ++local) {
            const std::size_t predicted = majority_index(class_votes[local]);
            result.fitted[local] = static_cast<double>(predicted);
            result.fitted_labels[local] =
                predicted < class_labels.size() ? class_labels[predicted] : "?";
            const auto actual =
                static_cast<std::size_t>(std::llround(response[keep[local]]));
            if (actual < result.confusion.size()
                && predicted < result.confusion[actual].size()) {
                ++result.confusion[actual][predicted];
            }
            if (predicted == actual) {
                ++correct;
            }
        }
        result.train_metric =
            static_cast<double>(correct) / static_cast<double>(keep.size());

        if (options.compute_oob) {
            std::size_t oob_n = 0;
            std::size_t oob_correct = 0;
            for (std::size_t local = 0; local < keep.size(); ++local) {
                if (result.oob_counts[local] == 0) {
                    continue;
                }
                const std::size_t predicted = majority_index(oob_class_votes[local]);
                result.oob_predictions[local] = static_cast<double>(predicted);
                const auto actual =
                    static_cast<std::size_t>(std::llround(response[keep[local]]));
                ++oob_n;
                if (predicted == actual) {
                    ++oob_correct;
                }
            }
            result.oob_evaluated = oob_n;
            if (oob_n > 0) {
                result.oob_metric =
                    static_cast<double>(oob_correct) / static_cast<double>(oob_n);
            }
        }
    } else {
        detail::ScaledSquares train_errors;
        detail::ScaledSquares oob_errors;
        for (std::size_t local = 0; local < keep.size(); ++local) {
            const long double actual = response[keep[local]];
            const auto mean = static_cast<double>(
                std::ldexp(regression_sum[local].value() / trees_ok, sum_exponent));
            result.fitted[local] = mean;
            train_errors.add(actual - mean);
            if (options.compute_oob && result.oob_counts[local] > 0) {
                const auto oob_mean = static_cast<double>(std::ldexp(
                    oob_reg_sum[local].value() / result.oob_counts[local], sum_exponent));
                result.oob_predictions[local] = oob_mean;
                oob_errors.add(actual - oob_mean);
                ++result.oob_evaluated;
            }
        }
        result.train_metric = train_errors.root_mean(keep.size());
        if (result.oob_evaluated > 0) {
            result.oob_metric = oob_errors.root_mean(result.oob_evaluated);
        }
    }
    if (options.compute_oob && result.oob_evaluated < keep.size()) {
        result.diagnostics.push_back({
            DiagnosticMessage::Severity::warning, "rf_partial_oob",
            "袋外评分覆盖 " + std::to_string(result.oob_evaluated) + " / "
                + std::to_string(keep.size()) + " 行。未获袋外预测的行不参与评分，可增加树数。"});
    }
    result.diagnostics.push_back({
        DiagnosticMessage::Severity::info, "rf_disclosure",
        result.disclosure});
    return result;
}

}  // namespace datalab::domain::statistics
