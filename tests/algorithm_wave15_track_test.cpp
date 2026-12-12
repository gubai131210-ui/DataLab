#include "application/analysis_service.h"
#include "application/graph_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/bootstrap_two_sample.h"
#include "domain/statistics/cox_counting_process.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave15TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void coxCountingProcessFormulaReference();
    void coxCountingProcessInvalidIntervalGate();
    void coxCountingProcessServiceAndSerialize();
    void bootstrapTwoSampleBcaFormulaReference();
    void bootstrapTwoSampleSmallNGate();
    void bootstrapTwoSampleSerializeRoundTrip();
    void responseOptimizationServiceNonEmpty();
    void graphGalleryScatterToHistogramReuseColumns();
    void graphGalleryMissingColumnDiagnostic();
    void graphGalleryServiceReturnsPlots();
    void graphGallerySerializeRoundTrip();
    void wave15InterpretationNoForbiddenPhrases();
};

void AlgorithmWave15TrackTest::coxCountingProcessFormulaReference()
{
    // # source: formula_reference — 2-subject interval toy.
    // Subject A: (0,5] censored cov=0; (5,10] event cov=1
    // Subject B: (0,8] event cov=0
    std::vector<datalab::domain::statistics::CoxCountingProcessInterval> intervals = {
        {0.0, 5.0, false, "A", {0.0}, 0},
        {5.0, 10.0, true, "A", {1.0}, 1},
        {0.0, 8.0, true, "B", {0.0}, 2},
    };
    datalab::domain::statistics::CoxCountingProcessOptions options;
    options.ties_method = "efron";
    options.robust_variance = true;
    options.covariate_labels = {"X1"};
    const auto result = datalab::domain::statistics::fit_cox_counting_process(
        intervals, options);
    QCOMPARE(result.interval_count, std::size_t{3});
    QCOMPARE(result.subject_count, std::size_t{2});
    QCOMPARE(result.events, std::size_t{2});
    QVERIFY(!result.coefficients.empty());
    QVERIFY(std::isfinite(result.log_likelihood));
    QCOMPARE(result.algorithm_id, std::string("cox_counting_process"));
}

void AlgorithmWave15TrackTest::coxCountingProcessInvalidIntervalGate()
{
    std::vector<datalab::domain::statistics::CoxCountingProcessInterval> intervals = {
        {5.0, 5.0, true, "A", {0.0}, 0},
        {0.0, 8.0, true, "B", {0.0}, 1},
    };
    const auto result = datalab::domain::statistics::fit_cox_counting_process(intervals);
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave15TrackTest::coxCountingProcessServiceAndSerialize()
{
    // Marker: CoxCountingProcessFacts
    DataTable table;
    table.columns = {"Start", "End", "Event", "CaseID", "X"};
    table.rows = {
        {"0", "5", "0", "A", "0"},
        {"5", "10", "1", "A", "1"},
        {"0", "8", "1", "B", "0"},
    };
    AnalysisConfiguration config;
    config.chart_type = "cox_counting_process";
    config.cox_counting_process.start_column = 0;
    config.cox_counting_process.end_column = 1;
    config.cox_counting_process.event_column = 2;
    config.cox_counting_process.case_id_column = 3;
    config.cox_counting_process.covariate_columns = {4};
    auto page = datalab::application::AnalysisService::cox_counting_process(table, config);
    QCOMPARE(page.analysis_command_id, std::string("cox_counting_process"));
    QVERIFY(page.facts.cox_counting_process.has_value());
    QVERIFY(!page.facts.cox_counting_process->coefficients.empty());

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.cox_counting_process.has_value());
    QCOMPARE(restored.facts.cox_counting_process->algorithm_id,
             std::string("cox_counting_process"));
}

void AlgorithmWave15TrackTest::bootstrapTwoSampleBcaFormulaReference()
{
    // # source: formula_reference — BCa toy; fixed seed for reproducibility.
    const std::vector<double> first = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0};
    const std::vector<double> second = {2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0};
    datalab::domain::statistics::BootstrapTwoSampleOptions options;
    options.method = "bca";
    options.replicates = 120;
    options.seed = 42;
    options.confidence_level = 0.95;
    const auto result = datalab::domain::statistics::bootstrap_two_sample_mean_difference_ci(
        first, second, options);
    QCOMPARE(result.method, std::string("bca"));
    QVERIFY(result.bca_z0.has_value());
    QVERIFY(result.bca_a.has_value());
    QVERIFY(result.ci_lower.has_value());
    QVERIFY(result.ci_upper.has_value());
}

void AlgorithmWave15TrackTest::bootstrapTwoSampleSmallNGate()
{
    const std::vector<double> first = {1.0, 2.0, 3.0};
    const std::vector<double> second = {4.0, 5.0, 6.0};
    datalab::domain::statistics::BootstrapTwoSampleOptions options;
    options.method = "bca";
    options.replicates = 200;
    const auto result = datalab::domain::statistics::bootstrap_two_sample_mean_difference_ci(
        first, second, options);
    QVERIFY(!result.diagnostics.empty());
}

void AlgorithmWave15TrackTest::bootstrapTwoSampleSerializeRoundTrip()
{
    DataTable table;
    table.columns = {"A", "B"};
    for (int i = 0; i < 10; ++i) {
        table.rows.push_back({std::to_string(i + 1), std::to_string(i + 2)});
    }
    AnalysisConfiguration config;
    config.chart_type = "bootstrap_two_sample";
    config.bootstrap_two_sample.first_column = 0;
    config.bootstrap_two_sample.second_column = 1;
    config.bootstrap_two_sample.replicates = 100;
    config.bootstrap_two_sample.seed = 7;
    config.bootstrap_two_sample.method = "bca";
    auto page = datalab::application::AnalysisService::bootstrap_two_sample(table, config);
    QVERIFY(page.facts.bootstrap_two_sample.has_value());
    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.bootstrap_two_sample.has_value());
    QCOMPARE(restored.facts.bootstrap_two_sample->method, std::string("bca"));
}

void AlgorithmWave15TrackTest::responseOptimizationServiceNonEmpty()
{
    DataTable table;
    table.columns = {"A", "B", "Y"};
    table.rows = {
        {"-1", "-1", "10"}, {"1", "-1", "12"}, {"-1", "1", "14"}, {"1", "1", "16"},
        {"0", "0", "15"}, {"-1", "0", "11"}, {"1", "0", "13"}, {"0", "-1", "10.5"},
        {"0", "1", "14.5"},
    };
    AnalysisConfiguration config;
    config.chart_type = "response_optimization";
    config.doe.factor_columns = {0, 1};
    config.doe.response_columns = {2};
    config.doe.optimization_goal = "maximize";
    auto page = datalab::application::AnalysisService::response_optimization(table, config);
    QCOMPARE(page.analysis_command_id, std::string("response_optimization"));
    QVERIFY(!page.tables.empty());
}

static DataTable make_numeric_table()
{
    DataTable table;
    table.columns = {"X", "Y", "Group"};
    table.rows = {
        {"1", "2.1", "A"}, {"2", "3.4", "A"}, {"3", "4.2", "B"},
        {"4", "5.0", "B"}, {"5", "6.1", "A"}, {"6", "7.3", "B"}};
    return table;
}

void AlgorithmWave15TrackTest::graphGalleryScatterToHistogramReuseColumns()
{
    const DataTable table = make_numeric_table();
    AnalysisConfiguration scatter_config;
    scatter_config.chart_type = "graph_gallery";
    scatter_config.graph_gallery.gallery_kind = "scatter";
    scatter_config.graph_gallery.x_column = 0;
    scatter_config.graph_gallery.y_column = 1;
    auto scatter_page =
        datalab::application::GraphService::graph_gallery(table, scatter_config);
    QCOMPARE(scatter_page.analysis_command_id, std::string("graph_gallery"));
    QVERIFY(scatter_page.facts.graph_gallery.has_value());
    QVERIFY(!scatter_page.plots.empty());

    AnalysisConfiguration hist_config = scatter_config;
    hist_config.graph_gallery.gallery_kind = "histogram";
    auto hist_page =
        datalab::application::GraphService::graph_gallery(table, hist_config);
    QCOMPARE(hist_page.facts.graph_gallery->gallery_kind, std::string("histogram"));
    QVERIFY(!hist_page.plots.empty());
}

void AlgorithmWave15TrackTest::graphGalleryMissingColumnDiagnostic()
{
    const DataTable table = make_numeric_table();
    AnalysisConfiguration config;
    config.chart_type = "graph_gallery";
    config.graph_gallery.gallery_kind = "scatter";
    config.graph_gallery.x_column = 0;
    auto page = datalab::application::GraphService::graph_gallery(table, config);
    QVERIFY(!page.diagnostics.empty());
}

void AlgorithmWave15TrackTest::graphGalleryServiceReturnsPlots()
{
    const DataTable table = make_numeric_table();
    const std::vector<std::string> kinds = {
        "scatter", "bar", "box", "histogram", "dotplot"};
    for (const std::string& kind : kinds) {
        AnalysisConfiguration config;
        config.chart_type = "graph_gallery";
        config.graph_gallery.gallery_kind = kind;
        config.graph_gallery.x_column = 0;
        config.graph_gallery.y_column = 1;
        config.graph_gallery.category_column = 2;
        if (kind == "dotplot") {
            config.graph_gallery.by_column = 2;
            config.graph_gallery.dotplot_layout_mode = "with_groups";
        }
        auto page = datalab::application::GraphService::graph_gallery(table, config);
        QVERIFY2(!page.plots.empty(), kind.c_str());
    }
}

void AlgorithmWave15TrackTest::graphGallerySerializeRoundTrip()
{
    const DataTable table = make_numeric_table();
    AnalysisConfiguration config;
    config.chart_type = "graph_gallery";
    config.graph_gallery.gallery_kind = "histogram";
    config.graph_gallery.y_column = 1;
    auto page = datalab::application::GraphService::graph_gallery(table, config);
    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.graph_gallery.has_value());
}

void AlgorithmWave15TrackTest::wave15InterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"Start", "End", "Event", "CaseID", "X"};
    table.rows = {{"0", "5", "0", "A", "0"}, {"5", "10", "1", "A", "1"}, {"0", "8", "1", "B", "0"}};
    AnalysisConfiguration config;
    config.chart_type = "cox_counting_process";
    config.cox_counting_process.start_column = 0;
    config.cox_counting_process.end_column = 1;
    config.cox_counting_process.event_column = 2;
    config.cox_counting_process.case_id_column = 3;
    config.cox_counting_process.covariate_columns = {4};
    auto page = datalab::application::AnalysisService::cox_counting_process(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(!bullet.empty());
            QVERIFY(bullet.find("见 md") == std::string::npos);
        }
    }
}

QTEST_MAIN(AlgorithmWave15TrackTest)
#include "algorithm_wave15_track_test.moc"
