#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/bootstrap_two_sample.h"
#include "domain/statistics/doe_d_optimal.h"
#include "domain/statistics/orthogonal_regression.h"
#include "domain/statistics/randomization_test.h"
#include "domain/statistics/trend_analysis.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave18TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void doeDOptimalTwoFactorFedorovHandCheck();
    void doeDOptimalServiceAndFacts();
    void doeDOptimalFactsSerializeRoundTrip();
    void orthogonalRegressionToySlopeHandCheck();
    void orthogonalRegressionServiceAndFacts();
    void orthogonalRegressionFactsSerializeRoundTrip();
    void orthogonalRegressionInterpretationNoForbiddenPhrases();
    void linearSlopeHandCheckOnMonotoneSeries();
    void mannKendallSSignOnIncreasingSeries();
    void trendAnalysisFactsSerializeRoundTrip();
    void trendAnalysisServicePathWithSequentialIndex();
    void trendAnalysisInterpretationNoForbiddenPhrases();
    void randomizationTestExactToyPermutationP();
    void randomizationTestServiceAndFacts();
    void randomizationTestSerializeRoundTrip();
    void bootstrapTwoSampleRegressionUnchanged();
};

void AlgorithmWave18TrackTest::doeDOptimalTwoFactorFedorovHandCheck()
{
    // # source: formula_reference — 2^2 candidate, 3 runs => log|det(X'X)| > 0.
    datalab::domain::statistics::DoeDOptimalOptions options;
    for (int index = 0; index < 2; ++index) {
        datalab::domain::statistics::DoeFactor factor;
        factor.name = "F" + std::to_string(index + 1);
        factor.low_level = "-1";
        factor.high_level = "1";
        options.factors.push_back(factor);
    }
    options.low_levels = {-1.0, -1.0};
    options.high_levels = {1.0, 1.0};
    options.run_count = 3;
    options.include_interactions = false;
    options.random_starts = 1;
    options.random_seed = 42;
    options.randomize = false;
    const auto result = datalab::domain::statistics::generate_d_optimal_design(options);
    QCOMPARE(result.factor_count, std::size_t{2});
    QCOMPARE(result.candidate_count, std::size_t{4});
    QCOMPARE(result.run_count, std::size_t{3});
    QCOMPARE(result.model_term_count, std::size_t{3});
    QVERIFY(result.log_det > 0.0);
    QCOMPARE(result.algorithm_id, std::string("doe_d_optimal_fedorov"));
    QCOMPARE(result.runs.size(), std::size_t{3});
    QVERIFY(result.diagnostics.empty());
}

void AlgorithmWave18TrackTest::doeDOptimalServiceAndFacts()
{
    // Marker: DoeDOptimalFacts
    DataTable table;
    AnalysisConfiguration config;
    config.chart_type = "doe_d_optimal";
    config.doe_d_optimal.factor_ids = {"A", "B"};
    config.doe_d_optimal.low_levels = {10.0, 20.0};
    config.doe_d_optimal.high_levels = {30.0, 40.0};
    config.doe_d_optimal.run_count = 3;
    config.doe_d_optimal.random_starts = 5;
    config.doe_d_optimal.random_seed = 7;
    config.doe_d_optimal.randomize = false;
    auto page = datalab::application::AnalysisService::doe_d_optimal(table, config);
    QVERIFY(page.facts.doe_d_optimal.has_value());
    QCOMPARE(page.facts.doe_d_optimal->algorithm_id, std::string("doe_d_optimal_fedorov"));
    QCOMPARE(page.facts.doe_d_optimal->factor_count, std::size_t{2});
    QCOMPARE(page.facts.doe_d_optimal->run_count, std::size_t{3});
    QVERIFY(page.facts.design_generation.has_value());
    QCOMPARE(page.facts.design_generation->design_kind, std::string("d_optimal"));
    QVERIFY(!page.tables.empty());
}

void AlgorithmWave18TrackTest::doeDOptimalFactsSerializeRoundTrip()
{
    DataTable table;
    AnalysisConfiguration config;
    config.chart_type = "doe_d_optimal";
    config.doe_d_optimal.factor_ids = {"A", "B", "C"};
    config.doe_d_optimal.low_levels = {0.0, 0.0, 0.0};
    config.doe_d_optimal.high_levels = {1.0, 1.0, 1.0};
    config.doe_d_optimal.run_count = 5;
    config.doe_d_optimal.random_starts = 3;
    config.doe_d_optimal.random_seed = 19;
    config.doe_d_optimal.randomize = false;
    auto page = datalab::application::AnalysisService::doe_d_optimal(table, config);
    QVERIFY(page.facts.doe_d_optimal.has_value());

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.doe_d_optimal.has_value());
    QCOMPARE(restored.facts.doe_d_optimal->factor_count,
             page.facts.doe_d_optimal->factor_count);
    QCOMPARE(restored.facts.doe_d_optimal->run_count, page.facts.doe_d_optimal->run_count);
    QVERIFY(restored.facts.doe_d_optimal->log_det > 0.0);
}

void AlgorithmWave18TrackTest::orthogonalRegressionToySlopeHandCheck()
{
    // # source: formula_reference — y = 2x on x = {1,2,3} => β̂ = 2.
    const std::vector<double> x = {1.0, 2.0, 3.0};
    const std::vector<double> y = {2.0, 4.0, 6.0};
    datalab::domain::statistics::OrthogonalRegressionOptions options;
    options.fit_intercept = false;
    const auto result = datalab::domain::statistics::fit_orthogonal_regression(x, y, options);
    QCOMPARE(result.n, std::size_t{3});
    QVERIFY(result.slope.has_value());
    QVERIFY(std::abs(*result.slope - 2.0) < 1.0e-9);
    QCOMPARE(result.algorithm_id, std::string("orthogonal_regression_mle_equal_variance"));
    QCOMPARE(result.s_xx, 14.0);
    QCOMPARE(result.s_yy, 56.0);
    QCOMPARE(result.s_xy, 28.0);
}

void AlgorithmWave18TrackTest::orthogonalRegressionServiceAndFacts()
{
    // Marker: OrthogonalRegressionFacts
    DataTable table;
    table.columns = {"X", "Y"};
    table.rows = {{"1", "2"}, {"2", "4"}, {"3", "6"}, {"4", "8"}};
    AnalysisConfiguration config;
    config.chart_type = "orthogonal_regression";
    config.orthogonal_regression.x_column = 0;
    config.orthogonal_regression.y_column = 1;
    config.orthogonal_regression.fit_intercept = true;
    config.orthogonal_regression.confidence_level = 0.95;
    auto page = datalab::application::AnalysisService::orthogonal_regression(table, config);
    QVERIFY(page.facts.orthogonal_regression.has_value());
    QCOMPARE(page.facts.orthogonal_regression->algorithm_id,
             std::string("orthogonal_regression_mle_equal_variance"));
    QVERIFY(page.facts.orthogonal_regression->slope.has_value());
    QVERIFY(std::abs(*page.facts.orthogonal_regression->slope - 2.0) < 1.0e-6);
    QVERIFY(!page.tables.empty());
}

void AlgorithmWave18TrackTest::orthogonalRegressionFactsSerializeRoundTrip()
{
    DataTable table;
    table.columns = {"X", "Y"};
    table.rows = {{"1", "2"}, {"2", "4"}, {"3", "6"}, {"4", "8"}, {"5", "10"}};
    AnalysisConfiguration config;
    config.chart_type = "orthogonal_regression";
    config.orthogonal_regression.x_column = 0;
    config.orthogonal_regression.y_column = 1;
    config.orthogonal_regression.fit_intercept = true;
    auto page = datalab::application::AnalysisService::orthogonal_regression(table, config);
    QVERIFY(page.facts.orthogonal_regression.has_value());

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.orthogonal_regression.has_value());
    QCOMPARE(restored.facts.orthogonal_regression->observation_count,
             page.facts.orthogonal_regression->observation_count);
    QVERIFY(restored.facts.orthogonal_regression->slope.has_value());
    QVERIFY(restored.facts.orthogonal_regression->slope_ci_lower.has_value());
}

void AlgorithmWave18TrackTest::orthogonalRegressionInterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"X", "Y"};
    table.rows = {{"1", "2"}, {"2", "4"}, {"3", "6"}};
    AnalysisConfiguration config;
    config.chart_type = "orthogonal_regression";
    config.orthogonal_regression.x_column = 0;
    config.orthogonal_regression.y_column = 1;
    auto page = datalab::application::AnalysisService::orthogonal_regression(table, config);
    datalab::application::InterpretationService::enrich(page);
    bool found_summary = false;
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            if (bullet.find("orthogonal_regression_summary") != std::string::npos) {
                found_summary = true;
            }
            QVERIFY(bullet.find("已证明") == std::string::npos);
            QVERIFY(bullet.find("工艺判定") == std::string::npos);
            QVERIFY(bullet.find("stepwise") == std::string::npos);
        }
    }
    QVERIFY(found_summary);
}

void AlgorithmWave18TrackTest::randomizationTestExactToyPermutationP()
{
    // # source: formula_reference — {1,2} vs {4,5}: 2 of the 6 labellings are as
    // extreme as the observed one, so the exact P = 2/6 (no Monte Carlo +1 correction).
    const std::vector<double> first = {1.0, 2.0};
    const std::vector<double> second = {4.0, 5.0};
    datalab::domain::statistics::RandomizationTestOptions options;
    options.exact_enumeration = true;
    const auto result = datalab::domain::statistics::randomization_test_two_sample_mean_difference(
        first, second, options);
    QCOMPARE(result.n_first, std::size_t{2});
    QCOMPARE(result.n_second, std::size_t{2});
    QCOMPARE(result.permutations, std::size_t{6});
    QCOMPARE(result.extreme_count, std::size_t{2});
    QVERIFY(result.mean_difference.has_value());
    QVERIFY(std::abs(*result.mean_difference + 3.0) < 1.0e-12);
    QVERIFY(result.p_value.has_value());
    QVERIFY(std::abs(*result.p_value - 2.0 / 6.0) < 1.0e-12);
}

void AlgorithmWave18TrackTest::randomizationTestServiceAndFacts()
{
    // Marker: RandomizationTestFacts
    DataTable table;
    table.columns = {"A", "B"};
    table.rows = {{"1", "4"}, {"2", "5"}};
    AnalysisConfiguration config;
    config.chart_type = "randomization_test";
    config.randomization_test.first_column = 0;
    config.randomization_test.second_column = 1;
    config.randomization_test.exact_enumeration = true;
    auto page = datalab::application::AnalysisService::randomization_test(table, config);
    QVERIFY(page.facts.randomization_test.has_value());
    QCOMPARE(page.facts.randomization_test->algorithm_id,
             std::string("randomization_test_two_sample_mean"));
    QVERIFY(page.facts.randomization_test->p_value.has_value());
    QVERIFY(!page.tables.empty());
}

void AlgorithmWave18TrackTest::randomizationTestSerializeRoundTrip()
{
    DataTable table;
    table.columns = {"A", "B"};
    for (int index = 0; index < 8; ++index) {
        table.rows.push_back({std::to_string(index + 1), std::to_string(index + 10)});
    }
    AnalysisConfiguration config;
    config.chart_type = "randomization_test";
    config.randomization_test.first_column = 0;
    config.randomization_test.second_column = 1;
    config.randomization_test.permutations = 200;
    config.randomization_test.seed = 11;
    auto page = datalab::application::AnalysisService::randomization_test(table, config);
    QVERIFY(page.facts.randomization_test.has_value());

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.randomization_test.has_value());
    QCOMPARE(restored.facts.randomization_test->permutations,
             page.facts.randomization_test->permutations);
    QVERIFY(restored.facts.randomization_test->p_value.has_value());
}

void AlgorithmWave18TrackTest::bootstrapTwoSampleRegressionUnchanged()
{
    const std::vector<double> first = {1.0, 2.0, 3.0, 4.0, 5.0};
    const std::vector<double> second = {2.0, 3.0, 4.0, 5.0, 6.0};
    datalab::domain::statistics::BootstrapTwoSampleOptions options;
    options.replicates = 200;
    options.seed = 7;
    options.method = "percentile";
    const auto result = datalab::domain::statistics::bootstrap_two_sample_mean_difference_ci(
        first, second, options);
    QCOMPARE(result.method, std::string("percentile"));
    QVERIFY(result.ci_lower.has_value());
    QVERIFY(result.ci_upper.has_value());
    QVERIFY(result.mean_difference.has_value());
}

void AlgorithmWave18TrackTest::linearSlopeHandCheckOnMonotoneSeries()
{
    // # source: formula_reference — y = 2t on t = 1..5 => slope = 2, intercept = 0.
    const std::vector<double> values = {2.0, 4.0, 6.0, 8.0, 10.0};
    const auto result = datalab::domain::statistics::analyze_trend({{}, values}, {});
    QCOMPARE(result.n, std::size_t{5});
    QVERIFY(result.slope.has_value());
    QVERIFY(result.intercept.has_value());
    QVERIFY(std::abs(*result.slope - 2.0) < 1.0e-9);
    QVERIFY(std::abs(*result.intercept) < 1.0e-9);
    QCOMPARE(result.algorithm_id, std::string("trend_analysis_linear_ols"));
}

void AlgorithmWave18TrackTest::mannKendallSSignOnIncreasingSeries()
{
    const std::vector<double> values = {1.0, 2.0, 3.0, 4.0, 5.0};
    const auto result = datalab::domain::statistics::analyze_trend(
        {{}, values}, {true, 0.95});
    QVERIFY(result.mann_kendall_s.has_value());
    QCOMPARE(*result.mann_kendall_s, 10.0);
    QVERIFY(result.mann_kendall_p_value.has_value());
    QVERIFY(*result.mann_kendall_p_value < 0.05);
    QCOMPARE(result.algorithm_id, std::string("trend_analysis_linear_ols_mann_kendall"));
}

void AlgorithmWave18TrackTest::trendAnalysisFactsSerializeRoundTrip()
{
    // Marker: TrendAnalysisFacts
    DataTable table;
    table.columns = {"Y"};
    for (int index = 1; index <= 6; ++index) {
        table.rows.push_back({std::to_string(index * 3)});
    }
    AnalysisConfiguration config;
    config.chart_type = "trend_analysis";
    config.trend_analysis.value_column = 0;
    config.trend_analysis.include_mann_kendall = true;
    auto page = datalab::application::AnalysisService::trend_analysis(table, config);
    QVERIFY(page.facts.trend_analysis.has_value());
    QCOMPARE(page.facts.trend_analysis->mann_kendall_requested, true);
    QVERIFY(page.facts.trend_analysis->slope.has_value());

    const QJsonObject json = datalab::infrastructure::output_page_to_json(page);
    const auto restored = datalab::infrastructure::output_page_from_json(json);
    QVERIFY(restored.facts.trend_analysis.has_value());
    QCOMPARE(restored.facts.trend_analysis->mann_kendall_requested, true);
    QVERIFY(restored.facts.trend_analysis->mann_kendall_s.has_value());
    QVERIFY(restored.facts.trend_analysis->slope.has_value());
}

void AlgorithmWave18TrackTest::trendAnalysisServicePathWithSequentialIndex()
{
    DataTable table;
    table.columns = {"Time", "Y"};
    table.rows = {
        {"1", "2"}, {"2", "4"}, {"3", "6"}, {"4", "8"}, {"5", "10"}};
    AnalysisConfiguration config;
    config.chart_type = "trend_analysis";
    config.trend_analysis.time_column = 0;
    config.trend_analysis.value_column = 1;
    auto page = datalab::application::AnalysisService::trend_analysis(table, config);
    QVERIFY(page.facts.trend_analysis.has_value());
    QCOMPARE(page.facts.trend_analysis->used_sequential_time_index, false);
    QVERIFY(!page.tables.empty());
    QVERIFY(!page.plots.empty());
}

void AlgorithmWave18TrackTest::trendAnalysisInterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"Y"};
    for (int index = 1; index <= 5; ++index) {
        table.rows.push_back({std::to_string(index)});
    }
    AnalysisConfiguration config;
    config.chart_type = "trend_analysis";
    config.trend_analysis.value_column = 0;
    auto page = datalab::application::AnalysisService::trend_analysis(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("已证明") == std::string::npos);
            QVERIFY(bullet.find("工艺判定") == std::string::npos);
            QVERIFY(bullet.find("time_series_decomposition") == std::string::npos);
        }
    }
}

QTEST_MAIN(AlgorithmWave18TrackTest)
#include "algorithm_wave18_track_test.moc"
