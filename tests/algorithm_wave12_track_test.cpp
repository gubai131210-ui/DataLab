#include "application/analysis_service.h"
#include "application/graph_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/pls_regression.h"
#include "domain/statistics/definitive_screening_design.h"
#include "domain/statistics/best_subsets_regression.h"
#include "domain/statistics/graph_visuals.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave12TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void plsRegressionFormulaReference();
    void plsRegressionServiceAndSerialize();
    void plsRegressionPredictorGate();
    void definitiveScreeningDesignFormulaReference();
    void definitiveScreeningDesignServiceAndSerialize();
    void definitiveScreeningDesignFactorCountGate();
    void parallelPlotFormulaReference();
    void parallelPlotGraphService();
    void parallelPlotScaleLimits();
    void bestSubsetsRegressionFormulaReference();
    void bestSubsetsRegressionServiceAndSerialize();
    void bestSubsetsRegressionPredictorGate();
    void wave12InterpretationNoForbiddenPhrases();
};

void AlgorithmWave12TrackTest::plsRegressionFormulaReference()
{
    // # source: formula_reference — NIPALS 2 predictors toy.
    std::vector<double> y = {2.0, 4.0, 5.0, 7.0, 8.0, 10.0};
    std::vector<std::vector<double>> x = {
        {1.0, 0.5}, {2.0, 1.0}, {3.0, 1.5},
        {4.0, 2.0}, {5.0, 2.5}, {6.0, 3.0}};
    datalab::domain::statistics::PlsRegressionOptions options;
    options.min_components = 1;
    options.max_components = 2;
    const auto result = datalab::domain::statistics::fit_pls_regression(
        y, x, {"X1", "X2"}, options);
    QCOMPARE(result.observation_count, std::size_t{6});
    QCOMPARE(result.predictor_count, std::size_t{2});
    QVERIFY(result.selected_component_count >= std::size_t{1});
    QVERIFY(!result.model_selection.empty());
    QVERIFY(!result.coefficients.empty());
}

void AlgorithmWave12TrackTest::plsRegressionServiceAndSerialize()
{
    // Marker: PlsRegressionFacts
    DataTable table;
    table.columns = {"Y", "X1", "X2"};
    table.rows = {
        {"2", "1", "0.5"}, {"4", "2", "1"}, {"5", "3", "1.5"},
        {"7", "4", "2"}, {"8", "5", "2.5"}, {"10", "6", "3"}};
    AnalysisConfiguration config;
    config.pls_regression.response_column = 0;
    config.pls_regression.predictor_columns = {1, 2};
    auto page = datalab::application::AnalysisService::pls_regression(table, config);
    QVERIFY(page.facts.pls_regression.has_value());
    QCOMPARE(page.facts.pls_regression->algorithm_id,
             std::string("pls_regression_nipals"));

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.pls_regression.has_value());
    QCOMPARE(restored.facts.pls_regression->predictor_count, std::size_t{2});
}

void AlgorithmWave12TrackTest::plsRegressionPredictorGate()
{
    std::vector<double> y = {1.0, 2.0, 3.0, 4.0};
    std::vector<std::vector<double>> x = {{1.0}, {2.0}, {3.0}, {4.0}};
    const auto result = datalab::domain::statistics::fit_pls_regression(
        y, x, {"X1"});
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave12TrackTest::definitiveScreeningDesignFormulaReference()
{
    // # source: formula_reference — 4 factors D=[C;-C;0] → 9 runs.
    datalab::domain::statistics::DefinitiveScreeningDesignOptions options;
    for (const char* name : {"A", "B", "C", "D"}) {
        datalab::domain::statistics::DefinitiveScreeningFactor factor;
        factor.name = name;
        options.factors.push_back(factor);
    }
    options.randomize = false;
    const auto result =
        datalab::domain::statistics::generate_definitive_screening_design(options);
    QCOMPARE(result.factor_count, std::size_t{4});
    QCOMPARE(result.run_count, std::size_t{9});
    for (const auto& run : result.runs) {
        QCOMPARE(run.coded_levels.size(), std::size_t{4});
    }
}

void AlgorithmWave12TrackTest::definitiveScreeningDesignServiceAndSerialize()
{
    // Marker: DefinitiveScreeningDesignFacts
    DataTable table;
    AnalysisConfiguration config;
    config.definitive_screening_design.factor_names = {"A", "B", "C", "D"};
    config.definitive_screening_design.low_levels = {"-1", "-1", "-1", "-1"};
    config.definitive_screening_design.center_levels = {"0", "0", "0", "0"};
    config.definitive_screening_design.high_levels = {"+1", "+1", "+1", "+1"};
    auto page = datalab::application::AnalysisService::definitive_screening_design(
        table, config);
    QVERIFY(page.facts.definitive_screening_design.has_value());
    QCOMPARE(page.facts.definitive_screening_design->run_count, std::size_t{9});

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.definitive_screening_design.has_value());
    QCOMPARE(restored.facts.definitive_screening_design->algorithm_id,
             std::string("definitive_screening_design_conference"));
}

void AlgorithmWave12TrackTest::definitiveScreeningDesignFactorCountGate()
{
    datalab::domain::statistics::DefinitiveScreeningDesignOptions options;
    for (const char* name : {"A", "B", "C"}) {
        datalab::domain::statistics::DefinitiveScreeningFactor factor;
        factor.name = name;
        options.factors.push_back(factor);
    }
    const auto result =
        datalab::domain::statistics::generate_definitive_screening_design(options);
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave12TrackTest::parallelPlotFormulaReference()
{
    // # source: formula_reference — percent_range scaling.
    std::vector<std::vector<double>> columns = {
        {1.0, 2.0, 3.0, 4.0},
        {10.0, 20.0, 30.0, 40.0}};
    datalab::domain::statistics::ParallelPlotOptions options;
    options.y_scale_mode = "percent_range";
    options.sort_by_variation = true;
    const auto result = datalab::domain::statistics::parallel_plot(
        columns, {"V1", "V2"}, {0, 1, 2, 3}, {}, options);
    QCOMPARE(result.labels.size(), std::size_t{2});
    QCOMPARE(result.rows.size(), std::size_t{4});
    QCOMPARE(result.y_scale_mode, std::string("percent_range"));
    QVERIFY(result.sort_by_variation);
    QCOMPARE(result.labels[0], std::string("V2"));
    QCOMPARE(result.rows[0][0], 0.0);
    QCOMPARE(result.rows[3][1], 1.0);
    QVERIFY(std::abs(result.rows[1][0] - 1.0 / 3.0) < 1.0e-14);
}

void AlgorithmWave12TrackTest::parallelPlotGraphService()
{
    DataTable table;
    table.columns = {"V1", "V2"};
    table.rows = {{"1", "10"}, {"2", "20"}, {"3", "30"}, {"4", "40"}};
    AnalysisConfiguration config;
    config.graph.graph_kind = "parallel";
    config.graph.variable_columns = {0, 1};
    config.graph.y_scale_mode = "standard_units";
    config.graph.parallel_layout = "individual_by_group";
    config.graph.sort_by_variation = true;
    table.columns.push_back("group");
    for (auto& row : table.rows) {
        row.push_back("A");
    }
    config.graph.by_column = 2;
    auto page = datalab::application::GraphService::run(table, config);
    QCOMPARE(page.analysis_command_id, std::string("parallel_plot"));
    QVERIFY(!page.plots.empty());
    const auto& plot = page.plots.front();
    QCOMPARE(plot.y_axis_title, std::string("标准分数"));
    QVERIFY(plot.lower.at(0) < -1.0);
    QVERIFY(plot.upper.at(1) > 1.0);
    const auto restored = datalab::infrastructure::deserialize_output_page(
        datalab::infrastructure::serialize_output_page(page));
    QCOMPARE(restored.configuration.graph.y_scale_mode, config.graph.y_scale_mode);
    QCOMPARE(restored.configuration.graph.parallel_layout, config.graph.parallel_layout);
    QVERIFY(restored.configuration.graph.sort_by_variation);
    const auto replay = datalab::application::GraphService::run(table, restored.configuration);
    QVERIFY(!replay.plots.empty());
    QCOMPARE(replay.plots.front().lower, plot.lower);
    QCOMPARE(replay.plots.front().upper, plot.upper);
    QCOMPARE(replay.plots.front().matrix_labels, plot.matrix_labels);
    config.graph.y_scale_mode = "original";
    const auto raw = datalab::application::GraphService::run(table, config);
    QVERIFY(!raw.plots.empty());
    QCOMPARE(raw.plots.front().y_axis_title, std::string("原始值"));
    QCOMPARE(raw.plots.front().lower, (std::vector<double>{1.0, 1.0}));
    QCOMPARE(raw.plots.front().upper, (std::vector<double>{40.0, 40.0}));
}

void AlgorithmWave12TrackTest::parallelPlotScaleLimits()
{
    using datalab::domain::statistics::parallel_plot;
    datalab::domain::statistics::ParallelPlotOptions opts;
    const auto large = std::numeric_limits<double>::max();
    const auto missing = std::numeric_limits<double>::quiet_NaN();
    const std::vector<std::vector<double>> values = {
        {8.0, 8.0, 8.0}, {-large, 0.0, large}, {missing, 1.0, 3.0}};
    const std::vector<std::string> labels = {"constant", "large", "missing"};
    const std::vector<std::size_t> ids = {12, 14, 17};
    const auto range = parallel_plot(values, labels, ids, {}, opts);
    QCOMPARE(range.rows.size(), ids.size());
    QCOMPARE(range.rows[1][0], 0.5);
    QCOMPARE(range.rows[1][1], 0.5);
    QVERIFY(std::isnan(range.rows[0][2]));
    opts.y_scale_mode = "standard_units";
    const auto z = parallel_plot(values, labels, ids, {}, opts);
    QCOMPARE(z.rows.size(), ids.size());
    QCOMPARE(z.rows[0][0], 0.0);
    QVERIFY(std::abs(z.rows[0][1] + 1.0) < 1.0e-14);
    QVERIFY(std::abs(z.rows[1][2] + std::sqrt(0.5)) < 1.0e-14);
    for (std::size_t axis = 0; axis < labels.size(); ++axis) {
        QVERIFY(std::abs(z.minima.at(axis) + 1.0) < 1.0e-14);
        QVERIFY(std::abs(z.maxima.at(axis) - 1.0) < 1.0e-14);
    }
    opts.y_scale_mode = "original";
    opts.sort_by_variation = true;
    const auto raw = parallel_plot(values, labels, ids, {}, opts);
    QCOMPARE(raw.labels.front(), std::string("large"));
    QCOMPARE(raw.labels.back(), std::string("constant"));
    QCOMPARE(raw.rows.at(0).at(0), -large);
    QCOMPARE(raw.minima.at(1), -large);
    QCOMPARE(raw.maxima.at(2), large);
    QCOMPARE(raw.source_rows, ids);
    const auto extremes = parallel_plot({{-large, large / 2.0}, {-large, large}},
                                        {"smaller", "larger"}, {1, 2}, {}, opts);
    QCOMPARE(extremes.labels.front(), std::string("larger"));
    const auto malformed = parallel_plot({{1.0}, {2.0, 3.0}}, {"A", "B"}, {}, {}, opts);
    QVERIFY(!malformed.diagnostics.empty());
    QVERIFY(malformed.rows.empty());
}

void AlgorithmWave12TrackTest::bestSubsetsRegressionFormulaReference()
{
    // # source: formula_reference — 2 predictors exhaustive.
    std::vector<double> y = {2.0, 4.0, 5.0, 7.0, 8.0, 10.0};
    std::vector<std::vector<double>> x = {
        {1.0, 0.5}, {2.0, 1.0}, {3.0, 1.5},
        {4.0, 2.0}, {5.0, 2.5}, {6.0, 3.0}};
    const auto result = datalab::domain::statistics::fit_best_subsets_regression(
        y, x, {"X1", "X2"}, 1, 2, 1);
    QCOMPARE(result.observation_count, std::size_t{6});
    QCOMPARE(result.candidate_count, std::size_t{2});
    QVERIFY(!result.model_summaries.empty());
}

void AlgorithmWave12TrackTest::bestSubsetsRegressionServiceAndSerialize()
{
    // Marker: BestSubsetsRegressionFacts
    DataTable table;
    table.columns = {"Y", "X1", "X2"};
    table.rows = {
        {"2", "1", "0.5"}, {"4", "2", "1"}, {"5", "3", "1.5"},
        {"7", "4", "2"}, {"8", "5", "2.5"}, {"10", "6", "3"}};
    AnalysisConfiguration config;
    config.best_subsets_regression.response_column = 0;
    config.best_subsets_regression.predictor_columns = {1, 2};
    auto page = datalab::application::AnalysisService::best_subsets_regression(
        table, config);
    QVERIFY(page.facts.best_subsets_regression.has_value());
    QCOMPARE(page.analysis_command_id, std::string("best_subsets_regression"));

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.best_subsets_regression.has_value());
}

void AlgorithmWave12TrackTest::bestSubsetsRegressionPredictorGate()
{
    std::vector<double> y(20, 1.0);
    std::vector<std::vector<double>> x(20, std::vector<double>(16, 1.0));
    std::vector<std::string> labels(16, "X");
    const auto result = datalab::domain::statistics::fit_best_subsets_regression(
        y, x, labels);
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave12TrackTest::wave12InterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"Y", "X1", "X2"};
    table.rows = {
        {"2", "1", "0.5"}, {"4", "2", "1"}, {"5", "3", "1.5"},
        {"7", "4", "2"}, {"8", "5", "2.5"}, {"10", "6", "3"}};
    AnalysisConfiguration config;
    config.pls_regression.response_column = 0;
    config.pls_regression.predictor_columns = {1, 2};
    auto page = datalab::application::AnalysisService::pls_regression(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("Minitab") == std::string::npos);
            QVERIFY(bullet.find("golden") == std::string::npos);
            QVERIFY(bullet.find("见 md") == std::string::npos);
            QVERIFY(bullet.find("见md") == std::string::npos);
        }
    }
}

QTEST_MAIN(AlgorithmWave12TrackTest)
#include "algorithm_wave12_track_test.moc"
