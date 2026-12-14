#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/distribution_calculator.h"
#include "domain/statistics/random_forest.h"
#include "domain/statistics/taguchi_orthogonal.h"
#include "domain/statistics/weibayes.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <random>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave5TrackTest final : public QObject {
    Q_OBJECT

private slots:
    void cartKeepsTinySignalsAndAdjacentSplits()
    {
        using namespace datalab::domain::statistics;
        const double lo = std::nextafter(1.0, 2.0);
        const double hi = std::nextafter(lo, 2.0);
        const std::vector<std::vector<double>> x{{lo}, {lo}, {hi}, {hi}};
        const auto tree = fit_cart_tree(x, {1e-10, 1e-10, 2e-10, 2e-10}, {}, {"X"},
                                        {CartTask::regression, 1, 2});
        QCOMPARE(tree.leaf_count, std::size_t{2});
        QVERIFY(tree.nodes.front().split_threshold);
        QVERIFY(*tree.nodes.front().split_threshold >= lo && *tree.nodes.front().split_threshold < hi);
        QCOMPARE(tree.train_metric, 0.0);

        DataTable table;
        table.columns = {"X", "Y"};
        table.rows = {{" 1.0000000000000002 ", "1e-10 "}, {"1.0000000000000002", "1e-10"},
                      {"1.0000000000000004", "2e-10"}, {"1.0000000000000004", "2e-10"}};
        AnalysisConfiguration config;
        config.cart_tree.task = "regression";
        config.cart_tree.response_column = 1;
        config.cart_tree.predictor_columns = {0};
        config.cart_tree.min_leaf = 2;
        const auto page = datalab::application::AnalysisService::cart_tree(table, config);
        QVERIFY(!page.tables.empty());
        const auto& nodes = page.tables.front().rows;
        QCOMPARE(nodes.size(), std::size_t{3});
        QVERIFY(nodes.front().size() >= 9 && nodes[1].size() >= 7 && nodes[2].size() >= 7);
        const double reported = std::stod(nodes[0][8]);
        QVERIFY(reported >= lo && reported < hi);
        QCOMPARE(std::stod(nodes[1][6]), 1e-10);
        QCOMPARE(std::stod(nodes[2][6]), 2e-10);

        const auto invalid = fit_cart_tree(x, {0, 0, 1, 1}, {"A", "B"}, {"X"},
                                           {CartTask::classification, 2, 0});
        QVERIFY(invalid.nodes.empty() && !invalid.diagnostics.empty());
    }

    void forestReportsOnlyGenuineOutOfBagPredictions()
    {
        using namespace datalab::domain::statistics;
        std::vector<std::vector<double>> x;
        std::vector<double> y;
        for (int i = 1; i <= 16; ++i) {
            x.emplace_back(6, static_cast<double>(i));
            y.push_back(i);
        }
        // One depth-zero tree predicts its bootstrap mean. Reconstruct membership
        // independently so that accidentally using in-bag votes fails this check.
        const auto fit = fit_random_forest(x, y, {}, {},
            {CartTask::regression, 1, 0, 1, 7, true});
        QCOMPARE(fit.features_per_split, std::size_t{2});
        QCOMPARE(fit.oob_counts.size(), y.size());
        QCOMPARE(fit.oob_predictions.size(), y.size());
        std::mt19937 generator(7);
        std::uniform_int_distribution<std::size_t> draw(0, y.size() - 1);
        std::vector<bool> sampled(y.size());
        double mean = 0.0;
        for (std::size_t i = 0; i < y.size(); ++i) {
            const auto row = draw(generator);
            sampled[row] = true;
            mean += y[row] / y.size();
        }
        std::size_t count = 0;
        double sse = 0.0;
        for (std::size_t i = 0; i < y.size(); ++i) {
            QCOMPARE(fit.oob_predictions[i].has_value(), !sampled[i]);
            QCOMPARE(fit.oob_counts[i], sampled[i] ? std::size_t{0} : std::size_t{1});
            if (!sampled[i]) {
                ++count;
                QCOMPARE(*fit.oob_predictions[i], mean);
                sse += (y[i] - mean) * (y[i] - mean);
            }
        }
        QCOMPARE(fit.oob_evaluated, count);
        QVERIFY(count > 0 && fit.oob_metric);
        QVERIFY(std::abs(*fit.oob_metric - std::sqrt(sse / count)) < 1e-12);
        QVERIFY(fit.top_variable.empty());
    }

    void forestSamplingIsReproducibleAndImportanceNormalized()
    {
        using namespace datalab::domain::statistics;
        std::vector<std::vector<double>> x;
        std::vector<double> y;
        for (int i = 0; i < 32; ++i) {
            x.emplace_back(4, static_cast<double>(i));
            y.push_back(i > 15 ? 1 : 0);
        }
        const RandomForestOptions options{CartTask::classification, 32, 2, 1, 7, true};
        const auto fit = fit_random_forest(x, y, {"A", "B"}, {}, options);
        const auto repeat = fit_random_forest(x, y, {"A", "B"}, {}, options);
        QCOMPARE(fit.features_per_split, std::size_t{2});
        QVERIFY(fit.oob_predictions == repeat.oob_predictions);
        QVERIFY(fit.variable_importance == repeat.variable_importance);
        double sum = 0.0;
        std::size_t used = 0;
        for (const double importance : fit.variable_importance) {
            sum += importance;
            used += importance > 0;
        }
        QVERIFY(std::abs(sum - 1.0) < 1e-10);
        QVERIFY(used > 1);
    }

    void forestRejectsLeakedTargetsAndPhantomClasses()
    {
        DataTable table;
        table.columns = {"class", "x"};
        table.rows = {{"A", "1"}, {"A", "2"}, {"A", "3"}, {"B", "*"}};
        AnalysisConfiguration config;
        auto& rf = config.random_forest;
        rf.response_column = 0;
        rf.min_leaf = 1;
        rf.predictor_columns = {1};
        using datalab::application::AnalysisService;
        QVERIFY(!AnalysisService::random_forest(table, config).facts.random_forest);
        table.rows[3][1] = "4";
        table.row_ids = {51, 53, 57, 59};
        rf.predictor_columns = {0, 1};
        QVERIFY(!AnalysisService::random_forest(table, config).facts.random_forest);
        rf.predictor_columns = {1};
        const auto page = AnalysisService::random_forest(table, config);
        QVERIFY(page.facts.random_forest && !page.tables.empty());
        QCOMPARE(page.tables.back().title, std::string("Out-of-bag Predictions"));
        QVERIFY(page.tables.back().row_ids == table.row_ids);
        rf.compute_oob = false;
        const auto train = AnalysisService::random_forest(table, config);
        QVERIFY(train.facts.random_forest && !train.facts.random_forest->oob_metric);
    }

    void randomForestDomainAndDisclosure();
    void randomForestServiceAndSerialize();
    void randomForestCompleteCaseGate();
    void weibayesDomainMainPath();
    void weibayesZeroFailureHonesty();
    void weibayesServiceAndSerialize();
    void taguchiL8WorksheetExport();
    void taguchiServiceAndSerialize();
    void taguchiFactorCapGate();
    void distCalcNormalCdfHalf();
    void distCalcServiceAndSerialize();
    void distCalcScopeNoGofClaim();
    void wave5InterpretationNoForbiddenPhrases();
};

void AlgorithmWave5TrackTest::randomForestDomainAndDisclosure()
{
    // # source: formula_reference — separable 2-class bagging CART.
    std::vector<std::vector<double>> x = {
        {0, 0}, {0, 1}, {1, 0}, {1, 1}, {0.1, 0.1}, {0.2, 0.8}, {0.9, 0.1}, {0.8, 0.9}};
    std::vector<double> y = {0, 0, 1, 1, 0, 0, 1, 1};
    const auto result = datalab::domain::statistics::fit_random_forest(
        x, y, {"A", "B"}, {"x1", "x2"},
        {datalab::domain::statistics::CartTask::classification, 20, 3, 1, 7, true});
    QVERIFY(result.observation_count >= 8);
    QVERIFY(result.n_trees > 0);
    QVERIFY(!result.variable_importance.empty());
    QVERIFY(result.disclosure.find("NOT TreeNet") != std::string::npos
            || result.disclosure.find("TreeNet") != std::string::npos);
}

void AlgorithmWave5TrackTest::randomForestServiceAndSerialize()
{
    // Marker: RandomForestFacts + disclosure presence.
    DataTable table;
    table.columns = {"y", "x1", "x2"};
    table.rows = {
        {"A", "0", "0"}, {"A", "0", "1"}, {"B", "1", "0"}, {"B", "1", "1"},
        {"A", "0.1", "0.2"}, {"B", "0.9", "0.8"}, {"A", "0.2", "0.1"}, {"B", "0.8", "0.9"}};
    AnalysisConfiguration config;
    config.random_forest.response_column = 0;
    config.random_forest.predictor_columns = {1, 2};
    config.random_forest.n_trees = 15;
    config.random_forest.seed = 3;
    auto page = datalab::application::AnalysisService::random_forest(table, config);
    QVERIFY(page.facts.random_forest.has_value());
    QVERIFY(page.facts.random_forest->disclosure.find("TreeNet") != std::string::npos
            || page.facts.random_forest->disclosure.find("Minitab") != std::string::npos);
    bool has_importance = false;
    for (const auto& t : page.tables) {
        if (t.title == "Variable Importance") {
            has_importance = true;
        }
    }
    QVERIFY(has_importance);

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.random_forest.has_value());
    QCOMPARE(restored.facts.random_forest->algorithm_id,
             std::string("bagged_cart_random_forest"));
}

void AlgorithmWave5TrackTest::randomForestCompleteCaseGate()
{
    // # source: formula_reference — missing ≠ 0; complete-case drops incomplete row.
    DataTable table;
    table.columns = {"y", "x1"};
    table.rows = {{"A", "1"}, {"B", ""}, {"A", "2"}, {"B", "3"}, {"A", "1.5"}, {"B", "2.5"}};
    AnalysisConfiguration config;
    config.random_forest.response_column = 0;
    config.random_forest.predictor_columns = {1};
    config.random_forest.n_trees = 10;
    config.random_forest.min_leaf = 1;
    auto page = datalab::application::AnalysisService::random_forest(table, config);
    QVERIFY(page.facts.random_forest.has_value());
    QCOMPARE(page.facts.random_forest->n, std::size_t{5});
}

void AlgorithmWave5TrackTest::weibayesDomainMainPath()
{
    // # source: formula_reference — fixed β=1 → η = Σt / r for exponential case.
    std::vector<double> times = {10, 20, 30, 40};
    std::vector<bool> events = {true, true, false, true};
    const auto result = datalab::domain::statistics::fit_weibayes(
        times, events, {0, 1, 2, 3}, {1.0});
    QCOMPARE(result.failure_count, std::size_t{3});
    QVERIFY(result.scale.has_value());
    QVERIFY(*result.scale > 0.0);
    QCOMPARE(result.percentiles.size(), std::size_t{3});
}

void AlgorithmWave5TrackTest::weibayesZeroFailureHonesty()
{
    // # source: formula_reference — r=0 honesty path, no η claim.
    std::vector<double> times = {10, 20, 30};
    std::vector<bool> events = {false, false, false};
    const auto result = datalab::domain::statistics::fit_weibayes(times, events, {}, {2.0});
    QVERIFY(result.zero_failure_bound);
    QVERIFY(!result.scale.has_value());
    QVERIFY(result.percentiles.empty());
}

void AlgorithmWave5TrackTest::weibayesServiceAndSerialize()
{
    // Marker: WeibayesFacts serialize.
    DataTable table;
    table.columns = {"Time", "Event"};
    table.rows = {{"10", "1"}, {"20", "0"}, {"30", "1"}, {"40", "1"}};
    AnalysisConfiguration config;
    config.weibayes.time_column = 0;
    config.weibayes.event_column = 1;
    config.weibayes.shape_prior = 2.0;
    auto page = datalab::application::AnalysisService::weibayes(table, config);
    QVERIFY(page.facts.weibayes.has_value());
    QCOMPARE(page.facts.weibayes->failure_count, std::size_t{3});
    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.weibayes.has_value());
    QCOMPARE(restored.facts.weibayes->algorithm_id, std::string("weibayes_fixed_shape"));
}

void AlgorithmWave5TrackTest::taguchiL8WorksheetExport()
{
    // # source: formula_reference — L8 has 8 runs; export clears prior excludes.
    AnalysisConfiguration config;
    config.excluded_rows = {99};
    config.hidden_rows = {88};
    config.taguchi_orthogonal.array = "L8";
    config.taguchi_orthogonal.factor_names = {"A", "B", "C"};
    config.taguchi_orthogonal.low_levels = {"-1", "-1", "-1"};
    config.taguchi_orthogonal.high_levels = {"+1", "+1", "+1"};
    DataTable unused;
    auto page = datalab::application::AnalysisService::taguchi_orthogonal_design(
        unused, config);
    QVERIFY(page.facts.taguchi_orthogonal.has_value());
    QCOMPARE(page.facts.taguchi_orthogonal->array, std::string("L8"));
    QCOMPARE(page.facts.taguchi_orthogonal->run_count, std::size_t{8});
    QVERIFY(page.worksheet_export.has_value());
    QCOMPARE(page.worksheet_export->rows.size(), std::size_t{8});
    QVERIFY(page.configuration.excluded_rows.empty());
    QVERIFY(page.configuration.hidden_rows.empty());
}

void AlgorithmWave5TrackTest::taguchiServiceAndSerialize()
{
    // Marker: TaguchiOrthogonalFacts round-trip.
    AnalysisConfiguration config;
    config.taguchi_orthogonal.array = "L9";
    config.taguchi_orthogonal.factor_names = {"A", "B"};
    config.taguchi_orthogonal.low_levels = {"1", "1"};
    config.taguchi_orthogonal.mid_levels = {"2", "2"};
    config.taguchi_orthogonal.high_levels = {"3", "3"};
    DataTable unused;
    auto page = datalab::application::AnalysisService::taguchi_orthogonal_design(
        unused, config);
    QVERIFY(page.facts.taguchi_orthogonal.has_value());
    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.taguchi_orthogonal.has_value());
    QCOMPARE(restored.facts.taguchi_orthogonal->run_count, std::size_t{9});
}

void AlgorithmWave5TrackTest::taguchiFactorCapGate()
{
    datalab::domain::statistics::TaguchiOrthogonalOptions options;
    options.array = datalab::domain::statistics::TaguchiArray::L8;
    for (int i = 0; i < 10; ++i) {
        datalab::domain::statistics::DoeFactor f;
        f.name = "F" + std::to_string(i);
        f.low_level = "-1";
        f.high_level = "+1";
        options.factors.push_back(f);
    }
    const auto design = datalab::domain::statistics::generate_taguchi_orthogonal(options);
    QCOMPARE(design.factor_count, std::size_t{7});
}

void AlgorithmWave5TrackTest::distCalcNormalCdfHalf()
{
    // # source: formula_reference — standard normal CDF(0) ≈ 0.5.
    datalab::domain::statistics::DistributionCalculatorOptions options;
    options.distribution = datalab::domain::statistics::DistCalcDistribution::normal;
    options.operation = datalab::domain::statistics::DistCalcOperation::cdf;
    options.param1 = 0.0;
    options.param2 = 1.0;
    options.value = 0.0;
    const auto result =
        datalab::domain::statistics::evaluate_distribution_calculator(options);
    QVERIFY(result.result.has_value());
    QVERIFY(std::abs(*result.result - 0.5) < 1.0e-6);
}

void AlgorithmWave5TrackTest::distCalcServiceAndSerialize()
{
    // Marker: DistributionCalculatorFacts + normal CDF(0)≈0.5 round-trip.
    AnalysisConfiguration config;
    config.distribution_calculator.distribution = "normal";
    config.distribution_calculator.operation = "cdf";
    config.distribution_calculator.param1 = 0.0;
    config.distribution_calculator.param2 = 1.0;
    config.distribution_calculator.value = 0.0;
    DataTable unused;
    auto page = datalab::application::AnalysisService::distribution_calculator(
        unused, config);
    QVERIFY(page.facts.distribution_calculator.has_value());
    QVERIFY(page.facts.distribution_calculator->result.has_value());
    QVERIFY(std::abs(*page.facts.distribution_calculator->result - 0.5) < 1.0e-6);
    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.distribution_calculator.has_value());
    QVERIFY(restored.facts.distribution_calculator->result.has_value());
    QVERIFY(std::abs(*restored.facts.distribution_calculator->result - 0.5) < 1.0e-6);
}

void AlgorithmWave5TrackTest::distCalcScopeNoGofClaim()
{
    AnalysisConfiguration config;
    config.distribution_calculator.distribution = "weibull";
    config.distribution_calculator.operation = "pdf";
    config.distribution_calculator.param1 = 2.0;
    config.distribution_calculator.param2 = 100.0;
    config.distribution_calculator.value = 50.0;
    DataTable unused;
    auto page = datalab::application::AnalysisService::distribution_calculator(
        unused, config);
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const std::string& bullet : section.bullets) {
            QVERIFY(bullet.find("分布已正态") == std::string::npos);
        }
    }
}

void AlgorithmWave5TrackTest::wave5InterpretationNoForbiddenPhrases()
{
    datalab::domain::OutputPage page;
    page.method_name = "Random Forest";
    datalab::domain::RandomForestFacts rf;
    rf.n = 10;
    rf.n_trees = 20;
    rf.disclosure = "NOT TreeNet / Minitab Random Forests aligned.";
    page.facts.random_forest = rf;
    datalab::domain::WeibayesFacts wb;
    wb.n = 5;
    wb.failure_count = 0;
    wb.zero_failure_bound = true;
    page.facts.weibayes = wb;
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const std::string& bullet : section.bullets) {
            QVERIFY(bullet.find("过程合格") == std::string::npos);
            QVERIFY(bullet.find("寿命已达标") == std::string::npos);
            QVERIFY(bullet.find("分布已正态") == std::string::npos);
            QVERIFY(bullet.find("Minitab RF对齐") == std::string::npos
                    || bullet.find("禁止") != std::string::npos);
        }
    }
}

QTEST_APPLESS_MAIN(AlgorithmWave5TrackTest)
#include "algorithm_wave5_track_test.moc"
