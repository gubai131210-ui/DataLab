#include "application/classification_page.h"

#include "application/output_builder.h"
#include "domain/column_extract.h"
#include "domain/statistics/classification_cv.h"
#include "domain/statistics/discriminant.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace datalab::application {
namespace {

using domain::AnalysisConfiguration;
using domain::DataTable;
using domain::DiagnosticMessage;
using domain::OutputPage;
using domain::PlotKind;
using domain::PlotSpec;
using domain::StatisticTable;
using domain::column_label;
using domain::statistics::ValidatedClassifier;

struct Samples {
    std::vector<std::string> labels;
    std::vector<std::size_t> classes;
    std::vector<std::size_t> batches;
    std::vector<std::size_t> rows;
    std::vector<std::vector<double>> x;
    std::size_t missing = 0;
};

std::string check_roles(const DataTable& table, const domain::DiscriminantConfiguration& cfg)
{
    if (!cfg.response_column || *cfg.response_column >= table.columns.size()
        || cfg.predictor_columns.empty()) {
        return "请选择类别响应与至少一个数值预测列。";
    }
    std::set<std::size_t> used{*cfg.response_column};
    if (cfg.batch_column && (cfg.method == "lda" || *cfg.batch_column >= table.columns.size()
                             || !used.insert(*cfg.batch_column).second)) {
        return "请为交叉验证选择独立批次列。线性判别无需批次列。";
    }
    for (const auto col : cfg.predictor_columns) {
        if (col >= table.columns.size() || !used.insert(col).second) {
            return "预测列必须有效且互不重复，不能包含类别或批次列。";
        }
    }
    return {};
}

Samples collect(const DataTable& table, const AnalysisConfiguration& configuration)
{
    const auto& cfg = configuration.discriminant;
    const auto response = *cfg.response_column;
    std::map<std::string, std::size_t> classes, groups;
    std::vector<bool> excluded(table.rows.size());
    for (const auto row : configuration.excluded_rows) {
        if (row < excluded.size()) {
            excluded[row] = true;
        }
    }
    Samples samples;
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        if (excluded[i]) {
            continue;
        }
        const auto& row = table.rows[i];
        const auto missing = [&](std::size_t col) {
            return col >= row.size() || domain::is_missing_cell(row[col]);
        };
        if (missing(response) || (cfg.batch_column && missing(*cfg.batch_column))) {
            ++samples.missing;
            continue;
        }
        std::vector<double> features;
        features.reserve(cfg.predictor_columns.size());
        for (const auto col : cfg.predictor_columns) {
            double value;
            if (missing(col) || !domain::parse_finite_number(row[col], value)) {
                break;
            }
            features.push_back(value);
        }
        if (features.size() != cfg.predictor_columns.size()) {
            ++samples.missing;
            continue;
        }
        const auto [entry, inserted] = classes.emplace(row[response], classes.size());
        if (inserted) {
            samples.labels.push_back(row[response]);
        }
        samples.classes.push_back(entry->second);
        if (cfg.batch_column) {
            samples.batches.push_back(groups.emplace(row[*cfg.batch_column], groups.size()).first->second);
        }
        samples.rows.push_back(i);
        samples.x.push_back(std::move(features));
    }
    if (cfg.method != "lda") {
        // A held-out label must not decide a tied vote merely by appearing
        // first in the worksheet. Fix class order by name before splitting.
        std::vector<std::size_t> remap(classes.size());
        std::size_t rank = 0;
        for (const auto& [label, code] : classes) {
            samples.labels[rank] = label;
            remap[code] = rank++;
        }
        for (auto& code : samples.classes) {
            code = remap[code];
        }
    }
    return samples;
}

domain::RowId worksheet_label(const DataTable& table, std::size_t row)
{
    return row < table.row_ids.size() ? table.row_ids[row] : static_cast<domain::RowId>(row + 1);
}

std::string method_name(const domain::ClassificationScore& score)
{
    return score.method == "knn" ? "K 近邻" : "高斯朴素贝叶斯";
}

std::string percent(double value)
{
    return format_number(value * 100.0, 6) + "%";
}

void append_confusion(OutputPage& page, const ValidatedClassifier& model, const Samples& data)
{
    const auto count = data.labels.size();
    StatisticTable table;
    table.title = method_name(model.score) + " · 验证混淆矩阵（计数）";
    if (count > 24) {
        table.title += " · 仅列非零项";
        table.headers = {"实际", "预测", "次数", "占实际类别"};
        for (const auto& [pair, n] : model.confusion) {
            const auto [a, b] = pair;
            table.rows.push_back({data.labels[a], data.labels[b], std::to_string(n),
                percent(static_cast<double>(n) / model.classes[a].support)});
        }
        page.tables.push_back(std::move(table));
        return;
    }
    table.headers = {"实际 / 预测"};
    table.headers.insert(table.headers.end(), data.labels.begin(), data.labels.end());
    PlotSpec plot;
    plot.kind = PlotKind::heatmap;
    plot.title = method_name(model.score) + " · 行为实际类别，列为预测类别（行占比 %）";
    plot.categories = plot.matrix_labels = data.labels;
    plot.color_min = 0.0;
    plot.color_max = 100.0;
    plot.matrix_values.assign(count, std::vector<double>(count));
    plot.matrix_counts.assign(count, std::vector<std::size_t>(count));
    plot.member_source_rows.resize(count * count);
    for (std::size_t i = 0; i < data.rows.size(); ++i) {
        const auto cell = data.classes[i] * count + model.predictions[i];
        plot.member_source_rows[cell].push_back(data.rows[i]);
    }
    for (std::size_t a = 0; a < count; ++a) {
        std::vector<std::string> row{data.labels[a]};
        for (std::size_t b = 0; b < count; ++b) {
            const auto n = plot.member_source_rows[a * count + b].size();
            row.push_back(std::to_string(n));
            plot.matrix_counts[a][b] = n;
            plot.matrix_values[a][b] = 100.0 * n / model.classes[a].support;
        }
        table.rows.push_back(std::move(row));
    }
    page.tables.push_back(std::move(table));
    page.plots.push_back(std::move(plot));
}

void append_trace(OutputPage& page, const ValidatedClassifier& model)
{
    domain::ComputationTrace tr;
    tr.command_id = "discriminant";
    tr.formula_id = model.score.method + "_balanced_accuracy";
    tr.title = method_name(model.score) + " · 验证集平衡准确率";
    tr.plain_formula = "BA = (1/C) Σ (各类预测正确数 / 各类实际样本数)";
    tr.result_symbol = "BA";
    tr.result_value = percent(model.score.balanced_accuracy);
    tr.primary_url = "https://scikit-learn.org/stable/modules/generated/sklearn.metrics.balanced_accuracy_score.html";
    double sum = 0.0;
    for (const auto& metrics : model.classes) {
        sum += metrics.recall;
    }
    const auto count = std::to_string(model.classes.size());
    tr.bindings.push_back({"C", "类别数", count, "input"});
    tr.bindings.push_back({"ΣR", "各类召回率之和", format_number(sum), "intermediate"});
    tr.substituted_text = "BA = " + format_number(sum) + " / " + count + " ≈ " + tr.result_value;
    page.computation_traces.push_back(std::move(tr));
}

void append_fold_scores(OutputPage& page, const Samples& data,
                        const domain::statistics::ClassificationValidation& cv)
{
    const auto folds = page.configuration.discriminant.folds;
    const auto classes = data.labels.size();
    StatisticTable details;
    details.title = "各折验证结果";
    details.headers = {"模型", "验证折", "训练行数", "验证行数", "覆盖类别", "误判数", "准确率", "平衡准确率"};
    if (!cv.selected_neighbors.empty()) {
        details.headers.push_back("内层选定 K");
    }
    bool missing_class = false;
    for (const auto& model : cv.models) {
        std::vector<std::size_t> support(folds * classes);
        std::vector<std::size_t> correct(folds * classes);
        for (std::size_t i = 0; i < data.classes.size(); ++i) {
            const auto slot = cv.fold[i] * classes + data.classes[i];
            ++support[slot];
            if (model.predictions[i] == data.classes[i]) {
                ++correct[slot];
            }
        }
        for (std::size_t f = 0; f < folds; ++f) {
            std::size_t n = 0;
            std::size_t hits = 0;
            std::size_t covered = 0;
            double recall_sum = 0.0;
            for (std::size_t c = 0; c < classes; ++c) {
                const auto slot = f * classes + c;
                if (support[slot] == 0) {
                    continue;
                }
                ++covered;
                n += support[slot];
                hits += correct[slot];
                recall_sum += static_cast<double>(correct[slot]) / support[slot];
            }
            missing_class = missing_class || covered < classes;
            details.rows.push_back({method_name(model.score), std::to_string(f + 1),
                std::to_string(data.classes.size() - n), std::to_string(n),
                std::to_string(covered) + "/" + std::to_string(classes),
                std::to_string(n - hits), n ? percent(static_cast<double>(hits) / n) : "*",
                covered == classes ? percent(recall_sum / classes) : "*"});
            if (!cv.selected_neighbors.empty()) {
                details.rows.back().push_back(std::to_string(cv.selected_neighbors[f]));
            }
        }
    }
    if (missing_class) {
        page.diagnostics.push_back({DiagnosticMessage::Severity::info, "cv_partial_fold",
            "部分验证折没有覆盖全部类别，该折全类别平衡准确率显示为 *。总表按所有折外预测合并计算。"});
    }
    page.tables.push_back(std::move(details));
}

void append_validation(OutputPage& page, const DataTable& table, const Samples& data)
{
    const auto& cfg = page.configuration.discriminant;
    const auto cv = domain::statistics::validate_classifiers(
        data.x, data.classes, data.batches, cfg);
    append_diagnostics(page.diagnostics, cv.diagnostics, "");
    if (cv.models.empty()) {
        return;
    }
    auto& facts = page.facts.discriminant.emplace();
    facts.n = data.rows.size();
    facts.class_count = data.labels.size();
    facts.predictor_count = cfg.predictor_columns.size();
    page.parameter_summary = "类别 = " + column_label(table, *cfg.response_column)
        + "    N = " + std::to_string(facts.n) + "    " + std::to_string(cfg.folds)
        + (cfg.batch_column ? " 折 · 按批次 " + column_label(table, *cfg.batch_column)
                            : " 折 · 按类别分层");
    if (cfg.method == "knn_auto") {
        page.parameter_summary += "    嵌套验证 · 训练折内按平衡准确率选 K（1、3、5、9、15、25 中可用值）";
    } else if (cfg.method != "gaussian_nb") {
        page.parameter_summary += "    K = " + std::to_string(cfg.neighbors);
    }
    page.parameter_summary += "    训练折标准化    特征 = ";
    for (const auto col : cfg.predictor_columns) {
        if (col != cfg.predictor_columns.front()) {
            page.parameter_summary += "、";
        }
        page.parameter_summary += column_label(table, col);
    }

    StatisticTable summary, classes, errors;
    summary.title = "交叉验证 · 每行仅验证一次";
    summary.headers = {"模型", "准确率", "平衡准确率", "宏平均 F1", "误判数", "验证行数"};
    classes.title = "按实际类别核对";
    classes.headers = {"模型", "类别", "实际数", "预测数", "正确数", "漏判数", "精确率", "召回率", "F1"};
    errors.title = "误判记录";
    errors.headers = {"原表行", "验证折", "实际类别"};
    if (cfg.batch_column) {
        errors.headers.push_back("批次");
    }
    for (const auto& model : cv.models) {
        const auto& score = model.score;
        facts.validation.push_back(score);
        const auto name = method_name(score);
        errors.headers.push_back(name + "预测");
        summary.rows.push_back({name, percent(score.accuracy), percent(score.balanced_accuracy),
            format_number(score.macro_f1), std::to_string(score.errors), std::to_string(facts.n)});
        for (std::size_t c = 0; c < model.classes.size(); ++c) {
            const auto& m = model.classes[c];
            classes.rows.push_back({name, data.labels[c], std::to_string(m.support),
                std::to_string(m.predicted), std::to_string(m.correct),
                std::to_string(m.support - m.correct),
                m.predicted ? percent(static_cast<double>(m.correct) / m.predicted) : "—",
                percent(m.recall), format_number(m.f1)});
        }
        append_trace(page, model);
    }
    page.tables.push_back(std::move(summary));
    page.tables.push_back(std::move(classes));
    append_fold_scores(page, data, cv);
    for (const auto& model : cv.models) {
        append_confusion(page, model, data);
    }
    for (std::size_t i = 0; i < facts.n; ++i) {
        if (std::all_of(cv.models.begin(), cv.models.end(), [&](const auto& model) {
                return model.predictions[i] == data.classes[i];
            })) {
            continue;
        }
        const auto id = worksheet_label(table, data.rows[i]);
        errors.row_ids.push_back(id);
        std::vector<std::string> row{std::to_string(id),
            std::to_string(cv.fold[i] + 1), data.labels[data.classes[i]]};
        if (cfg.batch_column) {
            row.push_back(table.rows[data.rows[i]][*cfg.batch_column]);
        }
        for (const auto& model : cv.models) {
            row.push_back(data.labels[model.predictions[i]]);
        }
        errors.rows.push_back(std::move(row));
    }
    if (!errors.rows.empty()) {
        page.tables.push_back(std::move(errors));
    }
}

void append_lda(OutputPage& page, const DataTable& table, const Samples& data)
{
    const auto result = domain::statistics::linear_discriminant(data.classes, data.x, data.labels);
    append_diagnostics(page.diagnostics, result.diagnostics, "");
    if (result.predicted.empty()) {
        return;
    }
    page.parameter_summary = "N = " + std::to_string(result.observation_count)
        + "    类数 = " + std::to_string(result.class_count)
        + "    训练准确率 = " + percent(result.train_accuracy);
    StatisticTable means;
    means.title = "类均值";
    means.headers = {"Class", "N"};
    for (const std::size_t column : page.configuration.discriminant.predictor_columns) {
        means.headers.push_back(column_label(table, column));
    }
    for (std::size_t cls = 0; cls < result.class_means.size(); ++cls) {
        std::vector<std::string> row = {
            cls < data.labels.size() ? data.labels[cls] : "?",
            cls < result.class_sizes.size() ? std::to_string(result.class_sizes[cls]) : "*"};
        for (double value : result.class_means[cls]) {
            row.push_back(format_number(value));
        }
        means.rows.push_back(std::move(row));
    }
    page.tables.push_back(std::move(means));
    StatisticTable confusion;
    confusion.title = "训练集混淆矩阵";
    confusion.headers = {"Actual \\ Predicted"};
    for (const std::string& label : data.labels) {
        confusion.headers.push_back(label);
    }
    for (std::size_t actual = 0; actual < result.confusion.size(); ++actual) {
        std::vector<std::string> row = {
            actual < data.labels.size() ? data.labels[actual] : "?"};
        for (std::size_t predicted = 0; predicted < result.confusion[actual].size();
             ++predicted) {
            row.push_back(std::to_string(result.confusion[actual][predicted]));
        }
        confusion.rows.push_back(std::move(row));
    }
    page.tables.push_back(std::move(confusion));
    if (!result.ld1.empty()) {
        PlotSpec plot;
        plot.kind = PlotKind::scatter;
        if (result.ld2.size() == result.ld1.size()) {
            plot.title = "判别得分投影";
            plot.x_axis_title = "LD1";
            plot.y_axis_title = "LD2";
            plot.x_values = result.ld1;
            plot.values = result.ld2;
        } else {
            plot.title = "第一判别得分与原表行";
            plot.x_axis_title = "原表行号";
            plot.y_axis_title = "LD1";
            for (const auto row : data.rows) {
                plot.x_values.push_back(static_cast<double>(worksheet_label(table, row)));
            }
            plot.values = result.ld1;
        }
        plot.source_rows = data.rows;
        page.plots.push_back(std::move(plot));
    }
    if (result.ld1.empty()) {
        page.diagnostics.push_back({DiagnosticMessage::Severity::info, "lda_no_projection",
            "没有可用的判别投影，请查看类均值和混淆矩阵。"});
    }
    domain::DiscriminantFacts facts;
    facts.n = result.observation_count;
    facts.class_count = result.class_count;
    facts.predictor_count = result.predictor_count;
    facts.train_accuracy = result.train_accuracy;
    page.facts.discriminant = facts;

    std::size_t correct = 0;
    for (std::size_t cls = 0; cls < facts.class_count; ++cls) {
        correct += result.confusion[cls][cls];
    }
    domain::ComputationTrace tr;
    tr.command_id = "discriminant";
    tr.formula_id = "discriminant_main";
    tr.title = "线性判别 · 训练准确率";
    tr.plain_formula = "得分 = log(类别先验) − ½(x−μ)ᵀΣ⁻¹(x−μ)，选得分最高的类别。训练准确率 = 正确数 / N";
    tr.result_symbol = "训练准确率";
    tr.result_value = percent(result.train_accuracy);
    tr.bindings.push_back({"N", "有效训练行", std::to_string(facts.n), "input"});
    tr.bindings.push_back({"C", "正确分类数", std::to_string(correct), "intermediate"});
    tr.substituted_text = std::to_string(correct) + " / " + std::to_string(facts.n)
        + " ≈ " + tr.result_value;
    tr.primary_url = "https://scikit-learn.org/stable/modules/lda_qda.html";
    page.computation_traces.push_back(std::move(tr));
}

}  // namespace

OutputPage make_classification_page(const DataTable& table, const AnalysisConfiguration& configuration)
{
    const auto& cfg = configuration.discriminant;
    const bool lda = cfg.method == "lda";
    OutputPage page;
    page.id = new_id("discriminant");
    page.title = lda ? "线性判别分析" : "分类模型交叉验证";
    page.method_name = lda ? "Linear Discriminant Analysis" : "Classification Cross-Validation";
    page.analysis_command_id = "discriminant";
    page.configuration = configuration;
    const auto message = check_roles(table, cfg);
    if (!message.empty()) {
        page.diagnostics.push_back({DiagnosticMessage::Severity::error, "classification_roles", message});
        return page;
    }
    auto data = collect(table, configuration);
    page.method_metadata.valid_count = data.rows.size();
    page.method_metadata.missing_count = data.missing;
    if (data.missing > 0) {
        page.diagnostics.push_back({DiagnosticMessage::Severity::warning, "classification_missing",
            "已跳过 " + std::to_string(data.missing) + " 行类别、特征或批次缺失或无效的记录。"});
    }
    if (lda) {
        append_lda(page, table, data);
    } else {
        append_validation(page, table, data);
    }
    page.method_metadata.source_rows.assign(data.rows.begin(), data.rows.end());
    return page;
}

}  // namespace datalab::application
