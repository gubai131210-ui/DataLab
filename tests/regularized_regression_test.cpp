#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "application/regularized_prediction.h"
#include "domain/statistics/analysis_cancellation.h"
#include "domain/statistics/regularized_regression.h"
#include "infrastructure/output_serialization.h"
#include "infrastructure/regularized_model_io.h"
#include "ui/regularized_prediction_dialog.h"
#include "ui/analysis_commands.h"
#include "ui/page_renderer.h"
#include "ui/analysis_setup_dialog.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QJsonDocument>
#include <QPushButton>
#include <QTemporaryDir>
#include <QSpinBox>
#include <QTableView>
#include <QTabWidget>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace {
using namespace datalab::domain;
using datalab::domain::statistics::regularized_regression;
using Rows = std::vector<std::vector<double>>;
using Vector = std::vector<double>;

class RegularizedRegressionTest final : public QObject {
    Q_OBJECT

private slots:
    void duplicatedColumnsAndOffsets();
    void largeResponseRetainsSmallResiduals();
    void wideTableUsesLinearStorage();
    void objectiveAndEndpoints();
    void batchesRemainIndependent();
    void constantResponseAndValidation();
    void rejectsInvalidInputsAndCancels();
    void dialogAndIntent();
    void nestedChoiceNeverTrainsOnOuterTestRows();
    void tuningRoundTripAndExport();
    void pageAndSerialization();
    void reuseFullFitOnNewSheet();
    void predictionInputAndPrecision();
    void predictionDialogWorkflow();
    void largeTableUsesEveryPoint();
};

void RegularizedRegressionTest::duplicatedColumnsAndOffsets()
{
    RegularizedRegressionConfiguration cfg;
    cfg.folds = 3;
    cfg.penalty = 0.5;
    Rows x;
    Vector y;
    for (int i = -4; i <= 4; ++i) {
        x.push_back({1e12 + i, 1e12 + i, 42});
        y.push_back(7 + 5 * i);
    }
    const auto fit = regularized_regression(x, y, {}, cfg);
    QVERIFY2(fit.error.empty(), fit.error.c_str());
    // Duplicate standardized predictors share the slope 5 / (2 + lambda).
    QCOMPARE(fit.model.coefficients[0], 2.0);
    QCOMPARE(fit.model.coefficients[1], 2.0);
    QCOMPARE(fit.model.coefficients[2], 0.0);
    QCOMPARE(fit.model.intercept, 7 - 4e12);
    QCOMPARE(fit.training.rmse, std::sqrt(60.0 / 9));
    QVERIFY(fit.training.r_squared && std::abs(*fit.training.r_squared - 0.96) < 1e-12);
    for (auto& row : x) {
        row[0] -= 1e12;
        row[1] -= 1e12;
    }
    const auto shifted = regularized_regression(x, y, {}, cfg);
    QCOMPARE(shifted.predictions, fit.predictions);
    QCOMPARE(shifted.model.intercept, 7.0);
}

void RegularizedRegressionTest::largeResponseRetainsSmallResiduals()
{
    RegularizedRegressionConfiguration cfg;
    cfg.folds = 3;
    const Rows x{{-1}, {1}, {-1}, {1}, {-1}, {1}};
    Vector y;
    for (const auto& row : x) {
        y.push_back(1e12 + row[0] / 8192);
    }
    const auto fit = regularized_regression(x, y, {0, 0, 1, 1, 2, 2}, cfg);
    QVERIFY(fit.error.empty());
    QCOMPARE(fit.pooled.rmse, 1.0 / (8192 * 11));
    QCOMPARE(fit.training.rmse, fit.pooled.rmse);
    QCOMPARE(*fit.pooled.r_squared, 120.0 / 121);
    for (std::size_t i = 0; i < x.size(); ++i) {
        QCOMPARE(fit.residuals[i], x[i][0] / (8192 * 11));
    }
}

void RegularizedRegressionTest::wideTableUsesLinearStorage()
{
    RegularizedRegressionConfiguration cfg;
    cfg.folds = 3;
    cfg.penalty = 0.5;
    constexpr std::size_t p = 10000;
    Rows x;
    // Each training fold is 28 × 10000, beyond the standardized column cache.
    Vector y;
    std::vector<std::size_t> groups;
    for (std::size_t i = 0; i < 42; ++i) {
        x.emplace_back(p, i % 2 ? 1.0 : -1.0);
        y.push_back(i % 2 ? 8.0 : 2.0);
        groups.push_back(i / 14);
    }
    const auto fit = regularized_regression(x, y, groups, cfg);
    QVERIFY2(fit.error.empty(), fit.error.c_str());
    QCOMPARE(fit.model.coefficients.size(), p);
    QCOMPARE(fit.model.coefficients.front(), 3.0 / (p + cfg.penalty));
    QCOMPARE(fit.model.coefficients.back(), fit.model.coefficients.front());
    QCOMPARE(fit.pooled.rmse, 1.5 / (p + cfg.penalty));
    cfg.method = "lasso";
    const auto sparse = regularized_regression(x, y, groups, cfg);
    QVERIFY2(sparse.error.empty(), sparse.error.c_str());
    QCOMPARE(sparse.model.coefficients.front(), 2.5);
    QCOMPARE(sparse.model.coefficients.back(), 0.0);
    QCOMPARE(sparse.pooled.rmse, 0.5);
}

void RegularizedRegressionTest::objectiveAndEndpoints()
{
    const Rows x{{-1}, {1}, {-1}, {1}, {-1}, {1}};
    const Vector y{2, 8, 2, 8, 2, 8};
    RegularizedRegressionConfiguration cfg;
    cfg.folds = 3;
    cfg.penalty = 0.5;
    for (const auto ratio : {0.0, 0.25, 1.0}) {
        cfg.method = "elastic_net";
        cfg.l1_ratio = ratio;
        const auto en = regularized_regression(x, y, {}, cfg);
        QVERIFY2(en.error.empty(), en.error.c_str());
        QCOMPARE(en.model.intercept, 5.0);
        QCOMPARE(en.model.coefficients[0], (3 - 0.5 * ratio) / (1 + 0.5 * (1 - ratio)));
        if (ratio == 0 || ratio == 1) {
            cfg.method = ratio == 0 ? "ridge" : "lasso";
            const auto other = regularized_regression(x, y, {}, cfg);
            QCOMPARE(en.predictions, other.predictions);
        }
    }
    cfg.penalty = 3;
    const auto zero = regularized_regression(x, y, {}, cfg);
    QCOMPARE(zero.model.coefficients[0], 0.0);
    QCOMPARE(zero.model.intercept, 5.0);
}

void RegularizedRegressionTest::batchesRemainIndependent()
{
    Rows x{{0, 9}, {1, 9}, {3, 9}, {4, 9}, {5, 9}, {6, 9}, {7, 9}, {8, 9}, {10, 9}};
    Vector y{4, 3, 5, 8, 9, 2, 7, 2, 1};
    const std::vector<std::size_t> batches{0, 1, 2, 0, 3, 1, 0, 0, 4};
    RegularizedRegressionConfiguration cfg;
    cfg.folds = 3;
    for (const auto* method : {"ridge", "lasso", "elastic_net"}) {
        cfg.method = method;
        const auto a = regularized_regression(x, y, batches, cfg);
        QVERIFY2(a.error.empty(), a.error.c_str());
        auto changed_x = x;
        auto changed_y = y;
        for (std::size_t i = 0; i < y.size(); ++i) {
            if (batches[i] == 0) {
                QCOMPARE(a.fold[i], a.fold[0]);
                changed_y[i] += 200;
                changed_x[i][1] += 2000;  // training-constant predictor
            }
        }
        // Change a different validation row in a nonconstant column, too.
        changed_x[3][0] = -1000;
        const auto b = regularized_regression(changed_x, changed_y, batches, cfg);
        QVERIFY2(b.error.empty(), b.error.c_str());
        QCOMPARE(b.fold, a.fold);
        for (std::size_t i = 0; i < y.size(); ++i) {
            if (batches[i] == 0 && i != 3) {
                QCOMPARE(a.predictions[i], b.predictions[i]);
            }
        }
        double sum = 0;
        for (const auto& score : a.validation) {
            sum += score.rmse * score.rmse * score.count;
        }
        QCOMPARE(a.pooled.rmse, std::sqrt(sum / y.size()));
    }
}

void RegularizedRegressionTest::constantResponseAndValidation()
{
    RegularizedRegressionConfiguration cfg;
    cfg.folds = 2;
    const Rows x(6, Vector(9, 7));
    const auto constant = regularized_regression(x, Vector(6, 4), {}, cfg);
    QVERIFY(constant.error.empty());
    QVERIFY(!constant.pooled.r_squared);
    QCOMPARE(constant.pooled.rmse, 0.0);
    const auto result = regularized_regression(x, {1, 1, 1, 3, 3, 3}, {1, 1, 1, 2, 2, 2}, cfg);
    QVERIFY(result.error.empty());
    QCOMPARE(result.pooled.mae, 2.0);
    QCOMPARE(*result.pooled.r_squared, -3.0);
    QVERIFY(!result.validation.front().r_squared);
}

void RegularizedRegressionTest::rejectsInvalidInputsAndCancels()
{
    RegularizedRegressionConfiguration cfg;
    cfg.folds = 2;
    const Rows x{{1}, {2}, {3}, {4}};
    const Vector y{1, 2, 3, 4};
    const auto invalid = [](const auto& result) {
        return !result.error.empty() && result.model.coefficients.empty() && result.predictions.empty();
    };
    QVERIFY(invalid(regularized_regression(x, y, {1, 1, 1, 1}, cfg)));
    QVERIFY(invalid(regularized_regression(x, y, {1, 1, 1, 2}, cfg)));
    QVERIFY(invalid(regularized_regression(x, y, {1}, cfg)));
    QVERIFY(invalid(regularized_regression({{1}, {}, {3}, {4}}, y, {}, cfg)));
    QVERIFY(invalid(regularized_regression(x, {1, 2, 3, std::numeric_limits<double>::infinity()}, {}, cfg)));
    cfg.penalty = 0;
    QVERIFY(invalid(regularized_regression(x, y, {}, cfg)));
    cfg.penalty = 1;
    cfg.method = "elastic_net";
    cfg.l1_ratio = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(invalid(regularized_regression(x, y, {}, cfg)));
    cfg.l1_ratio = 0.5;
    std::atomic<bool> cancel{true};
    const statistics::AnalysisCancellationScope scope(cancel);
    QVERIFY_EXCEPTION_THROWN(regularized_regression(x, y, {}, cfg), statistics::AnalysisCancelled);
}

void RegularizedRegressionTest::nestedChoiceNeverTrainsOnOuterTestRows()
{
    Rows x;
    Vector y;
    std::vector<std::size_t> groups;
    for (int i = 0; i < 36; ++i) {
        x.push_back({double(i % 9), double(i % 7), 7.0});
        y.push_back(3 * x.back()[0] + 0.25 * x.back()[1] + (i % 3) * 0.05);
        groups.push_back(i / 3);
    }
    RegularizedRegressionConfiguration cfg;
    cfg.tuning = "compare";
    cfg.folds = 4;
    const auto first = regularized_regression(x, y, groups, cfg);
    QVERIFY2(first.error.empty(), first.error.c_str());
    QCOMPARE(first.comparison.size(), 3u);
    QCOMPARE(first.fold_choices.size(), 4u);
    for (const auto& entry : first.comparison) {
        QCOMPARE(entry.held_out.count, y.size());
        QCOMPARE(entry.full_data_choice.inner_folds, 3u);
    }
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (first.fold[i] == 0) y[i] += 10000;
    }
    const auto changed = regularized_regression(x, y, groups, cfg);
    QVERIFY2(changed.error.empty(), changed.error.c_str());
    QCOMPARE(first.fold, changed.fold);
    QCOMPARE(first.fold_choices[0].method, changed.fold_choices[0].method);
    QCOMPARE(first.fold_choices[0].penalty, changed.fold_choices[0].penalty);
    QCOMPARE(first.fold_choices[0].l1_ratio, changed.fold_choices[0].l1_ratio);
    QCOMPARE(first.fold_choices[0].inner_rmse, changed.fold_choices[0].inner_rmse);
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (first.fold[i] == 0) QCOMPARE(first.predictions[i], changed.predictions[i]);
    }
    cfg.tuning = "auto";
    cfg.method = "lasso";
    const auto single = regularized_regression(x, y, {}, cfg);
    QVERIFY2(single.error.empty(), single.error.c_str());
    QCOMPARE(single.chosen.method, cfg.method);
    QCOMPARE(single.comparison.size(), 1u);
    QCOMPARE(single.comparison.front().held_out.rmse, single.pooled.rmse);
    cfg.folds = 2;
    std::fill(groups.begin(), groups.begin() + 18, 0);
    std::fill(groups.begin() + 18, groups.end(), 1);
    QVERIFY(!regularized_regression(x, y, groups, cfg).error.empty());
    cfg.tuning = "fixed";
    QVERIFY(regularized_regression(x, y, groups, cfg).error.empty());
}

void RegularizedRegressionTest::tuningRoundTripAndExport()
{
    DataTable t;
    t.columns = {"X", "Y"};
    for (int i = 0; i < 24; ++i) {
        t.rows.push_back({std::to_string(i), std::to_string(2 * i + 5)});
    }
    const auto* cmd = analysis_commands::find(QStringLiteral("regularized_regression"));
    QVERIFY(cmd);
    datalab::application::AnalysisIntent intent;
    intent.roles = {{"response", {1}}, {"predictors", {0}}};
    intent.inputs = {{"regularized_tuning", "compare"}, {"penalty", "0.1"}};
    AnalysisConfiguration cfg;
    QVERIFY(cmd->apply(cfg, intent).valid);
    const auto page = cmd->run(t, cfg);
    using namespace datalab::infrastructure;
    const auto copy = output_page_from_json(QJsonDocument::fromJson(
        QJsonDocument(output_page_to_json(page)).toJson()).object());
    QCOMPARE(copy.configuration.regularized_regression.tuning, std::string("compare"));
    QCOMPARE(copy.configuration.regularized_regression.penalty, 0.1);
    QVERIFY(copy.facts.regularized_regression);
    const auto& model = copy.facts.regularized_regression->fitted_model;
    QVERIFY(model && model->valid());
    QCOMPARE(model->penalty, 0.001);
    QCOMPARE(copy.tables.size(), 5u);
    QCOMPARE(copy.tables[1].rows.size(), 3u);
    QCOMPARE(copy.tables[2].rows.size(), 6u);
    const auto rerun = cmd->run(t, copy.configuration);
    QCOMPARE(rerun.plots.front().values, copy.plots.front().values);
    QCOMPARE(rerun.tables[2].rows, copy.tables[2].rows);
    cfg.regularized_regression.tuning = "fixed";
    cfg.regularized_regression.method = model->method;
    cfg.regularized_regression.penalty = model->penalty;
    cfg.regularized_regression.l1_ratio = model->l1_ratio;
    const auto fixed = cmd->run(t, cfg);
    QCOMPARE(fixed.facts.regularized_regression->fitted_model->features[0].slope,
             model->features[0].slope);
    intent.inputs["regularized_tuning"] = "unknown";
    QVERIFY(!cmd->apply(cfg, intent).valid);
}

void RegularizedRegressionTest::dialogAndIntent()
{
    const auto* cmd = analysis_commands::find(QStringLiteral("regularized_regression"));
    QVERIFY(cmd);
    AnalysisSetupDialog dialog(cmd->dialog_title, {"y", "x", "batch"});
    for (const auto& spec : cmd->roles) {
        dialog.add_role(spec);
    }
    for (const auto& spec : cmd->inputs) {
        dialog.add_input(spec);
    }
    dialog.show();
    auto* method = dialog.findChild<QComboBox*>("regularized_method");
    auto* ratio = dialog.findChild<QDoubleSpinBox*>("l1_ratio");
    auto* lambda = dialog.findChild<QDoubleSpinBox*>("penalty");
    auto* folds = dialog.findChild<QSpinBox*>("regression_folds");
    QVERIFY(method && ratio && lambda && folds);
    QCOMPARE(lambda->value(), 0.1);
    QCOMPARE(folds->value(), 5);
    QVERIFY(ratio->isHidden());
    method->setCurrentIndex(method->findData("elastic_net"));
    QVERIFY(!ratio->isHidden());
    ratio->setValue(0.35);
    const auto saved = dialog.snapshot();
    method->setCurrentIndex(method->findData("lasso"));
    QVERIFY(ratio->isHidden());
    dialog.restore(saved);
    QVERIFY(!ratio->isHidden());
    QCOMPARE(ratio->value(), 0.35);
    auto* tuning = dialog.findChild<QComboBox*>("regularized_tuning");
    QVERIFY(tuning);
    tuning->setCurrentIndex(tuning->findData("compare"));
    QVERIFY(method->isHidden() && ratio->isHidden());
    tuning->setCurrentIndex(tuning->findData("auto"));
    QVERIFY(!method->isHidden() && ratio->isHidden());
    tuning->setCurrentIndex(tuning->findData("fixed"));
    QVERIFY(!method->isHidden() && !ratio->isHidden());

    datalab::application::AnalysisIntent intent;
    intent.roles = {{"response", {0}}, {"predictors", {1}}, {"cv_batch", {2}}};
    AnalysisConfiguration config;
    QVERIFY(cmd->apply(config, intent).valid);
    QCOMPARE(config.regularized_regression.method, std::string("ridge"));
    intent.inputs["regularized_method"] = "elastic_net";
    intent.inputs["l1_ratio"] = "nan";
    QVERIFY(!cmd->apply(config, intent).valid);
    intent.inputs["regularized_method"] = "lasso";
    QVERIFY(cmd->apply(config, intent).valid);
    intent.inputs["penalty"] = "inf";
    QVERIFY(!cmd->apply(config, intent).valid);
    intent.inputs["penalty"] = "0.125";
    intent.inputs["regression_folds"] = "2.5";
    QVERIFY(!cmd->apply(config, intent).valid);
    intent.inputs["regression_folds"] = "3";
    for (const auto bad : {0u, 1u, 2u}) {
        intent.roles["predictors"] = {1, bad};
        QVERIFY(!cmd->apply(config, intent).valid);
    }
}

void RegularizedRegressionTest::pageAndSerialization()
{
    const auto* cmd = analysis_commands::find(QStringLiteral("regularized_regression"));
    QVERIFY(cmd);
    DataTable table;
    table.columns = {"Y", "Cpk", "P", "Batch"};
    table.rows = {{"1","1","4","A"}, {"2","2","3","B"}, {"3","*","4","B"}, {"4","4","1","C"},
                  {"5","5","2","A"}, {"6","2","5","C"}, {"7","3","2","B"}, {"8","4","1"," "},
                  {"9","4","1","C"}, {"inf","1","2","C"}, {"10","3"}};
    table.row_ids = {32, 65, 9, 81, 102, 6, 91, 7, 17, 29, 42};
    datalab::application::AnalysisIntent intent;
    intent.roles = {{"response", {0}}, {"predictors", {1, 2}}, {"cv_batch", {3}}};
    intent.inputs = {{"regularized_method", "elastic_net"}, {"penalty", "0.15"},
                     {"l1_ratio", "0.35"}, {"regression_folds", "3"}};
    AnalysisConfiguration config;
    config.excluded_rows = {8};
    QVERIFY(cmd->apply(config, intent).valid);
    auto page = cmd->run(table, config);
    QVERIFY(page.facts.regularized_regression);
    QVERIFY(!page.facts.spc);
    QCOMPARE(page.facts.regularized_regression->batches, 3u);
    QCOMPARE(page.method_metadata.valid_count, 6u);
    QCOMPARE(page.method_metadata.missing_count, 4u);
    QCOMPARE(page.plots.size(), 1u);
    QCOMPARE(page.plots.front().series.size(), 1u);
    const auto& identity = page.plots.front().series.front();
    QCOMPARE(identity.values, identity.x_values);
    QCOMPARE(identity.values.size(), 2u);
    QVERIFY(identity.values.front() < identity.values.back());
    QCOMPARE(page.plots.front().source_rows, (std::vector<std::size_t>{0, 1, 3, 4, 5, 6}));
    QCOMPARE(page.tables.size(), 3u);
    auto ids = page.tables.back().row_ids;
    std::sort(ids.begin(), ids.end());
    QCOMPARE(ids, (std::vector<RowId>{0, 1, 3, 4, 5, 6}));
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto source = page.tables.back().row_ids[i];
        QCOMPARE(page.tables.back().rows[i][0], std::to_string(table.row_ids.at(source)));
    }
    QCOMPARE(page.computation_traces.size(), 1u);
    datalab::application::InterpretationService::enrich(page);
    using namespace datalab::infrastructure;
    const auto bytes = QJsonDocument(output_page_to_json(page)).toJson();
    const auto reopened = output_page_from_json(QJsonDocument::fromJson(bytes).object());
    QVERIFY(reopened.facts.regularized_regression);
    const auto& restored = reopened.facts.regularized_regression->fitted_model;
    QVERIFY(restored && restored->valid());
    QCOMPARE(restored->training_rows, 6u);
    QCOMPARE(restored->features.size(), 2u);
    QCOMPARE(restored->features.front().slope,
             page.facts.regularized_regression->fitted_model->features.front().slope);
    QCOMPARE(reopened.facts.regularized_regression->validation_rmse,
             page.facts.regularized_regression->validation_rmse);
    const auto& saved = reopened.configuration.regularized_regression;
    QCOMPARE(saved.method, std::string("elastic_net"));
    QCOMPARE(saved.penalty, 0.15);
    QCOMPARE(saved.l1_ratio, 0.35);
    QCOMPARE(saved.folds, 3u);
    QVERIFY(saved.batch_column && *saved.batch_column == 3);
    const auto rerun = cmd->run(table, reopened.configuration);
    QVERIFY(rerun.facts.regularized_regression);
    QCOMPARE(rerun.plots.front().values, page.plots.front().values);
    QCOMPARE(rerun.tables.back().row_ids, page.tables.back().row_ids);
    // The report table sorts independently of the worksheet. Select each
    // displayed row after a sort and check the callback used by MainWindow.
    QWidget host;
    std::vector<std::size_t> selected;
    page_renderer::PageRenderOptions options;
    options.interactive_charts = true;
    options.on_rows_selected = [&](const auto& rows) { selected = rows; };
    auto* view = page_renderer::build_page_widget(reopened, &host, options);
    auto* sections = view->findChild<QTabWidget*>("analysis_result_sections");
    auto* tables = view->findChild<QComboBox*>("result_table_selector");
    QVERIFY(sections && tables);
    QVERIFY(view->findChild<QPushButton*>("export_regularized_model"));
    sections->setCurrentIndex(1);
    tables->setCurrentIndex(2);
    QTableView* grid = nullptr;
    for (auto* candidate : view->findChildren<QTableView*>()) {
        if (candidate->model() && candidate->model()->columnCount() == 6) {
            grid = candidate;
        }
    }
    QVERIFY(grid);
    grid->sortByColumn(0, Qt::DescendingOrder);
    QCOMPARE(grid->model()->rowCount(), 6);
    for (int row = 0; row < grid->model()->rowCount(); ++row) {
        grid->selectRow(row);
        QCOMPARE(selected.size(), 1u);
        const auto label = grid->model()->index(row, 0).data().toString().toULongLong();
        QCOMPARE(label, table.row_ids.at(selected[0]));
    }
    config.regularized_regression.predictor_columns.push_back(3);
    const auto error = cmd->run(table, config);
    QVERIFY(!error.facts.regularized_regression && error.tables.empty() && !error.diagnostics.empty());
}

void RegularizedRegressionTest::reuseFullFitOnNewSheet()
{
    using namespace datalab::application;
    using namespace datalab::infrastructure;
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    DataTable training;
    training.columns = {"温度", "强度", "常量", "批次"};
    // Each held-out batch has a different intercept. Only the full fit has mean 5.
    training.rows = {{"-1","0","8","secret_A"}, {"1","6","8","secret_A"},
                     {"-1","2","8","B"}, {"1","8","8","B"},
                     {"-1","4","8","C"}, {"1","10","8","C"}};
    AnalysisConfiguration config;
    auto& cfg = config.regularized_regression;
    cfg.response_column = 1;
    cfg.predictor_columns = {0, 2};
    cfg.batch_column = 3;
    cfg.penalty = 0.5;
    cfg.l1_ratio = 0.5;
    cfg.folds = 3;
    DataTable fresh;
    fresh.columns = {"常量", "温度"};
    fresh.rows = {{"7", "2"}, {"8", "*"}, {"8", "bad"}, {"8", "3"}, {"8"}};
    fresh.row_ids = {9007199254740993ULL, 8, 17, 325, 19};
    for (const auto* method : {"ridge", "lasso", "elastic_net"}) {
        cfg.method = method;
        const auto page = AnalysisService::regularized_regression(training, config);
        QVERIFY(page.facts.regularized_regression);
        const auto& fitted = page.facts.regularized_regression->fitted_model;
        QVERIFY(fitted && fitted->valid());
        QString error;
        const auto path = folder.filePath(QStringLiteral("强度模型.json"));
        QVERIFY2(save_regularized_model(path, *fitted, error), qPrintable(error));
        QFile raw(path);
        QVERIFY(raw.open(QIODevice::ReadOnly));
        QVERIFY(!raw.readAll().contains("secret_A"));
        raw.close();
        const auto model = load_regularized_model(path, error);
        QVERIFY2(model.has_value(), qPrintable(error));
        QCOMPARE(model->training_rows, 6u);
        QCOMPARE(model->response, std::string("强度"));
        const auto columns = match_prediction_columns(*model, fresh.columns);
        QVERIFY(prediction_input_error(*model, columns, fresh.columns.size()).empty());
        const double slope = cfg.method == "ridge" ? 2.0 : cfg.method == "lasso" ? 2.5 : 2.2;
        std::vector<PredictionRow> rows;
        for (std::size_t i = 0; i < fresh.rows.size(); ++i) {
            rows.push_back(predict_regularized_row(*model, columns, fresh, i, i == 3));
            QCOMPARE(rows.back().label, fresh.row_ids[i]);
        }
        QVERIFY(rows[0].status == PredictionStatus::predicted);
        QCOMPARE(rows[0].prediction, 5 + 2 * slope);
        QVERIFY(rows[1].status == PredictionStatus::missing);
        QVERIFY(rows[2].status == PredictionStatus::invalid);
        QVERIFY(rows[3].status == PredictionStatus::excluded);
        QVERIFY(rows[4].status == PredictionStatus::missing);
        const auto csv = folder.filePath(QStringLiteral("批量预测.csv"));
        QVERIFY2(save_prediction_csv(csv, rows, error), qPrintable(error));
        QFile file(csv);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(bytes.startsWith("\xEF\xBB\xBF工作表位置,行号,预测值,状态\r\n1,9007199254740993,"));
        QVERIFY(bytes.contains("2,8,,缺少数值\r\n3,17,,无效数值\r\n4,325,,已排除\r\n5,19,,缺少数值\r\n"));
        QVERIFY(!bytes.contains("bad"));
    }
}

void RegularizedRegressionTest::predictionInputAndPrecision()
{
    using namespace datalab::application;
    using namespace datalab::infrastructure;
    RegularizedRegressionConfiguration cfg;
    cfg.penalty = 0.5;
    cfg.folds = 3;
    const auto tiny = regularized_regression(
        {{-1e300}, {1e300}, {-1e300}, {1e300}, {-1e300}, {1e300}},
        {-1e-30, 1e-30, -1e-30, 1e-30, -1e-30, 1e-30}, {0, 0, 1, 1, 2, 2}, cfg);
    QVERIFY(!tiny.error.empty());
    QVERIFY(tiny.model.coefficients.empty());
    // The true center is halfway between two consecutive doubles near 1e12.
    const auto center = RegressionCenter::from_offsets(1e12, 1.0 / 16384);
    FittedRegularizedModel model{"ridge", "Y", 6, 0.5, 0, {}, {{"A", center, 16384}, {"B", {}, 1}}};
    DataTable sheet;
    sheet.columns = {"A", "A", "B"};
    sheet.rows = {{"0", "1000000000000", "0"}, {"0", "1e308", "0"}};
    auto columns = match_prediction_columns(model, sheet.columns);
    QVERIFY(!columns[0] && columns[1] && *columns[1] == 2);
    QVERIFY(!prediction_input_error(model, columns, 3).empty());
    QVERIFY(!prediction_input_error(model, {2, 2}, 3).empty());
    QVERIFY(!prediction_input_error(model, {1, 3}, 3).empty());
    columns[0] = 1;
    QVERIFY(prediction_input_error(model, columns, 3).empty());
    auto json = regularized_model_json(model);
    const auto copy = parse_regularized_model(QJsonDocument::fromJson(QJsonDocument(json).toJson()).object());
    QVERIFY(copy);
    const auto row = predict_regularized_row(*copy, columns, sheet, 0, false);
    QVERIFY(row.status == PredictionStatus::predicted);
    QCOMPARE(row.prediction, -1.0);
    QCOMPARE(row.label, 1u);
    QVERIFY(predict_regularized_row(*copy, columns, sheet, 1, false).status == PredictionStatus::overflow);
    json.insert(QStringLiteral("version"), 2);
    QVERIFY(!parse_regularized_model(json));
    json = regularized_model_json(model);
    json.insert(QStringLiteral("l1_ratio"), 1);
    QVERIFY(!parse_regularized_model(json));
    json = regularized_model_json(model);
    json.remove(QStringLiteral("response_center"));
    QVERIFY(!parse_regularized_model(json));
    model.features[1].name = "A";
    const auto duplicate = match_prediction_columns(model, {"A", "B"});
    QVERIFY(!duplicate[0] && !duplicate[1]);
    model.features[1].slope = std::numeric_limits<double>::infinity();
    QVERIFY(regularized_model_json(model).isEmpty());
}

void RegularizedRegressionTest::predictionDialogWorkflow()
{
    DataTable sheet;
    sheet.columns = {"X"};
    sheet.rows = {{"1"}, {"10"}, {"-2"}};
    FittedRegularizedModel model{"ridge", "Y", 6, 0.5, 0, {5, 0}, {{"X", {}, 2}}};
    auto unmatched = model;
    unmatched.features[0].name = "Z";
    datalab::ui::RegularizedPredictionDialog dialog(sheet, {1}, {unmatched, model});
    dialog.show();
    auto* selector = dialog.findChild<QComboBox*>("prediction_model");
    auto* run = dialog.findChild<QPushButton*>("run_prediction");
    auto* back = dialog.findChild<QPushButton*>("back_to_mapping");
    auto* save = dialog.findChild<QPushButton*>("save_predictions");
    auto* results = dialog.findChild<QTableView*>("prediction_results");
    QVERIFY(selector && run && back && save && results);
    QVERIFY(run->isEnabled());
    run->click();
    back->click();
    QCOMPARE(results->model()->rowCount(), 0);
    QVERIFY(save->isHidden());
    run->click();
    auto* preview = results->model();
    QTRY_COMPARE(preview->rowCount(), 3);
    QCOMPARE(preview->index(0, 2).data().toString(), QStringLiteral("7"));
    QCOMPARE(preview->index(1, 2).data().toString(), QString());
    QCOMPARE(preview->index(1, 3).data().toString(), QStringLiteral("已排除"));
    QCOMPARE(preview->index(2, 2).data().toString(), QStringLiteral("1"));
    QVERIFY(save->isEnabled());
    back->click();
    selector->setCurrentIndex(0);
    QVERIFY(!run->isEnabled());
    QCOMPARE(preview->rowCount(), 0);
    QVERIFY(save->isHidden() && !save->isEnabled());

    datalab::ui::RegularizedPredictionDialog skipped(sheet, {0, 1, 1, 2, 7}, {model});
    auto* check = skipped.findChild<QPushButton*>("run_prediction");
    auto* exportStatus = skipped.findChild<QPushButton*>("save_predictions");
    auto* statuses = skipped.findChild<QTableView*>("prediction_results");
    QVERIFY(check && exportStatus && statuses);
    QVERIFY(check->isEnabled());
    check->click();
    QTRY_COMPARE(statuses->model()->rowCount(), 3);
    QVERIFY(exportStatus->isEnabled());
    for (int i = 0; i < 3; ++i) {
        QVERIFY(statuses->model()->index(i, 2).data().toString().isEmpty());
        QCOMPARE(statuses->model()->index(i, 3).data().toString(), QStringLiteral("已排除"));
    }
}

void RegularizedRegressionTest::largeTableUsesEveryPoint()
{
    DataTable table;
    table.columns = {"x", "y"};
    for (int i = 0; i < 10000; ++i) {
        table.rows.push_back({std::to_string(i), std::to_string(2 * i + 5)});
    }
    AnalysisConfiguration cfg;
    cfg.regularized_regression.response_column = 1;
    cfg.regularized_regression.predictor_columns = {0};
    const auto page = datalab::application::AnalysisService::regularized_regression(table, cfg);
    QVERIFY(page.facts.regularized_regression);
    QCOMPARE(page.tables.back().rows.size(), 50u);
    QCOMPARE(page.tables.back().rows.front()[0], std::to_string(page.tables.back().row_ids.front() + 1));
    QCOMPARE(page.plots.front().values.size(), table.rows.size());
    QCOMPARE(page.method_metadata.source_rows.size(), table.rows.size());
}

}  // namespace

QTEST_MAIN(RegularizedRegressionTest)
#include "regularized_regression_test.moc"
