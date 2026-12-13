#include "application/graph_service.h"
#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/bootstrap_mean.h"
#include "domain/statistics/inference_extensions.h"
#include "domain/statistics/quality_extensions.h"
#include "domain/statistics/normal_distribution.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave16TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void bootstrapMeanBcaFormulaReference();
    void bootstrapMeanSmallNBcaGate();
    void bootstrapMeanFactsSerializeRoundTrip();
    void bootstrapMeanInterpretationNoForbiddenPhrases();
    void fineGrayRegressionBinaryServiceFormulaReference();
    void fineGrayRegressionFactsSerializeRoundTrip();
    void chiSquareMosaicLinkAdjustedResidualFormulaReference();
    void chiSquareMosaicLinkSameColumnsTablesAndMosaic();
    void chiSquareMosaicLinkSerializeRoundTrip();
    void chiSquareMosaicLinkInterpretationNoForbiddenPhrases();
    void anomAttributeBinomialLimitsFormulaReference();
    void anomAttributePoissonSmallLambdaWarning();
    void anomAttributeFactsSerializeRoundTrip();
    void anomAttributeInterpretationNoForbiddenPhrases();
};

void AlgorithmWave16TrackTest::bootstrapMeanBcaFormulaReference()
{
    // # source: formula_reference — BCa toy; fixed seed for reproducibility.
    const std::vector<double> sample = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0};
    datalab::domain::statistics::BootstrapMeanOptions options;
    options.method = "bca";
    options.replicates = 120;
    options.seed = 42;
    options.confidence_level = 0.95;
    const auto result = datalab::domain::statistics::bootstrap_mean_ci(sample, options);
    QCOMPARE(result.method, std::string("bca"));
    QVERIFY(result.bca_z0.has_value());
    QVERIFY(result.bca_a.has_value());
    QVERIFY(result.ci_lower.has_value());
    QVERIFY(result.ci_upper.has_value());
}

void AlgorithmWave16TrackTest::bootstrapMeanSmallNBcaGate()
{
    const std::vector<double> sample = {1.0, 2.0, 3.0, 4.0};
    datalab::domain::statistics::BootstrapMeanOptions options;
    options.method = "bca";
    options.replicates = 200;
    const auto result = datalab::domain::statistics::bootstrap_mean_ci(sample, options);
    QVERIFY(!result.diagnostics.empty());
    bool saw_error = false;
    for (const auto& message : result.diagnostics) {
        if (message.code == "bootstrap_invalid") {
            saw_error = true;
        }
    }
    QVERIFY(saw_error);
}

void AlgorithmWave16TrackTest::bootstrapMeanFactsSerializeRoundTrip()
{
    // Marker: BootstrapMeanFacts
    DataTable table;
    table.columns = {"X"};
    for (int i = 0; i < 10; ++i) {
        table.rows.push_back({std::to_string(i + 1)});
    }
    AnalysisConfiguration config;
    config.chart_type = "bootstrap_mean";
    config.bootstrap_mean.series_column = 0;
    config.bootstrap_mean.replicates = 100;
    config.bootstrap_mean.seed = 7;
    config.bootstrap_mean.method = "bca";
    auto page = datalab::application::AnalysisService::bootstrap_mean(table, config);
    QVERIFY(page.facts.bootstrap_mean.has_value());
    QCOMPARE(page.facts.bootstrap_mean->method, std::string("bca"));
    QVERIFY(page.facts.bootstrap_mean->bca_z0.has_value());
    const QJsonObject json = datalab::infrastructure::output_page_to_json(page);
    const auto restored = datalab::infrastructure::output_page_from_json(json);
    QVERIFY(restored.facts.bootstrap_mean.has_value());
    QCOMPARE(restored.facts.bootstrap_mean->method, std::string("bca"));
    QVERIFY(restored.facts.bootstrap_mean->bca_z0.has_value());
}

void AlgorithmWave16TrackTest::bootstrapMeanInterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"X"};
    for (int i = 0; i < 10; ++i) {
        table.rows.push_back({std::to_string(i + 1)});
    }
    AnalysisConfiguration config;
    config.bootstrap_mean.series_column = 0;
    config.bootstrap_mean.replicates = 100;
    config.bootstrap_mean.method = "bca";
    auto page = datalab::application::AnalysisService::bootstrap_mean(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("已证明") == std::string::npos);
            QVERIFY(bullet.find("工艺判定") == std::string::npos);
        }
    }
}

DataTable fine_gray_binary_table()
{
    DataTable table;
    table.columns = {"t", "event", "mode", "grp"};
    table.rows = {
        {"10", "1", "wear", "A"}, {"11", "1", "wear", "A"}, {"12", "1", "wear", "A"},
        {"13", "1", "wear", "A"}, {"14", "1", "wear", "A"}, {"15", "1", "wear", "A"},
        {"20", "1", "crack", "A"}, {"21", "1", "crack", "A"},
        {"40", "0", "", "A"}, {"41", "0", "", "A"},
        {"30", "1", "wear", "B"}, {"31", "1", "wear", "B"}, {"32", "1", "wear", "B"},
        {"16", "1", "crack", "B"}, {"17", "1", "crack", "B"}, {"18", "1", "crack", "B"},
        {"45", "0", "", "B"}, {"46", "0", "", "B"}, {"47", "0", "", "B"},
    };
    return table;
}

void AlgorithmWave16TrackTest::fineGrayRegressionBinaryServiceFormulaReference()
{
    // # source: formula_reference — binary IPCW via fine_gray_regression command.
    const auto table = fine_gray_binary_table();
    AnalysisConfiguration config;
    config.chart_type = "fine_gray_regression";
    config.fine_gray_regression.time_column = 0;
    config.fine_gray_regression.event_column = 1;
    config.fine_gray_regression.failure_mode_column = 2;
    config.fine_gray_regression.group_column = 3;
    config.fine_gray_regression.target_failure_mode = "wear";
    config.fine_gray_regression.covariate_mode = "binary";
    auto page = datalab::application::AnalysisService::fine_gray_regression(table, config);
    QCOMPARE(page.analysis_command_id, std::string("fine_gray_regression"));
    QVERIFY(page.facts.fine_gray_regression.has_value());
    QCOMPARE(page.facts.fine_gray_regression->algorithm_id,
             std::string("fine_gray_binary_ipcw"));
    QCOMPARE(page.facts.fine_gray_regression->evidence_type,
             std::string("formula_reference"));
    QVERIFY(page.facts.fine_gray_regression->converged);
    QVERIFY(page.facts.fine_gray_regression->beta.has_value());
}

void AlgorithmWave16TrackTest::fineGrayRegressionFactsSerializeRoundTrip()
{
    // Marker: FineGrayRegressionFacts
    const auto table = fine_gray_binary_table();
    AnalysisConfiguration config;
    config.fine_gray_regression.time_column = 0;
    config.fine_gray_regression.event_column = 1;
    config.fine_gray_regression.failure_mode_column = 2;
    config.fine_gray_regression.group_column = 3;
    config.fine_gray_regression.target_failure_mode = "wear";
    config.fine_gray_regression.covariate_mode = "binary";
    auto page = datalab::application::AnalysisService::fine_gray_regression(table, config);
    QVERIFY(page.facts.fine_gray_regression.has_value());
    const QJsonObject json = datalab::infrastructure::output_page_to_json(page);
    const auto restored = datalab::infrastructure::output_page_from_json(json);
    const auto& saved = restored.configuration.fine_gray_regression;
    QCOMPARE(saved.target_failure_mode, std::string("wear"));
    QCOMPARE(saved.covariate_mode, std::string("binary"));
    QCOMPARE(saved.group_column, config.fine_gray_regression.group_column);
    const auto replay = datalab::application::AnalysisService::fine_gray_regression(
        table, restored.configuration);
    QVERIFY(replay.facts.fine_gray_regression.has_value());
    QVERIFY(replay.facts.fine_gray_regression->beta.has_value());
    QCOMPARE(replay.facts.fine_gray_regression->beta, page.facts.fine_gray_regression->beta);
    QVERIFY(restored.facts.fine_gray_regression.has_value());
    QCOMPARE(restored.facts.fine_gray_regression->algorithm_id,
             page.facts.fine_gray_regression->algorithm_id);
    QCOMPARE(restored.facts.fine_gray_regression->target_failure_mode,
             std::string("wear"));
}

DataTable category_pair_table()
{
    DataTable table;
    table.columns = {"Row", "Col"};
    const std::vector<std::pair<std::string, std::string>> pairs = {
        {"A", "X"}, {"A", "X"}, {"A", "Y"},
        {"B", "X"}, {"B", "Y"}, {"B", "Y"}, {"B", "Y"},
        {"C", "X"}, {"C", "X"}, {"C", "Y"},
    };
    for (const auto& [row, col] : pairs) {
        table.rows.push_back({row, col});
    }
    return table;
}

AnalysisConfiguration link_configuration()
{
    AnalysisConfiguration config;
    config.chart_type = "chi_square_mosaic_link";
    config.chi_square_mosaic_link.row_category_column = 0;
    config.chi_square_mosaic_link.column_category_column = 1;
    config.chi_square_mosaic_link.table_mode = "association";
    config.chi_square_mosaic_link.include_percent_tables = true;
    config.chi_square_mosaic_link.include_cell_statistics = true;
    config.chi_square_mosaic_link.include_adjusted_residual_heatmap = true;
    config.chi_square_mosaic_link.include_mosaic_plot = true;
    config.chi_square_mosaic_link.mosaic_measure_mode = "count";
    return config;
}

void AlgorithmWave16TrackTest::chiSquareMosaicLinkAdjustedResidualFormulaReference()
{
    // # source: formula_reference — 2×2 toy adjusted residual hand-check.
    const std::vector<std::vector<double>> observed = {{10.0, 20.0}, {30.0, 40.0}};
    const std::vector<std::string> row_labels = {"R1", "R2"};
    const std::vector<std::string> column_labels = {"C1", "C2"};
    const auto result = datalab::domain::statistics::chi_square_association(
        observed, row_labels, column_labels);
    QCOMPARE(result.cells.size(), std::size_t{4});
    QVERIFY(std::isfinite(result.cells.front().adjusted_residual));

    const double total = 100.0;
    const double row_total = 30.0;
    const double col_total = 40.0;
    const double expected = row_total * col_total / total;
    const double raw = 10.0 - expected;
    const double row_fraction = row_total / total;
    const double col_fraction = col_total / total;
    const double denominator = std::sqrt(expected * (1.0 - row_fraction) * (1.0 - col_fraction));
    const double expected_adj = denominator > 0.0 ? raw / denominator : 0.0;
    QCOMPARE(result.cells.front().adjusted_residual, expected_adj);
}

void AlgorithmWave16TrackTest::chiSquareMosaicLinkSameColumnsTablesAndMosaic()
{
    const auto table = category_pair_table();
    auto config = link_configuration();
    auto page = datalab::application::GraphService::chi_square_mosaic_link(table, config);
    QCOMPARE(page.analysis_command_id, std::string("chi_square_mosaic_link"));
    QVERIFY(page.facts.chi_square_mosaic_link.has_value());
    QVERIFY(page.facts.chi_square.has_value());
    QVERIFY(page.facts.chi_square_mosaic_link->chi_square_available);
    QVERIFY(page.facts.chi_square_mosaic_link->mosaic_available);
    QVERIFY(page.facts.chi_square_mosaic_link->table_count >= 3);
    QVERIFY(page.facts.chi_square_mosaic_link->plot_count >= 2);
    QCOMPARE(page.facts.chi_square_mosaic_link->category_column_count, std::size_t{2});

    bool has_counts = false;
    bool has_mosaic = false;
    bool has_adj = false;
    for (const auto& block : page.tables) {
        if (block.title == "观察频数") {
            has_counts = true;
        }
    }
    for (const auto& plot : page.plots) {
        if (plot.title == "马赛克图") {
            has_mosaic = true;
        }
        if (plot.title == "调整残差热图") {
            has_adj = true;
        }
    }
    QVERIFY(has_counts);
    QVERIFY(has_mosaic);
    QVERIFY(has_adj);
}

void AlgorithmWave16TrackTest::chiSquareMosaicLinkSerializeRoundTrip()
{
    // Marker: ChiSquareMosaicLinkFacts
    const auto table = category_pair_table();
    auto page = datalab::application::GraphService::chi_square_mosaic_link(
        table, link_configuration());
    const QJsonObject json = datalab::infrastructure::output_page_to_json(page);
    const auto restored = datalab::infrastructure::output_page_from_json(json);
    QVERIFY(restored.facts.chi_square_mosaic_link.has_value());
    QCOMPARE(restored.facts.chi_square_mosaic_link->algorithm_id,
             std::string("chi_square_mosaic_link"));
    QCOMPARE(restored.facts.chi_square_mosaic_link->delegated_chi_command,
             std::string("chi_square"));
    QCOMPARE(restored.facts.chi_square_mosaic_link->delegated_mosaic_command,
             std::string("mosaic_plot"));
    QVERIFY(restored.facts.chi_square_mosaic_link->chi_square_available);
}

void AlgorithmWave16TrackTest::chiSquareMosaicLinkInterpretationNoForbiddenPhrases()
{
    auto page = datalab::application::GraphService::chi_square_mosaic_link(
        category_pair_table(), link_configuration());
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("过程已失控") == std::string::npos);
            QVERIFY(bullet.find("批次合格") == std::string::npos);
            QVERIFY(bullet.find("显著性合格") == std::string::npos);
        }
    }
}

void AlgorithmWave16TrackTest::anomAttributeBinomialLimitsFormulaReference()
{
    // # source: formula_reference — 3-group binomial LDL/UDL hand-check.
    const auto result = datalab::domain::statistics::anom_attribute_binomial(
        {0.05, 0.08, 0.20},
        {100, 100, 100},
        {"A", "B", "C"},
        0.05);
    QCOMPARE(result.groups.size(), std::size_t{3});
    const double p_bar = 0.11;
    const double s = std::sqrt(p_bar * (1.0 - p_bar) / 100.0);
    const double k = 3.0;
    const double z = datalab::domain::statistics::standard_normal_quantile(1.0 - 0.05 / (2.0 * k));
    const double half = z * s * std::sqrt((k - 1.0) / k);
    QVERIFY(std::abs(result.center - p_bar) < 1.0e-10);
    QVERIFY(std::abs(result.udl - (p_bar + half)) < 1.0e-10);
    QVERIFY(std::abs(result.ldl - (p_bar - half)) < 1.0e-10);
    for (const auto& group : result.groups) {
        const bool expected_outside = group.value > result.udl || group.value < result.ldl;
        QCOMPARE(group.outside_limits, expected_outside);
    }
    QVERIFY(result.groups.back().outside_limits);
    QVERIFY(result.groups.back().value > result.udl);

    DataTable table;
    table.columns = {"Defects", "Group"};
    table.rows = {{"5", "A"}, {"8", "B"}, {"20", "C"}};
    AnalysisConfiguration config;
    config.anom_attribute.distribution = "binomial";
    config.anom_attribute.response_column = 0;
    config.anom_attribute.factor_column = 1;
    config.anom_attribute.inspected_constant = 100;
    config.anom_attribute.alpha = 0.05;
    auto page = datalab::application::AnalysisService::anom_attribute(table, config);
    QVERIFY(page.facts.anom_attribute.has_value());
    QCOMPARE(page.facts.anom_attribute->distribution, std::string("binomial"));
    QVERIFY(page.facts.anom_attribute->outside_count >= 1);
}

void AlgorithmWave16TrackTest::anomAttributePoissonSmallLambdaWarning()
{
    const auto result = datalab::domain::statistics::anom_attribute_poisson(
        {1.0, 2.0, 1.0}, {"A", "B", "C"}, 0.05);
    bool warned = false;
    for (const auto& message : result.diagnostics) {
        if (message.code == "anom_attribute_poisson_small_lambda") {
            warned = true;
        }
    }
    QVERIFY(warned);
}

void AlgorithmWave16TrackTest::anomAttributeFactsSerializeRoundTrip()
{
    // Marker: AnomAttributeFacts
    DataTable table;
    table.columns = {"Count", "Group"};
    table.rows = {{"6", "A"}, {"7", "B"}, {"8", "C"}};
    AnalysisConfiguration config;
    config.anom_attribute.distribution = "poisson";
    config.anom_attribute.response_column = 0;
    config.anom_attribute.factor_column = 1;
    config.anom_attribute.alpha = 0.05;
    auto page = datalab::application::AnalysisService::anom_attribute(table, config);
    const QJsonObject json = datalab::infrastructure::output_page_to_json(page);
    const auto restored = datalab::infrastructure::output_page_from_json(json);
    QVERIFY(restored.facts.anom_attribute.has_value());
    QCOMPARE(restored.facts.anom_attribute->distribution,
             page.facts.anom_attribute->distribution);
    QCOMPARE(restored.facts.anom_attribute->group_count,
             page.facts.anom_attribute->group_count);
}

void AlgorithmWave16TrackTest::anomAttributeInterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"Defects", "Group"};
    table.rows = {{"5", "A"}, {"8", "B"}, {"20", "C"}};
    AnalysisConfiguration config;
    config.anom_attribute.distribution = "binomial";
    config.anom_attribute.response_column = 0;
    config.anom_attribute.factor_column = 1;
    config.anom_attribute.inspected_constant = 100;
    auto page = datalab::application::AnalysisService::anom_attribute(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("已证明同均值") == std::string::npos);
            QVERIFY(bullet.find("必须删除") == std::string::npos);
        }
    }
}

QTEST_MAIN(AlgorithmWave16TrackTest)
#include "algorithm_wave16_track_test.moc"
