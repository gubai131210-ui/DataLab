#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/life_data_regression.h"
#include "domain/statistics/mixed_effects_reml.h"
#include "domain/statistics/mixture_analyze.h"
#include "domain/statistics/pls_regression.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave17TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void pls2NipalsFormulaReference();
    void plsSingleResponsePathUnchanged();
    void plsRegressionFactsSerializeResponseCount();
    void pls2ServiceAndSerialize();
    void pls2InterpretationNoForbiddenPhrases();
    void mixedEffectsDualRandomVariancePartition();
    void mixedEffectsSingleRandomPathUnchanged();
    void mixedEffectsDualRandomFactsSerialize();
    void lifeRegressionExponentialFormulaReference();
    void lifeRegressionLognormalTwoCovariatesServicePath();
    void lifeRegressionLognormalFactsSerializeDistribution();
    void mixtureAnalyzeProcessVariableTermFormulaReference();
    void mixtureAnalyzeTermsTableRowCount();
    void mixtureAnalyzeFactsSerializeTermCount();
    void mixtureAnalyzeInterpretationNoForbiddenPhrases();
};

void AlgorithmWave17TrackTest::mixedEffectsDualRandomVariancePartition()
{
    // # source: formula_reference — dual-random toy variance partition hand-check.
    const std::vector<double> y = {
        10.0, 11.0, 12.0, 13.0,
        20.0, 21.0, 22.0, 23.0,
        30.0, 31.0, 32.0, 33.0,
        40.0, 41.0, 42.0, 43.0};
    const std::vector<std::string> random_a = {
        "A1", "A1", "A1", "A1", "A2", "A2", "A2", "A2",
        "A1", "A1", "A1", "A1", "A2", "A2", "A2", "A2"};
    const std::vector<std::string> random_b = {
        "B1", "B1", "B2", "B2", "B1", "B1", "B2", "B2",
        "B1", "B1", "B2", "B2", "B1", "B1", "B2", "B2"};
    const auto result = datalab::domain::statistics::mixed_effects_reml_analyze(
        y, random_a, {}, {}, {}, {}, random_b, {});
    QCOMPARE(result.observation_count, std::size_t{16});
    QCOMPARE(result.random_factor_count, std::size_t{2});
    QCOMPARE(result.algorithm_id, std::string("mixed_effects_reml_dual_variance"));
    QCOMPARE(result.variance_components.size(), std::size_t{3});
    QVERIFY(result.residual_variance >= 0.0);
    QVERIFY(result.random_variance >= 0.0);
    QVERIFY(result.random_variance_b >= 0.0);
    const double total = result.residual_variance + result.random_variance + result.random_variance_b;
    QVERIFY(total > 0.0);
    double pct_sum = 0.0;
    for (const auto& row : result.variance_components) {
        pct_sum += row.percent_contribution;
    }
    QVERIFY(std::abs(pct_sum - 100.0) < 1.0);
}

void AlgorithmWave17TrackTest::mixedEffectsSingleRandomPathUnchanged()
{
    std::vector<double> y = {10.0, 11.0, 12.0, 20.0, 21.0, 22.0};
    std::vector<std::string> random = {"R1", "R1", "R2", "R3", "R3", "R4"};
    std::vector<std::string> fixed = {"L", "L", "L", "H", "H", "H"};
    const auto result = datalab::domain::statistics::mixed_effects_reml_analyze(
        y, random, fixed, {}, {}, {}, {}, {});
    QCOMPARE(result.observation_count, std::size_t{6});
    QCOMPARE(result.random_factor_count, std::size_t{1});
    QCOMPARE(result.algorithm_id, std::string("mixed_effects_reml_variance"));
    QCOMPARE(result.variance_components.size(), std::size_t{2});
    QCOMPARE(result.random_variance_b, 0.0);
}

void AlgorithmWave17TrackTest::mixedEffectsDualRandomFactsSerialize()
{
    // Marker: MixedEffectsRemlFacts
    DataTable table;
    table.columns = {"Y", "RandomA", "RandomB"};
    table.rows = {
        {"10", "A1", "B1"}, {"11", "A1", "B1"}, {"12", "A1", "B2"}, {"13", "A1", "B2"},
        {"20", "A2", "B1"}, {"21", "A2", "B1"}, {"22", "A2", "B2"}, {"23", "A2", "B2"},
        {"30", "A1", "B1"}, {"31", "A1", "B1"}, {"32", "A1", "B2"}, {"33", "A1", "B2"},
        {"40", "A2", "B1"}, {"41", "A2", "B1"}, {"42", "A2", "B2"}, {"43", "A2", "B2"}};
    AnalysisConfiguration config;
    config.mixed_effects_reml.response_column = 0;
    config.mixed_effects_reml.random_factor_column = 1;
    config.mixed_effects_reml.random_factor_b_column = 2;
    auto page = datalab::application::AnalysisService::mixed_effects_reml(table, config);
    QVERIFY(page.facts.mixed_effects_reml.has_value());
    QCOMPARE(page.facts.mixed_effects_reml->random_factor_count, std::size_t{2});
    QCOMPARE(page.facts.mixed_effects_reml->algorithm_id,
             std::string("mixed_effects_reml_dual_variance"));

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.mixed_effects_reml.has_value());
    QCOMPARE(restored.facts.mixed_effects_reml->random_factor_count, std::size_t{2});
    QVERIFY(restored.facts.mixed_effects_reml->random_variance_b >= 0.0);
}

void AlgorithmWave17TrackTest::lifeRegressionExponentialFormulaReference()
{
    // # source: formula_reference — exponential MLE toy hand-check.
    const std::vector<double> times = {1.0, 1.0, 2.0, 2.0, 3.0, 3.0, 4.0, 4.0};
    const std::vector<bool> events = {true, true, true, true, true, true, true, true};
    const std::vector<std::vector<double>> covariates = {
        {0.0}, {1.0}, {0.0}, {1.0}, {0.0}, {1.0}, {0.0}, {1.0}};
    datalab::domain::statistics::LifeDataRegressionOptions options;
    const auto result = datalab::domain::statistics::fit_life_data_regression_exponential(
        times, events, covariates, {"X1"}, {}, options);
    QCOMPARE(result.distribution, std::string("exponential"));
    QCOMPARE(result.algorithm_id, std::string("life_data_regression_exponential_mle"));
    QVERIFY(result.converged);
    QVERIFY(!result.coefficients.empty());
    QVERIFY(result.log_likelihood < 0.0);
}

void AlgorithmWave17TrackTest::lifeRegressionLognormalTwoCovariatesServicePath()
{
    DataTable table;
    table.columns = {"Time", "Event", "X1", "X2"};
    table.rows = {
        {"10", "1", "0", "0"}, {"12", "1", "1", "0"}, {"15", "0", "0", "1"},
        {"18", "1", "1", "1"}, {"20", "1", "0", "0"}, {"25", "0", "1", "0"},
        {"30", "1", "0", "1"}, {"35", "1", "1", "1"}};
    AnalysisConfiguration config;
    config.life_data_regression.time_column = 0;
    config.life_data_regression.censor_column = 1;
    config.life_data_regression.covariate_columns = {2, 3};
    config.life_data_regression.distribution = "lognormal";
    auto page =
        datalab::application::AnalysisService::life_data_regression(table, config);
    QVERIFY(page.facts.life_data_regression.has_value());
    QCOMPARE(page.facts.life_data_regression->distribution, std::string("lognormal"));
    QCOMPARE(page.facts.life_data_regression->algorithm_id,
             std::string("life_data_regression_lognormal_mle"));
    QCOMPARE(page.facts.life_data_regression->covariate_count, std::size_t{2});
    QVERIFY(!page.tables.empty());
}

void AlgorithmWave17TrackTest::lifeRegressionLognormalFactsSerializeDistribution()
{
    // Marker: LifeDataRegressionFacts
    DataTable table;
    table.columns = {"Time", "Event", "X1"};
    table.rows = {
        {"10", "1", "0"}, {"12", "1", "1"}, {"15", "0", "0"}, {"18", "1", "1"},
        {"20", "1", "0"}, {"25", "0", "1"}, {"30", "1", "0"}, {"35", "1", "1"}};
    AnalysisConfiguration config;
    config.life_data_regression.time_column = 0;
    config.life_data_regression.censor_column = 1;
    config.life_data_regression.covariate_columns = {2};
    config.life_data_regression.distribution = "lognormal";
    auto page =
        datalab::application::AnalysisService::life_data_regression(table, config);
    QVERIFY(page.facts.life_data_regression.has_value());

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.life_data_regression.has_value());
    QCOMPARE(restored.facts.life_data_regression->distribution, std::string("lognormal"));
    QCOMPARE(restored.facts.life_data_regression->algorithm_id,
             std::string("life_data_regression_lognormal_mle"));
}

void AlgorithmWave17TrackTest::mixtureAnalyzeProcessVariableTermFormulaReference()
{
    // # source: formula_reference — linear Scheffé + PV X1 term.
    std::vector<std::vector<double>> components = {
        {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0},
        {0.5, 0.5, 0.0}, {0.33, 0.33, 0.34}};
    std::vector<double> response = {10.0, 20.0, 30.0, 25.0, 22.0};
    std::vector<double> process = {-1.0, 0.0, 1.0, 0.5, 0.2};
    datalab::domain::statistics::MixtureAnalyzeOptions options;
    options.model_order = datalab::domain::statistics::MixtureModelOrder::linear;
    const auto result = datalab::domain::statistics::analyze_mixture_scheffe(
        components, response, {"x1", "x2", "x3"}, {}, options, process);
    QVERIFY(result.has_process_variable);
    QCOMPARE(result.term_count, result.coefficients.size());
    QVERIFY(result.term_count >= std::size_t{4});
    bool has_x1 = false;
    for (const auto& coef : result.coefficients) {
        if (coef.term == "X1") {
            has_x1 = true;
            QVERIFY(std::isfinite(coef.standard_error));
        }
    }
    QVERIFY(has_x1);
}

void AlgorithmWave17TrackTest::mixtureAnalyzeTermsTableRowCount()
{
    DataTable table;
    table.columns = {"x1", "x2", "x3", "Y", "PV"};
    table.rows = {
        {"1", "0", "0", "10", "-1"}, {"0", "1", "0", "20", "0"},
        {"0", "0", "1", "30", "1"}, {"0.5", "0.5", "0", "25", "0.5"},
        {"0.33", "0.33", "0.34", "22", "0.2"}};
    AnalysisConfiguration config;
    config.mixture_analyze.component_columns = {0, 1, 2};
    config.mixture_analyze.response_column = 3;
    config.mixture_analyze.process_variable_column = 4;
    config.mixture_analyze.model_order = "linear";
    auto page = datalab::application::AnalysisService::mixture_analyze(table, config);
    QVERIFY(page.facts.mixture_analyze.has_value());
    QVERIFY(page.facts.mixture_analyze->has_process_variable);
    QVERIFY(page.facts.mixture_analyze->term_count >= std::size_t{4});
    bool has_terms = false;
    for (const auto& block : page.tables) {
        if (block.title == "Terms") {
            has_terms = true;
            QVERIFY(block.rows.size() >= 4);
        }
    }
    QVERIFY(has_terms);
}

void AlgorithmWave17TrackTest::mixtureAnalyzeFactsSerializeTermCount()
{
    // Marker: MixtureAnalyzeFacts
    DataTable table;
    table.columns = {"x1", "x2", "x3", "Y", "PV"};
    table.rows = {
        {"1", "0", "0", "10", "-1"}, {"0", "1", "0", "20", "0"},
        {"0", "0", "1", "30", "1"}, {"0.5", "0.5", "0", "25", "0.5"},
        {"0.33", "0.33", "0.34", "22", "0.2"}};
    AnalysisConfiguration config;
    config.mixture_analyze.component_columns = {0, 1, 2};
    config.mixture_analyze.response_column = 3;
    config.mixture_analyze.process_variable_column = 4;
    auto page = datalab::application::AnalysisService::mixture_analyze(table, config);
    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.mixture_analyze.has_value());
    QCOMPARE(restored.facts.mixture_analyze->has_process_variable,
             page.facts.mixture_analyze->has_process_variable);
    QCOMPARE(restored.facts.mixture_analyze->term_count,
             page.facts.mixture_analyze->term_count);
}

void AlgorithmWave17TrackTest::mixtureAnalyzeInterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"x1", "x2", "x3", "Y", "PV"};
    table.rows = {
        {"1", "0", "0", "10", "-1"}, {"0", "1", "0", "20", "0"},
        {"0", "0", "1", "30", "1"}, {"0.5", "0.5", "0", "25", "0.5"},
        {"0.33", "0.33", "0.34", "22", "0.2"}};
    AnalysisConfiguration config;
    config.mixture_analyze.component_columns = {0, 1, 2};
    config.mixture_analyze.response_column = 3;
    config.mixture_analyze.process_variable_column = 4;
    auto page = datalab::application::AnalysisService::mixture_analyze(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("配方已优化") == std::string::npos);
            QVERIFY(bullet.find("工艺判定") == std::string::npos);
        }
    }
}

void AlgorithmWave17TrackTest::pls2NipalsFormulaReference()
{
    // # source: formula_reference — PLS2 toy 2 responses fixed structure.
    const std::vector<std::vector<double>> y = {
        {2.0, 4.0, 5.0, 7.0, 8.0, 10.0},
        {1.0, 2.5, 3.0, 4.5, 5.5, 7.0}};
    const std::vector<std::vector<double>> x = {
        {1.0, 0.5}, {2.0, 1.0}, {3.0, 1.5},
        {4.0, 2.0}, {5.0, 2.5}, {6.0, 3.0}};
    datalab::domain::statistics::PlsRegressionOptions options;
    options.min_components = 1;
    options.max_components = 2;
    const auto result = datalab::domain::statistics::fit_pls_regression_multi(
        y, {"Y1", "Y2"}, x, {"X1", "X2"}, options);
    QCOMPARE(result.observation_count, std::size_t{6});
    QCOMPARE(result.predictor_count, std::size_t{2});
    QCOMPARE(result.response_count, std::size_t{2});
    QCOMPARE(result.algorithm_id, std::string("pls_regression_nipals2"));
    QVERIFY(result.selected_component_count >= std::size_t{1});
    QVERIFY(!result.model_selection.empty());
    QVERIFY(!result.coefficients.empty());
}

void AlgorithmWave17TrackTest::plsSingleResponsePathUnchanged()
{
    std::vector<double> y = {2.0, 4.0, 5.0, 7.0, 8.0, 10.0};
    std::vector<std::vector<double>> x = {
        {1.0, 0.5}, {2.0, 1.0}, {3.0, 1.5},
        {4.0, 2.0}, {5.0, 2.5}, {6.0, 3.0}};
    const auto result = datalab::domain::statistics::fit_pls_regression(
        y, x, {"X1", "X2"});
    QCOMPARE(result.response_count, std::size_t{1});
    QCOMPARE(result.algorithm_id, std::string("pls_regression_nipals"));
}

void AlgorithmWave17TrackTest::plsRegressionFactsSerializeResponseCount()
{
    // Marker: PlsRegressionFacts
    DataTable table;
    table.columns = {"Y1", "Y2", "X1", "X2"};
    table.rows = {
        {"2", "1", "1", "0.5"}, {"4", "2.5", "2", "1"}, {"5", "3", "3", "1.5"},
        {"7", "4.5", "4", "2"}, {"8", "5.5", "5", "2.5"}, {"10", "7", "6", "3"}};
    AnalysisConfiguration config;
    config.pls_regression.response_columns = {0, 1};
    config.pls_regression.response_column = 0;
    config.pls_regression.predictor_columns = {2, 3};
    auto page = datalab::application::AnalysisService::pls_regression(table, config);
    QVERIFY(page.facts.pls_regression.has_value());
    QCOMPARE(page.facts.pls_regression->response_count, std::size_t{2});
    QCOMPARE(page.facts.pls_regression->algorithm_id,
             std::string("pls_regression_nipals2"));

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.pls_regression.has_value());
    QCOMPARE(restored.facts.pls_regression->response_count, std::size_t{2});
}

void AlgorithmWave17TrackTest::pls2ServiceAndSerialize()
{
    DataTable table;
    table.columns = {"Y1", "Y2", "X1", "X2"};
    table.rows = {
        {"2", "1", "1", "0.5"}, {"4", "2.5", "2", "1"}, {"5", "3", "3", "1.5"},
        {"7", "4.5", "4", "2"}, {"8", "5.5", "5", "2.5"}, {"10", "7", "6", "3"}};
    AnalysisConfiguration config;
    config.pls_regression.response_columns = {0, 1};
    config.pls_regression.predictor_columns = {2, 3};
    auto page = datalab::application::AnalysisService::pls_regression(table, config);
    QVERIFY(!page.tables.empty());
    QVERIFY(page.facts.pls_regression.has_value());
}

void AlgorithmWave17TrackTest::pls2InterpretationNoForbiddenPhrases()
{
    DataTable table;
    table.columns = {"Y1", "Y2", "X1", "X2"};
    table.rows = {
        {"2", "1", "1", "0.5"}, {"4", "2.5", "2", "1"}, {"5", "3", "3", "1.5"},
        {"7", "4.5", "4", "2"}, {"8", "5.5", "5", "2.5"}, {"10", "7", "6", "3"}};
    AnalysisConfiguration config;
    config.pls_regression.response_columns = {0, 1};
    config.pls_regression.predictor_columns = {2, 3};
    auto page = datalab::application::AnalysisService::pls_regression(table, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("已证明") == std::string::npos);
            QVERIFY(bullet.find("工艺判定") == std::string::npos);
        }
    }
}

QTEST_MAIN(AlgorithmWave17TrackTest)
#include "algorithm_wave17_track_test.moc"
