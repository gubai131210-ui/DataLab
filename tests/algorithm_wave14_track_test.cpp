#include "application/analysis_service.h"
#include "application/graph_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/graph_visuals.h"
#include "domain/statistics/response_surface_design.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave14TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void simplexDesignPlotFormulaReference();
    void simplexDesignPlotGraphService();
    void simplexDesignPlotQ5Gate();
    void doeCcdFormulaReference();
    void doeCcdServiceAndSerialize();
    void doeCcdFactorCountGate();
    void doeBbdFormulaReference();
    void doeBbdServiceAndSerialize();
    void doeBbdFactorCountGate();
    void mosaicPlotFormulaReference();
    void mosaicPlotGraphService();
    void mosaicPlotTooManyCombinationsGate();
    void wave14InterpretationNoForbiddenPhrases();
};

void AlgorithmWave14TrackTest::simplexDesignPlotFormulaReference()
{
    // # source: formula_reference — 3-component lattice toy.
    std::vector<std::vector<double>> rows = {
        {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0},
        {0.5, 0.5, 0.0}, {0.5, 0.0, 0.5}, {0.0, 0.5, 0.5}, {0.333, 0.333, 0.334}};
    std::vector<std::size_t> source_rows;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        source_rows.push_back(i);
    }
    datalab::domain::statistics::SimplexDesignPlotOptions options;
    options.layout_mode = "single";
    const auto result = datalab::domain::statistics::simplex_design_plot(
        rows, source_rows, {}, options);
    QCOMPARE(result.component_count, std::size_t{3});
    QVERIFY(!result.panels.empty());
    QVERIFY(result.panels.front().points.x_values.size() == rows.size());
}

void AlgorithmWave14TrackTest::simplexDesignPlotGraphService()
{
    DataTable table;
    table.columns = {"x1", "x2", "x3"};
    table.rows = {
        {"1", "0", "0"}, {"0", "1", "0"}, {"0", "0", "1"},
        {"0.5", "0.5", "0"}, {"0.33", "0.33", "0.34"}};
    AnalysisConfiguration config;
    config.graph.graph_kind = "simplex";
    config.graph.variable_columns = {0, 1, 2};
    config.graph.simplex_layout_mode = "single";
    auto page = datalab::application::GraphService::run(table, config);
    QCOMPARE(page.analysis_command_id, std::string("simplex_design_plot"));
    QVERIFY(!page.plots.empty());
}

void AlgorithmWave14TrackTest::simplexDesignPlotQ5Gate()
{
    std::vector<std::vector<double>> rows = {{0.2, 0.2, 0.2, 0.2, 0.2}};
    std::vector<std::size_t> source_rows = {0};
    const auto result = datalab::domain::statistics::simplex_design_plot(
        rows, source_rows, {});
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave14TrackTest::doeCcdFormulaReference()
{
    // # source: formula_reference — 2-factor CCD ccf toy.
    datalab::domain::statistics::ResponseSurfaceDesignOptions options;
    options.design_kind = datalab::domain::statistics::ResponseSurfaceDesignKind::ccd;
    options.ccd_variant = datalab::domain::statistics::CcdVariant::ccf;
    datalab::domain::statistics::ResponseSurfaceFactor f1;
    f1.id = "A";
    f1.name = "A";
    f1.low = -1.0;
    f1.high = 1.0;
    datalab::domain::statistics::ResponseSurfaceFactor f2;
    f2.id = "B";
    f2.name = "B";
    f2.low = -1.0;
    f2.high = 1.0;
    options.factors = {f1, f2};
    const auto design = datalab::domain::statistics::generate_ccd(options);
    QCOMPARE(design.factor_count, std::size_t{2});
    QVERIFY(design.run_count >= std::size_t{5});
    QVERIFY(design.ok);
}

void AlgorithmWave14TrackTest::doeCcdServiceAndSerialize()
{
    // Marker: DesignGenerationFacts
    DataTable table;
    AnalysisConfiguration config;
    config.chart_type = "doe_ccd";
    config.response_surface_design.design_kind = "ccd";
    config.response_surface_design.ccd_variant = "ccf";
    config.response_surface_design.factor_ids = {"A", "B"};
    config.response_surface_design.factor_names = {"A", "B"};
    config.response_surface_design.low_levels = {-1.0, -1.0};
    config.response_surface_design.high_levels = {1.0, 1.0};
    auto page = datalab::application::AnalysisService::doe_response_surface_design(
        table, config);
    QCOMPARE(page.analysis_command_id, std::string("doe_ccd"));
    QVERIFY(page.facts.design_generation.has_value());

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.design_generation.has_value());
    QCOMPARE(restored.facts.design_generation->design_kind, std::string("ccd"));
}

void AlgorithmWave14TrackTest::doeCcdFactorCountGate()
{
    datalab::domain::statistics::ResponseSurfaceDesignOptions options;
    options.design_kind = datalab::domain::statistics::ResponseSurfaceDesignKind::ccd;
    datalab::domain::statistics::ResponseSurfaceFactor f1;
    f1.low = -1.0;
    f1.high = 1.0;
    options.factors = {f1};
    const auto design = datalab::domain::statistics::generate_ccd(options);
    QVERIFY(!design.ok || !design.diagnostics.empty());
}

void AlgorithmWave14TrackTest::doeBbdFormulaReference()
{
    // # source: formula_reference — 3-factor BBD toy.
    datalab::domain::statistics::ResponseSurfaceDesignOptions options;
    options.design_kind = datalab::domain::statistics::ResponseSurfaceDesignKind::bbd;
    for (int i = 0; i < 3; ++i) {
        datalab::domain::statistics::ResponseSurfaceFactor factor;
        factor.id = "F" + std::to_string(i + 1);
        factor.name = factor.id;
        factor.low = -1.0;
        factor.high = 1.0;
        options.factors.push_back(factor);
    }
    const auto design = datalab::domain::statistics::generate_bbd(options);
    QCOMPARE(design.factor_count, std::size_t{3});
    QVERIFY(design.run_count >= std::size_t{10});
    QVERIFY(design.ok);
}

void AlgorithmWave14TrackTest::doeBbdServiceAndSerialize()
{
  DataTable table;
    AnalysisConfiguration config;
    config.chart_type = "doe_bbd";
    config.response_surface_design.design_kind = "bbd";
    config.response_surface_design.factor_ids = {"A", "B", "C"};
    config.response_surface_design.factor_names = {"A", "B", "C"};
    config.response_surface_design.low_levels = {-1.0, -1.0, -1.0};
    config.response_surface_design.high_levels = {1.0, 1.0, 1.0};
    auto page = datalab::application::AnalysisService::doe_response_surface_design(
        table, config);
    QCOMPARE(page.analysis_command_id, std::string("doe_bbd"));
    QVERIFY(page.facts.design_generation.has_value());
}

void AlgorithmWave14TrackTest::doeBbdFactorCountGate()
{
    datalab::domain::statistics::ResponseSurfaceDesignOptions options;
    options.design_kind = datalab::domain::statistics::ResponseSurfaceDesignKind::bbd;
    datalab::domain::statistics::ResponseSurfaceFactor f1;
    f1.low = -1.0;
    f1.high = 1.0;
    datalab::domain::statistics::ResponseSurfaceFactor f2;
    f2.low = -1.0;
    f2.high = 1.0;
    options.factors = {f1, f2};
    const auto design = datalab::domain::statistics::generate_bbd(options);
    QVERIFY(!design.ok || !design.diagnostics.empty());
}

void AlgorithmWave14TrackTest::mosaicPlotFormulaReference()
{
    // # source: formula_reference — 3 categorical columns 12 unique combos.
    std::vector<std::vector<std::string>> categories = {
        {"A", "A", "A", "A", "B", "B", "B", "B", "C", "C", "C", "C"},
        {"X", "X", "Y", "Y", "X", "X", "Y", "Y", "X", "X", "Y", "Y"},
        {"1", "2", "1", "2", "1", "2", "1", "2", "1", "2", "1", "2"}};
    std::vector<std::size_t> source_rows;
    for (std::size_t i = 0; i < 12; ++i) {
        source_rows.push_back(i);
    }
    datalab::domain::statistics::MosaicPlotOptions options;
    const auto result = datalab::domain::statistics::mosaic_plot(
        categories, source_rows, options);
    QCOMPARE(result.combination_count, std::size_t{12});
    QCOMPARE(result.combination_labels.size(), std::size_t{12});
}

void AlgorithmWave14TrackTest::mosaicPlotGraphService()
{
    DataTable table;
    table.columns = {"G1", "G2", "G3"};
    table.rows = {
        {"A", "X", "1"}, {"A", "Y", "1"}, {"B", "X", "2"},
        {"B", "Y", "2"}, {"C", "X", "1"}, {"C", "Y", "2"}};
    AnalysisConfiguration config;
    config.graph.graph_kind = "mosaic";
    config.graph.variable_columns = {0, 1, 2};
    config.graph.mosaic_measure_mode = "count";
    auto page = datalab::application::GraphService::run(table, config);
    QCOMPARE(page.analysis_command_id, std::string("mosaic_plot"));
    QVERIFY(!page.plots.empty());
}

void AlgorithmWave14TrackTest::mosaicPlotTooManyCombinationsGate()
{
    std::vector<std::vector<std::string>> categories = {
        std::vector<std::string>(40, "A"),
        std::vector<std::string>(40, "B")};
    for (std::size_t i = 0; i < 40; ++i) {
        categories[0][i] = std::string("L") + std::to_string(i);
    }
    std::vector<std::size_t> source_rows;
    for (std::size_t i = 0; i < 40; ++i) {
        source_rows.push_back(i);
    }
    datalab::domain::statistics::MosaicPlotOptions options;
    options.max_combinations = 30;
    const auto result = datalab::domain::statistics::mosaic_plot(
        categories, source_rows, options);
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave14TrackTest::wave14InterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"x1", "x2", "x3"};
    table.rows = {{"1", "0", "0"}, {"0", "1", "0"}};
    AnalysisConfiguration config;
    config.graph.graph_kind = "simplex";
    config.graph.variable_columns = {0, 1, 2};
    auto page = datalab::application::GraphService::run(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("见 md") == std::string::npos);
            QVERIFY(bullet.find("见md") == std::string::npos);
        }
    }
}

QTEST_MAIN(AlgorithmWave14TrackTest)
#include "algorithm_wave14_track_test.moc"
