#include "application/analysis_service.h"
#include "application/graph_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/analyze_definitive_screening.h"
#include "domain/statistics/mixture_extreme_vertices_design.h"
#include "domain/statistics/graph_visuals.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave13TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void analyzeDefinitiveScreeningFormulaReference();
    void analyzeDefinitiveScreeningServiceAndSerialize();
    void analyzeDefinitiveScreeningFactorCountGate();
    void mixtureExtremeVerticesDesignFormulaReference();
    void mixtureExtremeVerticesDesignServiceAndSerialize();
    void mixtureExtremeVerticesDesignQGate();
    void dotplotFormulaReference();
    void dotplotGraphService();
    void dotplotEmptyYGate();
    void bubblePlotFormulaReference();
    void bubblePlotGraphService();
    void bubblePlotNonPositiveSizeGate();
    void wave13InterpretationNoForbiddenPhrases();
};

void AlgorithmWave13TrackTest::analyzeDefinitiveScreeningFormulaReference()
{
    // # source: formula_reference — 6-factor toy DSD response.
    std::vector<double> y = {12.0, 10.5, 11.0, 9.8, 12.2, 10.1, 11.5, 9.9, 12.4};
    std::vector<std::vector<double>> factors = {
        {-1, -1, -1, -1, -1, -1}, {1, -1, -1, -1, 1, 1}, {0, 0, 0, 0, 0, 0},
        {1, 1, -1, -1, -1, 1}, {-1, 1, 1, -1, 1, -1}, {1, -1, 1, 1, -1, 0},
        {-1, 1, -1, 1, 0, 1}, {1, 1, 1, 1, 1, -1}, {-1, -1, 1, 1, -1, 0}};
    std::vector<std::string> labels = {"A", "B", "C", "D", "E", "F"};
    const auto result = datalab::domain::statistics::fit_analyze_definitive_screening(
        y, factors, labels);
    QCOMPARE(result.observation_count, std::size_t{9});
    QCOMPARE(result.factor_count, std::size_t{6});
    QVERIFY(result.yme.size() == y.size());
    QVERIFY(result.y2nd.size() == y.size());
}

void AlgorithmWave13TrackTest::analyzeDefinitiveScreeningServiceAndSerialize()
{
    // Marker: AnalyzeDefinitiveScreeningFacts
    DataTable table;
    table.columns = {"Y", "A", "B", "C", "D"};
    table.rows = {
        {"12", "-1", "-1", "-1", "-1"}, {"10", "1", "-1", "-1", "1"},
        {"11", "0", "0", "0", "0"}, {"9", "1", "1", "-1", "-1"},
        {"12", "-1", "1", "1", "-1"}, {"10", "1", "-1", "1", "1"},
        {"11", "-1", "1", "-1", "1"}, {"9", "1", "1", "1", "1"},
        {"12", "-1", "-1", "1", "1"}};
    AnalysisConfiguration config;
    config.analyze_definitive_screening.response_column = 0;
    config.analyze_definitive_screening.factor_columns = {1, 2, 3, 4};
    auto page = datalab::application::AnalysisService::analyze_definitive_screening(
        table, config);
    QVERIFY(page.facts.analyze_definitive_screening.has_value());
    QCOMPARE(page.analysis_command_id, std::string("analyze_definitive_screening"));

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.analyze_definitive_screening.has_value());
    QCOMPARE(restored.facts.analyze_definitive_screening->algorithm_id,
             std::string("analyze_definitive_screening_yme_y2nd"));
}

void AlgorithmWave13TrackTest::analyzeDefinitiveScreeningFactorCountGate()
{
    std::vector<double> y = {1.0, 2.0, 3.0};
    std::vector<std::vector<double>> factors = {{1.0, 2.0, 3.0}};
    const auto result = datalab::domain::statistics::fit_analyze_definitive_screening(
        y, factors, {"A", "B", "C"});
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave13TrackTest::mixtureExtremeVerticesDesignFormulaReference()
{
    // # source: formula_reference — 3 components no constraints.
    datalab::domain::statistics::MixtureExtremeVerticesDesignOptions options;
    options.component_count = 3;
    options.component_names = {"x1", "x2", "x3"};
    options.lower_bounds = {0.0, 0.0, 0.0};
    options.upper_bounds = {1.0, 1.0, 1.0};
    const auto design =
        datalab::domain::statistics::generate_mixture_extreme_vertices_design(options);
    QCOMPARE(design.component_count, std::size_t{3});
    QVERIFY(design.vertex_count >= std::size_t{3});
    QVERIFY(design.run_count >= design.vertex_count);
}

void AlgorithmWave13TrackTest::mixtureExtremeVerticesDesignServiceAndSerialize()
{
    // Marker: MixtureExtremeVerticesDesignFacts
    DataTable table;
    AnalysisConfiguration config;
    config.mixture_extreme_vertices_design.component_count = 3;
    config.mixture_extreme_vertices_design.component_names = {"x1", "x2", "x3"};
    config.mixture_extreme_vertices_design.lower_bounds = {0.0, 0.0, 0.0};
    config.mixture_extreme_vertices_design.upper_bounds = {1.0, 1.0, 1.0};
    auto page = datalab::application::AnalysisService::mixture_extreme_vertices_design(
        table, config);
    QVERIFY(page.facts.mixture_extreme_vertices_design.has_value());
    QCOMPARE(page.analysis_command_id, std::string("mixture_extreme_vertices_design"));

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.mixture_extreme_vertices_design.has_value());
}

void AlgorithmWave13TrackTest::mixtureExtremeVerticesDesignQGate()
{
    datalab::domain::statistics::MixtureExtremeVerticesDesignOptions options;
    options.component_count = 6;
    const auto design =
        datalab::domain::statistics::generate_mixture_extreme_vertices_design(options);
    QVERIFY(!design.diagnostics.empty());
}

void AlgorithmWave13TrackTest::dotplotFormulaReference()
{
    // # source: formula_reference — 20 points simple.
    std::vector<double> values;
    std::vector<std::size_t> rows;
    for (int i = 0; i < 20; ++i) {
        values.push_back(static_cast<double>(i));
        rows.push_back(static_cast<std::size_t>(i));
    }
    datalab::domain::statistics::DotplotOptions options;
    options.layout_mode = "simple";
    const auto result = datalab::domain::statistics::dotplot(values, rows, {}, options);
    QCOMPARE(result.values.size(), std::size_t{20});
    QCOMPARE(result.layout_mode, std::string("simple"));
}

void AlgorithmWave13TrackTest::dotplotGraphService()
{
    DataTable table;
    table.columns = {"Y", "G"};
    for (int i = 0; i < 10; ++i) {
        table.rows.push_back({std::to_string(i), i < 5 ? "A" : "B"});
    }
    AnalysisConfiguration config;
    config.graph.graph_kind = "dotplot";
    config.graph.y_column = 0;
    config.graph.by_column = 1;
    config.graph.dotplot_layout_mode = "with_groups";
    auto page = datalab::application::GraphService::run(table, config);
    QCOMPARE(page.analysis_command_id, std::string("dotplot"));
    QVERIFY(!page.plots.empty());
}

void AlgorithmWave13TrackTest::dotplotEmptyYGate()
{
    const auto result = datalab::domain::statistics::dotplot({}, {}, {});
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave13TrackTest::bubblePlotFormulaReference()
{
    // # source: formula_reference — 3-column bubble with size_mode.
    std::vector<double> x = {1.0, 2.0, 3.0};
    std::vector<double> y = {2.0, 4.0, 6.0};
    std::vector<double> sizes = {10.0, 20.0, 40.0};
    std::vector<std::size_t> rows = {0, 1, 2};
    datalab::domain::statistics::BubblePlotOptions options;
    options.size_mode = "radius";
    const auto result = datalab::domain::statistics::bubble_plot(
        x, y, sizes, rows, {}, {}, options);
    QCOMPARE(result.points.x_values.size(), std::size_t{3});
    QCOMPARE(result.size_mode, std::string("radius"));
}

void AlgorithmWave13TrackTest::bubblePlotGraphService()
{
    DataTable table;
    table.columns = {"X", "Y", "S"};
    table.rows = {{"1", "2", "10"}, {"2", "4", "20"}, {"3", "6", "30"}};
    AnalysisConfiguration config;
    config.graph.graph_kind = "bubble";
    config.graph.x_column = 0;
    config.graph.y_column = 1;
    config.graph.size_column = 2;
    config.graph.bubble_size_mode = "area";
    auto page = datalab::application::GraphService::run(table, config);
    QCOMPARE(page.analysis_command_id, std::string("bubble_plot"));
    QVERIFY(!page.plots.empty());
}

void AlgorithmWave13TrackTest::bubblePlotNonPositiveSizeGate()
{
    const auto result = datalab::domain::statistics::bubble_plot(
        {1.0}, {2.0}, {0.0}, {0});
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave13TrackTest::wave13InterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"Y", "A", "B", "C", "D"};
    table.rows = {
        {"12", "-1", "-1", "-1", "-1"}, {"10", "1", "-1", "-1", "1"},
        {"11", "0", "0", "0", "0"}, {"9", "1", "1", "-1", "-1"},
        {"12", "-1", "1", "1", "-1"}, {"10", "1", "-1", "1", "1"},
        {"11", "-1", "1", "-1", "1"}, {"9", "1", "1", "1", "1"},
        {"12", "-1", "-1", "1", "1"}};
    AnalysisConfiguration config;
    config.analyze_definitive_screening.response_column = 0;
    config.analyze_definitive_screening.factor_columns = {1, 2, 3, 4};
    auto page = datalab::application::AnalysisService::analyze_definitive_screening(
        table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("Minitab") == std::string::npos);
            QVERIFY(bullet.find("golden") == std::string::npos);
            QVERIFY(bullet.find("见 md") == std::string::npos);
        }
    }
}

QTEST_MAIN(AlgorithmWave13TrackTest)
#include "algorithm_wave13_track_test.moc"
