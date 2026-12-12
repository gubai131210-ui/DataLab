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
    config.graph.parallel_layout = "individual";
    auto page = datalab::application::GraphService::run(table, config);
    QCOMPARE(page.analysis_command_id, std::string("parallel_plot"));
    QVERIFY(!page.plots.empty());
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
