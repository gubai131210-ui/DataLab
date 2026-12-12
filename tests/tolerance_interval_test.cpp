#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/tolerance_intervals.h"

#include <QElapsedTimer>
#include <QtTest/QtTest>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

class ToleranceIntervalTest final : public QObject {
    Q_OBJECT

private slots:
    void matchesExactTwoSidedK();
    void matchesExactOneSidedK();
    void nonparametricReportsAchievedConfidence();
    void nonparametricTwoSidedMatchesBinomialReference();
    void nonparametricOneSidedMatchesBinomialReference();
    void nonparametricHandlesLargeSampleQuickly();
    void diagnosesInsufficientData();
    void serviceBuildsTablesAndCountsMissing();
    void interpretationDoesNotClaimCapability();
};

void ToleranceIntervalTest::matchesExactTwoSidedK()
{
    // # source: formula_reference — 精确积分解，用 scipy 数值积分独立算出 k2=2.2228251738
    // (N=43, p=0.90, confidence=0.99)。NIST 7.2.6.3 的 Howe 近似值是 2.217。
    std::vector<double> values;
    values.reserve(43);
    for (int index = 0; index < 43; ++index) {
        values.push_back(10.0 + 0.1 * static_cast<double>(index));
    }
    const auto result = datalab::domain::statistics::normal_tolerance_interval(
        values, {}, 0.90, 0.99, "two_sided");
    QVERIFY(result.k_factor.has_value());
    QVERIFY(std::abs(*result.k_factor - 2.2228251737911218) < 1.0e-7);
    QVERIFY(std::abs(*result.k_factor - 2.217) < 0.01);
    QVERIFY(result.lower.has_value());
    QVERIFY(result.upper.has_value());
    QCOMPARE(result.method, std::string("exact_two_sided"));
}

void ToleranceIntervalTest::matchesExactOneSidedK()
{
    // # source: formula_reference — scipy.stats.nct.ppf(0.99, 42, z_0.90·√43)/√43 = 1.8739536059
    // (N=43, p=0.90, confidence=0.99, upper)。NIST 7.2.6.3 的近似值是 1.8752。
    std::vector<double> values;
    values.reserve(43);
    for (int index = 0; index < 43; ++index) {
        values.push_back(10.0 + 0.1 * static_cast<double>(index));
    }
    const auto result = datalab::domain::statistics::normal_tolerance_interval(
        values, {}, 0.90, 0.99, "upper");
    QVERIFY(result.k_factor.has_value());
    QVERIFY(std::abs(*result.k_factor - 1.8739536058511994) < 1.0e-7);
    QVERIFY(!result.lower.has_value());
    QVERIFY(result.upper.has_value());
    QCOMPARE(result.method, std::string("noncentral_t_one_sided"));
}

void ToleranceIntervalTest::nonparametricReportsAchievedConfidence()
{
    const std::vector<double> values = {
        10.0, 10.2, 10.4, 10.8, 11.0, 11.3, 11.6, 12.0, 12.1, 12.3};
    const auto result = datalab::domain::statistics::nonparametric_tolerance_interval(
        values, {}, 0.90, 0.95, "two_sided");
    QCOMPARE(result.method_family, std::string("nonparametric"));
    QVERIFY(result.lower.has_value());
    QVERIFY(result.upper.has_value());
    QVERIFY(result.achieved_confidence.has_value());
    // n=10 不足以达到 90%/95%：区间取样本极值，达到的置信水平 = P(Bin(10,0.9) ≤ 8)。
    QCOMPARE(*result.lower, 10.0);
    QCOMPARE(*result.upper, 12.3);
    QVERIFY(std::abs(*result.achieved_confidence - 0.2639010709) < 1.0e-9);
}

namespace {

std::vector<double> shuffled_ranks(int count)
{
    // 值即秩（1..count），顺序打乱以确认实现自行排序。
    std::vector<double> values;
    values.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        values.push_back(static_cast<double>((index * 37) % count + 1));
    }
    return values;
}

bool has_diagnostic(
    const datalab::domain::statistics::ToleranceIntervalResult& result,
    const std::string& code)
{
    return std::any_of(
        result.diagnostics.cbegin(), result.diagnostics.cend(),
        [&code](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.code == code;
        });
}

}  // namespace

void ToleranceIntervalTest::nonparametricTwoSidedMatchesBinomialReference()
{
    // # source: scipy.stats.binom.cdf — 置信度 = P(Bin(n, p) ≤ s - r - 1)。
    using datalab::domain::statistics::nonparametric_tolerance_interval;

    const auto n100 = nonparametric_tolerance_interval(
        shuffled_ranks(100), {}, 0.95, 0.95, "two_sided");
    QCOMPARE(*n100.lower, 1.0);
    QCOMPARE(*n100.upper, 100.0);
    QVERIFY(std::abs(*n100.achieved_confidence - 0.962918790672645) < 1.0e-9);
    QVERIFY(!has_diagnostic(n100, "nonparametric_sample_size_limited"));

    const auto n50 = nonparametric_tolerance_interval(
        shuffled_ranks(50), {}, 0.95, 0.95, "two_sided");
    QCOMPARE(*n50.lower, 1.0);
    QCOMPARE(*n50.upper, 50.0);
    QVERIFY(std::abs(*n50.achieved_confidence - 0.7205682476793047) < 1.0e-9);
    QVERIFY(has_diagnostic(n50, "nonparametric_sample_size_limited"));

    // n=200：r=2 时置信度 0.99095 ≥ 0.95，r=3 时 0.93766 < 0.95，应取 [x(2), x(199)]。
    const auto n200 = nonparametric_tolerance_interval(
        shuffled_ranks(200), {}, 0.95, 0.95, "two_sided");
    QCOMPARE(*n200.lower, 2.0);
    QCOMPARE(*n200.upper, 199.0);
    QVERIFY(std::abs(*n200.achieved_confidence - 0.9909516236038985) < 1.0e-9);
    QVERIFY(!has_diagnostic(n200, "nonparametric_sample_size_limited"));
}

void ToleranceIntervalTest::nonparametricOneSidedMatchesBinomialReference()
{
    // # source: scipy.stats.binom.cdf — 置信度 = P(Bin(n, p) ≤ n - r)。
    using datalab::domain::statistics::nonparametric_tolerance_interval;

    const auto lower59 = nonparametric_tolerance_interval(
        shuffled_ranks(59), {}, 0.95, 0.95, "lower");
    QCOMPARE(*lower59.lower, 1.0);
    QVERIFY(!lower59.upper.has_value());
    QVERIFY(std::abs(*lower59.achieved_confidence - 0.9515054747505769) < 1.0e-9);
    QVERIFY(!has_diagnostic(lower59, "nonparametric_sample_size_limited"));

    // n=58 时 1 - 0.95^58 < 0.95：下限仍是样本最小值（不是最大值），并给出警告。
    const auto lower58 = nonparametric_tolerance_interval(
        shuffled_ranks(58), {}, 0.95, 0.95, "lower");
    QCOMPARE(*lower58.lower, 1.0);
    QVERIFY(*lower58.achieved_confidence < 0.95);
    QVERIFY(has_diagnostic(lower58, "nonparametric_sample_size_limited"));

    // n=200：r=5 时 0.97355 ≥ 0.95，r=6 时 0.93766 < 0.95。
    const auto lower200 = nonparametric_tolerance_interval(
        shuffled_ranks(200), {}, 0.95, 0.95, "lower");
    QCOMPARE(*lower200.lower, 5.0);
    QVERIFY(std::abs(*lower200.achieved_confidence - 0.9735531999908801) < 1.0e-9);

    const auto upper200 = nonparametric_tolerance_interval(
        shuffled_ranks(200), {}, 0.95, 0.95, "upper");
    QVERIFY(!upper200.lower.has_value());
    QCOMPARE(*upper200.upper, 196.0);
    QVERIFY(std::abs(*upper200.achieved_confidence - 0.9735531999908801) < 1.0e-9);
}

void ToleranceIntervalTest::nonparametricHandlesLargeSampleQuickly()
{
    QElapsedTimer timer;
    timer.start();
    const auto result = datalab::domain::statistics::nonparametric_tolerance_interval(
        shuffled_ranks(20011), {}, 0.95, 0.95, "two_sided");
    QVERIFY(result.lower.has_value());
    QVERIFY(result.upper.has_value());
    QVERIFY(*result.achieved_confidence >= 0.95);
    QVERIFY(*result.lower > 1.0);
    QVERIFY(timer.elapsed() < 2000);
}

void ToleranceIntervalTest::diagnosesInsufficientData()
{
    const auto result = datalab::domain::statistics::normal_tolerance_interval(
        {1.0}, {}, 0.95, 0.95, "two_sided");
    QVERIFY(!result.lower.has_value());
    QVERIFY(!result.upper.has_value());
    QVERIFY(std::any_of(
        result.diagnostics.cbegin(), result.diagnostics.cend(),
        [](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.code == "insufficient_data";
        }));
}

void ToleranceIntervalTest::serviceBuildsTablesAndCountsMissing()
{
    datalab::domain::DataTable table;
    table.columns = {"测量"};
    table.rows = {
        {"10"}, {"12"}, {"*"}, {"11"}, {"13"}, {""}, {"14"}};
    datalab::domain::AnalysisConfiguration configuration;
    configuration.selection.measurement_column = 0;
    configuration.variable_columns = {0};
    configuration.inference.coverage_proportion = 0.95;
    configuration.inference.confidence_level = 0.95;
    configuration.inference.alternative = "two_sided";
    const auto page = datalab::application::AnalysisService::tolerance_intervals(
        table, configuration);
    QCOMPARE(page.method_name, std::string("Tolerance Intervals"));
    QVERIFY(std::any_of(page.tables.cbegin(), page.tables.cend(),
                        [](const datalab::domain::StatisticTable& table_item) {
                            return table_item.title == "过程数据";
                        }));
    QVERIFY(std::any_of(page.tables.cbegin(), page.tables.cend(),
                        [](const datalab::domain::StatisticTable& table_item) {
                            return table_item.title == "正态容差区间";
                        }));
    QVERIFY(page.facts.tolerance.has_value());
    QCOMPARE(page.facts.tolerance->valid_count, std::size_t{5});
    QCOMPARE(page.facts.tolerance->missing_count, std::size_t{2});
    QCOMPARE(page.facts.tolerance->assumption_status, std::string("not_verified"));
    QVERIFY(page.facts.tolerance->lower.has_value());
    QVERIFY(page.facts.tolerance->upper.has_value());
}

void ToleranceIntervalTest::interpretationDoesNotClaimCapability()
{
    datalab::domain::OutputPage page;
    page.method_name = "Tolerance Intervals";
    datalab::domain::ToleranceFacts facts;
    facts.valid_count = 5;
    facts.coverage = 0.95;
    facts.confidence_level = 0.95;
    facts.lower = 8.0;
    facts.upper = 16.0;
    facts.method = "howe_two_sided";
    facts.assumption_status = "not_verified";
    page.facts.tolerance = facts;
    datalab::application::InterpretationService::enrich(page);
    QVERIFY(!page.interpretation.empty());
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("合格") == std::string::npos);
            QVERIFY(bullet.find("规格已覆盖") == std::string::npos);
        }
    }
}

QTEST_APPLESS_MAIN(ToleranceIntervalTest)
#include "tolerance_interval_test.moc"
