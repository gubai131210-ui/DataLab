#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/nominal_logistic.h"
#include "domain/statistics/nonparametric_capability.h"
#include "domain/statistics/accelerated_life.h"
#include "domain/statistics/stepwise_regression.h"
#include "infrastructure/output_serialization.h"

#include <QtTest>

#include <cmath>
#include <string>
#include <vector>

using datalab::domain::AnalysisConfiguration;
using datalab::domain::DataTable;

class AlgorithmWave2HardeningTest final : public QObject {
    Q_OBJECT

private slots:
    void nominalLogisticUsesIrls();
    void nominalLogisticMatchesGroupedOdds();
    void censoredWeibullMatchesProfileScore();
    void nominalLogisticSerializationRoundTrip();
    void nominalLogisticInterpretationNoForbiddenPhrases();
    void nonparametricCapabilitySerializationRoundTrip();
    void acceleratedLifeNewtonMleDiagnostic();
    void acceleratedLifeSerializationRoundTrip();
    void stepwiseRegressionSerializationRoundTrip();
    void wave2FactsInterpretationNoForbiddenPhrases();
};

void AlgorithmWave2HardeningTest::nominalLogisticUsesIrls()
{
    std::vector<std::size_t> response = {0, 0, 1, 1, 2, 2, 0, 1, 2, 0,
                                         1, 2, 0, 1, 2, 0, 1, 2, 0, 1};
    std::vector<std::vector<double>> predictors(20, {1.0});
    for (std::size_t i = 0; i < predictors.size(); ++i) {
        predictors[i][0] = static_cast<double>(i) * 0.05;
    }
    const auto result = datalab::domain::statistics::fit_nominal_logistic(
        response, predictors, {"A", "B", "C"}, {"X"});
    bool has_irls = false;
    for (const auto& diagnostic : result.diagnostics) {
        if (diagnostic.message.find("IRLS") != std::string::npos) {
            has_irls = true;
        }
    }
    QVERIFY(has_irls);
    QVERIFY(result.converged);
}

void AlgorithmWave2HardeningTest::nominalLogisticMatchesGroupedOdds()
{
    using datalab::domain::statistics::fit_nominal_logistic;
    // At -1 and +1 the A:B:C counts are 6:2:2 and 2:6:2.
    std::vector<std::size_t> y{0,0,0,0,0,0,1,1,2,2, 0,0,1,1,1,1,1,1,2,2};
    std::vector<std::vector<double>> x(10, {-1.0});
    x.resize(20, {1.0});
    const auto fit = fit_nominal_logistic(y, x, {"A", "B", "C"}, {"X"}, 50, 1.0e-9);
    QVERIFY(fit.converged);
    QCOMPARE(fit.coefficients.size(), std::size_t{4});
    const double half_log3 = std::log(3.0) / 2.0;
    QVERIFY(std::abs(fit.coefficients[0].estimate - half_log3) < 1.0e-7);
    QVERIFY(std::abs(fit.coefficients[1].estimate + half_log3) < 1.0e-7);
    QVERIFY(std::abs(fit.coefficients[3].estimate - half_log3) < 1.0e-7);
    QVERIFY(std::abs(fit.coefficients[1].standard_error - std::sqrt(5.0 / 12.0)) < 1.0e-7);
    const double g = 2.0 * (12.0 * std::log(1.5) + 4.0 * std::log(0.5));
    QVERIFY(std::abs(fit.g_statistic - g) < 1.0e-8);
    QVERIFY(std::abs(fit.g_p_value - std::exp(-g / 2.0)) < 1.0e-8);

    for (auto& row : x) {
        row[0] = 1.0e6 + 0.25 * row[0];
    }
    const auto scaled = fit_nominal_logistic(y, x, {"A", "B", "C"});
    QVERIFY(scaled.converged);
    QVERIFY(std::isfinite(scaled.coefficients[0].estimate));
    QVERIFY(std::isnan(scaled.coefficients[0].odds_ratio));
    QVERIFY(std::isnan(scaled.coefficients[2].odds_ratio));
    QVERIFY(std::abs(scaled.coefficients[1].estimate + 4.0 * half_log3) < 1.0e-5);
    QVERIFY(std::abs(scaled.coefficients[1].standard_error - 4.0 * std::sqrt(5.0 / 12.0)) < 1.0e-5);
    x[0].clear();
    QVERIFY(!fit_nominal_logistic(y, x, {"A", "B", "C"}).converged);
    x[0] = x[1];
    x.back().clear();
    QVERIFY(!fit_nominal_logistic(y, x, {"A", "B", "C"}).converged);
}

void AlgorithmWave2HardeningTest::censoredWeibullMatchesProfileScore()
{
    using namespace datalab::domain::statistics;
    // Each cell has two failures at t and one censoring at 4t.
    // Profiling out scale gives 1/k = ln(4) 4^k / (2 + 4^k).
    const std::vector<double> times{2, 2, 8, 1, 1, 4};
    const std::vector<bool> events{true, true, false, true, true, false};
    const std::vector<double> stress{40, 40, 40, 80, 80, 80};
    const auto fit = fit_accelerated_life_weibull_arrhenius(times, events, stress, {}, 0.95, 80);
    QVERIFY(fit.converged);
    QCOMPARE(fit.censored_count, std::size_t{2});
    const double k = fit.shape;
    const double r = std::pow(4.0, k);
    QVERIFY(std::abs(1.0 / k - std::log(4.0) * r / (2.0 + r)) < 1.0e-6);
    const double dx = 11604.83 / 313.15 - 11604.83 / 353.15;
    QVERIFY(std::abs(fit.slope * dx - std::log(2.0)) < 1.0e-6);
    QVERIFY(fit.shape_se > 0.0);
    QVERIFY(fit.b10_at_use_stress.has_value());
    const double b10 = std::pow(-std::log(0.9) * (2.0 + r) / 2.0, 1.0 / k);
    QVERIFY(std::abs(*fit.b10_at_use_stress - b10) < 1.0e-6);
    const auto invalid = fit_accelerated_life_weibull_arrhenius(
        times, events, stress, {}, 0.95, -273.15);
    QVERIFY(!invalid.converged);
    QVERIFY(!invalid.b10_at_use_stress.has_value());

    DataTable table;
    table.columns = {"Life", "Event", "Temperature"};
    for (std::size_t i = 0; i < times.size(); ++i) {
        table.rows.push_back({std::to_string(times[i]), events[i] ? "1" : "0",
                              std::to_string(stress[i])});
    }
    AnalysisConfiguration config;
    config.accelerated_life.time_column = 0;
    config.accelerated_life.event_column = 1;
    config.accelerated_life.stress_column = 2;
    config.accelerated_life.use_stress_celsius = 80;
    const auto page = datalab::application::AnalysisService::accelerated_life(table, config);
    QVERIFY(page.facts.accelerated_life && page.facts.accelerated_life->converged);
    QVERIFY(!page.computation_traces.empty());
    const auto& trace = page.computation_traces.front();
    QCOMPARE(trace.result_symbol, std::string{"B10"});
    QVERIFY(trace.plain_formula.find("ln(−ln(1−p))") != std::string::npos);
    QVERIFY(trace.substituted_text.find("0.9") != std::string::npos);
}

void AlgorithmWave2HardeningTest::nominalLogisticSerializationRoundTrip()
{
    datalab::domain::OutputPage page;
    page.method_name = "Nominal Logistic Regression";
    datalab::domain::NominalLogisticFacts facts;
    facts.n = 20;
    facts.category_count = 3;
    facts.logit_count = 2;
    facts.converged = true;
    facts.reference_category = "C";
    facts.log_likelihood = -12.5;
    facts.aic = 35.0;
    facts.g_p_value = 0.04;
    page.facts.nominal_logistic = facts;

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.nominal_logistic.has_value());
    QCOMPARE(restored.facts.nominal_logistic->n, std::size_t{20});
    QCOMPARE(restored.facts.nominal_logistic->reference_category, std::string("C"));
    QVERIFY(restored.facts.nominal_logistic->g_p_value.has_value());
}

void AlgorithmWave2HardeningTest::nominalLogisticInterpretationNoForbiddenPhrases()
{
    datalab::domain::OutputPage page;
    page.method_name = "Nominal Logistic Regression";
    datalab::domain::NominalLogisticFacts facts;
    facts.n = 20;
    facts.category_count = 3;
    facts.logit_count = 2;
    facts.converged = true;
    facts.reference_category = "C";
    page.facts.nominal_logistic = facts;
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const std::string& bullet : section.bullets) {
            QVERIFY(bullet.find("过程合格") == std::string::npos);
            QVERIFY(bullet.find("已证明稳定") == std::string::npos);
            QVERIFY(bullet.find("批次合格") == std::string::npos);
        }
    }
}

void AlgorithmWave2HardeningTest::nonparametricCapabilitySerializationRoundTrip()
{
    datalab::domain::OutputPage page;
    page.method_name = "Nonparametric Capability";
    datalab::domain::NonparametricCapabilityFacts facts;
    facts.n = 30;
    facts.cnp = 1.2;
    facts.cnpk = 1.1;
    facts.median = 10.0;
    page.facts.nonparametric_capability = facts;

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.nonparametric_capability.has_value());
    QCOMPARE(restored.facts.nonparametric_capability->n, std::size_t{30});
    QVERIFY(restored.facts.nonparametric_capability->cnpk.has_value());
}

void AlgorithmWave2HardeningTest::acceleratedLifeNewtonMleDiagnostic()
{
    std::vector<double> times = {5000, 5200, 4800, 2000, 2100, 1900, 800, 850, 820, 900};
    std::vector<bool> events = {true, true, true, true, true, true, true, true, true, true};
    std::vector<double> stress = {40, 45, 42, 60, 62, 58, 80, 82, 79, 85};
    const auto result = datalab::domain::statistics::fit_accelerated_life_weibull_arrhenius(
        times, events, stress, {}, 0.95, 25.0);
    bool has_newton = false;
    for (const auto& diagnostic : result.diagnostics) {
        if (diagnostic.code == "alt_newton_mle"
            || diagnostic.message.find("Newton") != std::string::npos) {
            has_newton = true;
        }
    }
    QVERIFY(has_newton);
    QVERIFY(result.converged);
    QVERIFY(result.shape > 0.0);
}

void AlgorithmWave2HardeningTest::acceleratedLifeSerializationRoundTrip()
{
    datalab::domain::OutputPage page;
    page.method_name = "Accelerated Life Testing";
    datalab::domain::AcceleratedLifeFacts facts;
    facts.n = 10;
    facts.failure_count = 10;
    facts.censored_count = 0;
    facts.stress_level_count = 3;
    facts.converged = true;
    facts.shape = 1.5;
    facts.use_stress_celsius = 25.0;
    facts.b10_at_use_stress = 1000.0;
    page.facts.accelerated_life = facts;

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.accelerated_life.has_value());
    QCOMPARE(restored.facts.accelerated_life->n, std::size_t{10});
    QVERIFY(restored.facts.accelerated_life->b10_at_use_stress.has_value());
}

void AlgorithmWave2HardeningTest::stepwiseRegressionSerializationRoundTrip()
{
    datalab::domain::OutputPage page;
    page.method_name = "Stepwise Regression";
    datalab::domain::StepwiseRegressionFacts facts;
    facts.n = 25;
    facts.candidate_count = 2;
    facts.selected_count = 1;
    facts.criterion = "aicc";
    facts.best_aicc = 45.0;
    page.facts.stepwise_regression = facts;

    const auto serialized = datalab::infrastructure::serialize_output_page(page);
    const auto restored = datalab::infrastructure::deserialize_output_page(serialized);
    QVERIFY(restored.facts.stepwise_regression.has_value());
    QCOMPARE(restored.facts.stepwise_regression->criterion, std::string("aicc"));
}

void AlgorithmWave2HardeningTest::wave2FactsInterpretationNoForbiddenPhrases()
{
    datalab::domain::OutputPage page;
    page.method_name = "Nonparametric Capability";
    datalab::domain::NonparametricCapabilityFacts facts;
    facts.n = 12;
    facts.cnp = 1.0;
    page.facts.nonparametric_capability = facts;
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const std::string& bullet : section.bullets) {
            QVERIFY(bullet.find("过程合格") == std::string::npos);
            QVERIFY(bullet.find("已证明稳定") == std::string::npos);
            QVERIFY(bullet.find("批次合格") == std::string::npos);
        }
    }
}

QTEST_APPLESS_MAIN(AlgorithmWave2HardeningTest)
#include "algorithm_wave2_hardening_test.moc"
