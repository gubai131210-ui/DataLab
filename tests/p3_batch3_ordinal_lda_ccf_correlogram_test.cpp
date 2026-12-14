#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/ccf.h"
#include "domain/statistics/classification_cv.h"
#include "domain/statistics/discriminant.h"
#include "domain/statistics/ordinal_logistic.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class P3Batch3OrdinalLdaCcfCorrelogramTest final : public QObject {
    Q_OBJECT

private slots:
    void nestedKSelectionKeepsOuterBatchesOut()
    {
        using datalab::domain::statistics::validate_classifiers;
        DataTable table;
        table.columns = {"Class", "X", "Lot"};
        std::vector<std::vector<double>> x;
        std::vector<std::size_t> y, groups;
        for (std::size_t i = 0; i < 48; ++i) {
            const double value = 20.0 * (i % 2) + 0.01 * i;
            x.push_back({value});
            y.push_back(i % 2);
            groups.push_back(i / 8);
            table.rows.push_back({i % 2 ? "B" : "A", std::to_string(value), std::to_string(i / 8)});
        }
        AnalysisConfiguration config;
        auto& cfg = config.discriminant;
        cfg.method = "knn_auto";
        cfg.neighbors = 999; // A hidden manual setting must never affect automatic selection.
        cfg.folds = 3;
        cfg.response_column = 0;
        cfg.predictor_columns = {1};
        cfg.batch_column = 2;
        const auto cv = validate_classifiers(x, y, groups, cfg);
        QVERIFY(cv.models.size() == 1 && cv.models.front().predictions == y);
        QVERIFY(cv.selected_neighbors == std::vector<std::size_t>(3, 1));
        for (std::size_t i = 0; i < x.size(); ++i) {
            QCOMPARE(cv.fold[i], groups[i] % 3);
            if (cv.fold[i] == 0) {
                y[i] = 1 - y[i];
            }
        }
        const auto changed = validate_classifiers(x, y, groups, cfg);
        QVERIFY(changed.models.size() == 1 && changed.selected_neighbors.size() == 3);
        QCOMPARE(changed.selected_neighbors[0], cv.selected_neighbors[0]);
        for (std::size_t i = 0; i < x.size(); ++i) {
            if (cv.fold[i] == 0) {
                QCOMPARE(changed.models.front().predictions[i], cv.models.front().predictions[i]);
            }
        }

        const auto page = datalab::application::AnalysisService::discriminant(table, config);
        const auto saved = datalab::infrastructure::output_page_to_json(page);
        const auto loaded = datalab::infrastructure::output_page_from_json(saved);
        QCOMPARE(loaded.configuration.discriminant.method, std::string("knn_auto"));
        QVERIFY(loaded.facts.discriminant && loaded.facts.discriminant->validation.size() == 1);
        const auto detail = std::find_if(loaded.tables.begin(), loaded.tables.end(),
            [](const auto& t) { return t.title == "各折验证结果"; });
        QVERIFY(detail != loaded.tables.end() && detail->rows.size() == 3);
        QCOMPARE(detail->headers.back(), std::string("内层选定 K"));
        for (const auto& row : detail->rows) {
            QCOMPARE(row.back(), std::string("1"));
        }
        cfg.folds = 2;
        const auto impossible = validate_classifiers({{0}, {2}, {1}, {3}},
            {0, 1, 0, 1}, {0, 0, 1, 1}, cfg);
        QVERIFY(impossible.models.empty() && !impossible.diagnostics.empty());
        QCOMPARE(impossible.diagnostics.front().code, std::string("cv_inner_unavailable"));
    }

    void groupedValidationShowsCoverageWithoutInventingRecall()
    {
        DataTable table;
        table.columns = {"Class", "X", "Lot"};
        table.rows = {{"A", "0", "L1"}, {"A", "0", "L1"}, {"A", "0", "L1"},
                      {"A", "0", "L2"}, {"B", "10", "L2"},
                      {"A", "0", "L3"}, {"B", "10", "L3"}};
        AnalysisConfiguration config;
        auto& cfg = config.discriminant;
        cfg.method = "knn";
        cfg.folds = 3;
        cfg.neighbors = 1;
        cfg.response_column = 0;
        cfg.predictor_columns = {1};
        cfg.batch_column = 2;
        const auto page = datalab::application::AnalysisService::discriminant(table, config);
        QVERIFY(page.facts.discriminant && !page.facts.discriminant->validation.empty());
        QCOMPARE(page.facts.discriminant->validation.front().balanced_accuracy, 1.0);
        const auto scores = std::find_if(page.tables.begin(), page.tables.end(),
            [](const auto& t) { return t.title == "各折验证结果"; });
        QVERIFY(scores != page.tables.end());
        QCOMPARE(scores->rows.size(), std::size_t{3});
        QCOMPARE(scores->rows[0][3], std::string("3"));
        QCOMPARE(scores->rows[0][4], std::string("1/2"));
        QCOMPARE(scores->rows[0][7], std::string("*"));
        QCOMPARE(scores->rows[1][7], std::string("100%"));
    }

    void ordinalRecoversOrderedSignal();
    void ldaSeparatesTwoClasses();
    void classificationValidationUsesHeldOutRows();
    void heldOutLabelsCannotBreakPredictionTies();
    void rejectsNonEstimableClassifications();
    void ccfPeakAtLagZeroForAlignedSeries();
    void correlogramPageAndRoundTrip();
};

void P3Batch3OrdinalLdaCcfCorrelogramTest::ordinalRecoversOrderedSignal()
{
    using datalab::domain::statistics::fit_ordinal_logistic;
    // logit P(Y <= j) = theta_j + beta*x. Counts below give the
    // exact cumulative logits at both cuts, including the slope sign.
    std::vector<std::vector<double>> predictors;
    std::vector<std::size_t> response;
    const int counts[3][3] = {{10, 8, 2}, {5, 10, 5}, {2, 8, 10}};
    for (int i = 0; i < 3; ++i) {
        for (std::size_t y = 0; y < 3; ++y) {
            for (int repeat = 0; repeat < counts[i][y]; ++repeat) {
                predictors.push_back({i - 1.0});
                response.push_back(y);
            }
        }
    }
    const auto result = fit_ordinal_logistic(response, predictors, {"L", "M", "H"}, {"X"});
    QCOMPARE(result.observation_count, std::size_t{60});
    QVERIFY(result.converged);
    QCOMPARE(result.thresholds.size(), std::size_t{2});
    QCOMPARE(result.slopes.size(), std::size_t{1});
    QVERIFY(std::abs(result.thresholds[0].estimate + std::log(3.0)) < 1.0e-5);
    QVERIFY(std::abs(result.thresholds[1].estimate - std::log(3.0)) < 1.0e-5);
    QVERIFY(std::abs(result.slopes[0].estimate + std::log(3.0)) < 1.0e-5);
    QVERIFY(result.slopes[0].standard_error > 0.0);

    for (std::size_t i = 0; i < predictors.size(); ++i) {
        const double x = 0.05 * i;
        predictors[i][0] = x;
        response[i] = x < 0.8 ? 0 : (x < 1.8 ? 1 : 2);
    }
    const auto separated = fit_ordinal_logistic(response, predictors, {"L", "M", "H"});
    QVERIFY(!separated.converged);
    QVERIFY(separated.slopes.empty());
    QVERIFY(!separated.diagnostics.empty());
}

void P3Batch3OrdinalLdaCcfCorrelogramTest::ldaSeparatesTwoClasses()
{
    // Include independent within-class variation in both predictors. A
    // perfectly collinear pair belongs to the singular-input test below.
    std::vector<std::vector<double>> predictors;
    std::vector<std::size_t> classes;
    for (int i = 0; i < 20; ++i) {
        predictors.push_back({0.1 * i, 0.05 * i + 0.01 * (i % 3)});
        classes.push_back(0);
        predictors.push_back({8.0 + 0.1 * i, 9.0 + 0.05 * i + 0.01 * (i % 3)});
        classes.push_back(1);
    }
    const auto result = datalab::domain::statistics::linear_discriminant(
        classes, predictors, {"A", "B"});
    QVERIFY(result.train_accuracy > 0.9);
    QCOMPARE(result.class_count, std::size_t{2});
}

void P3Batch3OrdinalLdaCcfCorrelogramTest::classificationValidationUsesHeldOutRows()
{
    DataTable table;
    table.columns = {"Class", "X", "Lot"};
    table.rows = {{"P", "0", "A"}, {"ghost", "NA", "A"}, {"Cpk", "10", "A"},
                  {"P", "1", "B"}, {"Cpk", "9", "B"}, {"P", "10", "C"},
                  {"Cpk", "0", "C"}, {"P", "0", "D"}, {"Cpk", "10", "D"},
                  {"excluded", "4", "E"}, {"missing batch", "4", ""}};
    AnalysisConfiguration config;
    auto& cfg = config.discriminant;
    cfg.method = "compare";
    cfg.folds = 2;
    cfg.neighbors = 1;
    cfg.response_column = 0;
    cfg.predictor_columns = {1};
    cfg.batch_column = 2;
    for (std::size_t i = 0; i < table.rows.size(); ++i) {
        table.row_ids.push_back(1000 + i);
    }
    config.excluded_rows = {9};
    const auto page = datalab::application::AnalysisService::discriminant(table, config);
    QVERIFY(page.facts.discriminant && !page.facts.capability);
    const auto& facts = *page.facts.discriminant;
    QVERIFY(!facts.train_accuracy);
    QCOMPARE(facts.validation.size(), std::size_t{2});
    QCOMPARE(facts.n, std::size_t{8});
    QCOMPARE(facts.class_count, std::size_t{2});
    QCOMPARE(page.method_metadata.missing_count, std::size_t{2});
    QCOMPARE(page.method_metadata.source_rows.size(), std::size_t{8});
    QCOMPARE(page.plots.size(), std::size_t{2});
    QCOMPARE(page.computation_traces.size(), std::size_t{2});
    const auto& knn = page.plots.at(1);
    QCOMPARE(knn.member_source_rows.size(), std::size_t{4});
    QCOMPARE(knn.member_source_rows.at(1), std::vector<std::size_t>({6}));
    QCOMPARE(knn.member_source_rows.at(2), std::vector<std::size_t>({5}));
    QCOMPARE(knn.matrix_values.at(0).at(1), 25.0);
    QCOMPARE(facts.validation[1].accuracy, 0.75);
    QCOMPARE(facts.validation[1].balanced_accuracy, 0.75);
    const auto& errors = page.tables.back();
    QVERIFY(!errors.row_ids.empty());
    QCOMPARE(errors.row_ids.size(), errors.rows.size());
    for (std::size_t i = 0; i < errors.rows.size(); ++i) {
        QCOMPARE(errors.rows[i][0], std::to_string(errors.row_ids[i]));
        QVERIFY(errors.row_ids[i] >= 1000 && errors.row_ids[i] <= 1008);
    }
    const auto saved = datalab::infrastructure::output_page_to_json(page);
    auto restored = datalab::infrastructure::output_page_from_json(saved);
    QVERIFY(restored.facts.discriminant.has_value());
    QCOMPARE(restored.configuration.discriminant.method, cfg.method);
    QCOMPARE(restored.configuration.discriminant.batch_column, cfg.batch_column);
    QCOMPARE(restored.configuration.discriminant.predictor_columns, cfg.predictor_columns);
    QCOMPARE(restored.configuration.discriminant.response_column, cfg.response_column);
    QCOMPARE(restored.configuration.discriminant.neighbors, cfg.neighbors);
    QCOMPARE(restored.configuration.discriminant.folds, cfg.folds);
    QCOMPARE(restored.facts.discriminant->validation.at(1).errors, std::size_t{2});
    QCOMPARE(restored.plots.at(1).member_source_rows.at(1), knn.member_source_rows.at(1));
    QCOMPARE(restored.tables.back().row_ids, errors.row_ids);
    datalab::application::InterpretationService::enrich(restored);
    QVERIFY(!restored.interpretation.empty());
}

void P3Batch3OrdinalLdaCcfCorrelogramTest::heldOutLabelsCannotBreakPredictionTies()
{
    DataTable table;
    table.columns = {"Class", "X", "Lot"};
    table.rows = {{"A", "0", "hold"}, {"B", "2", "hold"},
                  {"B", "-1", "train"}, {"A", "1", "train"}};
    AnalysisConfiguration config;
    auto& cfg = config.discriminant;
    cfg.method = "compare";
    cfg.folds = 2;
    cfg.neighbors = 2;
    cfg.response_column = 0;
    cfg.predictor_columns = {1};
    cfg.batch_column = 2;
    for (int iteration = 0; iteration < 2; ++iteration) {
        const auto page = datalab::application::AnalysisService::discriminant(table, config);
        QCOMPARE(page.plots.size(), std::size_t{2});
        for (const auto& plot : page.plots) {
            QCOMPARE(plot.matrix_labels.at(0), std::string{"A"});
            // X=0 stays in the predicted-A column even after swapping its true label.
            const auto& rows = plot.member_source_rows.at(iteration == 0 ? 0 : 2);
            QVERIFY(!rows.empty() && rows.front() == 0);
        }
        std::swap(table.rows[0][0], table.rows[1][0]);
    }
}

void P3Batch3OrdinalLdaCcfCorrelogramTest::rejectsNonEstimableClassifications()
{
    DataTable table;
    table.columns = {"Class", "X", "Y"};
    table.rows = {{"P", "0", "0"}, {"P", "1", "2"},
                  {"Q", "3", "6"}, {"Q", "4", "8"}};
    AnalysisConfiguration config;
    auto& cfg = config.discriminant;
    cfg.response_column = 0;
    cfg.predictor_columns = {1, 2};
    const auto failed = datalab::application::AnalysisService::discriminant(table, config);
    QVERIFY(!failed.facts.discriminant);
    QVERIFY(failed.tables.empty() && failed.plots.empty());
    QVERIFY(!failed.diagnostics.empty());
    QCOMPARE(failed.diagnostics.front().code, std::string{"lda_singular"});
    const auto same = datalab::domain::statistics::linear_discriminant(
        {0, 0, 1, 1}, {{0.0}, {2.0}, {0.0}, {2.0}}, {"A", "B"});
    QCOMPARE(same.predicted.size(), std::size_t{4});
    QVERIFY(same.ld1.empty() && same.ld2.empty());
    cfg.method = "compare";
    cfg.folds = 2;
    cfg.neighbors = 3;
    const auto bad = datalab::application::AnalysisService::discriminant(table, config);
    QVERIFY(!bad.facts.discriminant && bad.tables.empty() && bad.plots.empty());
    QCOMPARE(bad.diagnostics.at(0).code, std::string{"cv_neighbors"});
    cfg.batch_column = 1;
    const auto leak = datalab::application::AnalysisService::discriminant(table, config);
    QCOMPARE(leak.diagnostics.at(0).code, std::string{"classification_roles"});
}

void P3Batch3OrdinalLdaCcfCorrelogramTest::ccfPeakAtLagZeroForAlignedSeries()
{
    // # source: formula_reference — identical series → ccf(0)=1.
    std::vector<double> series;
    for (int i = 0; i < 40; ++i) {
        series.push_back(std::sin(0.3 * i));
    }
    const auto result = datalab::domain::statistics::compute_ccf(series, series, 5, 0.05);
    QVERIFY(result.ccf.size() > 5);
    double at_zero = 0.0;
    for (std::size_t i = 0; i < result.lags.size(); ++i) {
        if (std::abs(result.lags[i]) < 1.0e-12) {
            at_zero = result.ccf[i];
        }
    }
    QVERIFY(std::abs(at_zero - 1.0) < 1.0e-9);
}

void P3Batch3OrdinalLdaCcfCorrelogramTest::correlogramPageAndRoundTrip()
{
    DataTable table;
    table.columns = {"X1", "X2", "X3", "Ord", "Cls", "A", "B"};
    for (int i = 0; i < 36; ++i) {
        const double x = 0.1 * i;
        table.rows.push_back({
            std::to_string(x),
            std::to_string(2.0 * x + 0.01 * (i % 3)),
            std::to_string(-x + 0.2),
            x < 1.0 ? "1" : (x < 2.0 ? "2" : "3"),
            i < 18 ? "A" : "B",
            std::to_string(std::sin(0.2 * i)),
            std::to_string(std::sin(0.2 * i + 0.1))});
    }

    AnalysisConfiguration ordinal_config;
    ordinal_config.ordinal_logistic.response_column = 3;
    ordinal_config.ordinal_logistic.predictor_columns = {0};
    auto ordinal_page =
        datalab::application::AnalysisService::ordinal_logistic(table, ordinal_config);
    QVERIFY(ordinal_page.facts.ordinal_logistic.has_value());
    QVERIFY(!ordinal_page.facts.ordinal_logistic->converged);
    QVERIFY(!ordinal_page.facts.ordinal_logistic->aic.has_value());
    QVERIFY(!ordinal_page.facts.ordinal_logistic->log_likelihood.has_value());

    AnalysisConfiguration lda_config;
    lda_config.discriminant.response_column = 4;
    lda_config.discriminant.predictor_columns = {0, 1};
    auto lda_page =
        datalab::application::AnalysisService::discriminant(table, lda_config);
    QVERIFY(lda_page.facts.discriminant.has_value());

    AnalysisConfiguration ccf_config;
    ccf_config.ccf.x_column = 5;
    ccf_config.ccf.y_column = 6;
    ccf_config.ccf.max_lag = 4;
    auto ccf_page = datalab::application::AnalysisService::ccf(table, ccf_config);
    QVERIFY(ccf_page.facts.ccf.has_value());

    AnalysisConfiguration corr_config;
    corr_config.correlogram.variable_columns = {0, 1, 2};
    corr_config.correlogram.method = "pearson";
    auto corr_page =
        datalab::application::AnalysisService::correlogram(table, corr_config);
    QVERIFY(corr_page.facts.correlogram.has_value());
    QCOMPARE(corr_page.plots.size(), std::size_t{1});
    // # source: formula_reference — multi-column correlation heatmap page.

    const auto back = datalab::infrastructure::output_page_from_json(
        datalab::infrastructure::output_page_to_json(corr_page));
    QVERIFY(back.facts.correlogram.has_value());

    for (auto* page : {&ordinal_page, &lda_page, &ccf_page, &corr_page}) {
        datalab::application::InterpretationService::enrich(*page);
        for (const auto& section : page->interpretation) {
            for (const auto& bullet : section.bullets) {
                QVERIFY(bullet.find("过程已失控") == std::string::npos);
                QVERIFY(bullet.find("已证明稳定") == std::string::npos);
                QVERIFY(bullet.find("批次合格") == std::string::npos);
                QVERIFY(bullet.find("分布已正态") == std::string::npos);
            }
        }
    }
}

QTEST_MAIN(P3Batch3OrdinalLdaCcfCorrelogramTest)
#include "p3_batch3_ordinal_lda_ccf_correlogram_test.moc"
