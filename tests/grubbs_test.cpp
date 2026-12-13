#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "domain/statistics/grubbs_test.h"

#include <QtTest/QtTest>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

class GrubbsTest final : public QObject {
    Q_OBJECT

private slots:
    void statisticMatchesHandCalculation();
    void rejectsSmallSampleAndZeroVariance();
    void buildsServiceCompleteCaseContract();
    void interpretationDoesNotClaimDeletion();
    void dixonR10MatchesHandCalculation();
    void dixonDistributionMatchesReference();
    void dixonServiceBranchesFromMethod();
};

void GrubbsTest::statisticMatchesHandCalculation()
{
    // # source: formula_reference — G = max|y-ȳ|/s for {1,2,3,4,10}.
    // ȳ = 4, s² = 12.5, s = √12.5, G = 6/√12.5.
    const auto result = datalab::domain::statistics::grubbs_outlier_test(
        {1.0, 2.0, 3.0, 4.0, 10.0}, {10, 11, 12, 13, 14});
    QCOMPARE(result.n, std::size_t{5});
    QVERIFY(qAbs(result.mean - 4.0) < 1.0e-12);
    QVERIFY(qAbs(result.sample_standard_deviation - std::sqrt(12.5)) < 1.0e-12);
    QVERIFY(result.g_statistic.has_value());
    QVERIFY(qAbs(*result.g_statistic - 6.0 / std::sqrt(12.5)) < 1.0e-12);
    QCOMPARE(result.direction, std::string{"largest"});
    QCOMPARE(*result.outlier_value, 10.0);
    QCOMPARE(*result.source_row, std::size_t{14});
    QVERIFY(result.p_value.has_value());
    QVERIFY(*result.p_value > 0.0);
    QVERIFY(*result.p_value <= 1.0);
}

void GrubbsTest::rejectsSmallSampleAndZeroVariance()
{
    const auto too_small = datalab::domain::statistics::grubbs_outlier_test({1.0, 2.0});
    QVERIFY(!too_small.g_statistic.has_value());
    QVERIFY(std::any_of(
        too_small.diagnostics.cbegin(), too_small.diagnostics.cend(),
        [](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.code == "insufficient_observations";
        }));

    const auto flat = datalab::domain::statistics::grubbs_outlier_test({1.0, 1.0, 1.0});
    QVERIFY(!flat.g_statistic.has_value());
    QVERIFY(std::any_of(
        flat.diagnostics.cbegin(), flat.diagnostics.cend(),
        [](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.code == "zero_variance";
        }));
}

void GrubbsTest::buildsServiceCompleteCaseContract()
{
    datalab::domain::DataTable table;
    table.columns = {"Y"};
    table.rows = {{"1"}, {"*"}, {"2"}, {"3"}, {"4"}, {"10"}};
    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {0};
    configuration.selection.measurement_column = 0;
    configuration.inference.confidence_level = 0.95;
    configuration.inference.alternative = "two_sided";
    const auto page =
        datalab::application::AnalysisService::outlier_test(table, configuration);
    QCOMPARE(page.method_name, std::string{"Outlier Test"});
    QVERIFY(page.facts.outlier_test.has_value());
    QCOMPARE(page.facts.outlier_test->n, std::size_t{5});
    QCOMPARE(page.facts.outlier_test->missing_count, std::size_t{1});
    QCOMPARE(*page.facts.outlier_test->source_row, std::size_t{5});
    QCOMPARE(*page.facts.outlier_test->outlier_value, 10.0);
    QVERIFY(!page.plots.empty());
    QCOMPARE(page.plots.front().kind, datalab::domain::PlotKind::scatter);
    QCOMPARE(page.plots.front().source_rows, (std::vector<std::size_t>{0, 2, 3, 4, 5}));
    QCOMPARE(page.plots.front().values.size(), page.plots.front().source_rows.size());
    QVERIFY(page.tables.size() >= 2);
    QCOMPARE(page.tables.front().title, std::string{"方法"});
    QCOMPARE(page.tables.front().rows.at(0).at(0), std::string{"Grubbs"});
    QCOMPARE(page.tables[1].title, std::string{"异常值检验"});
    QCOMPARE(page.tables[1].headers.at(5), std::string{"G"});
}

void GrubbsTest::interpretationDoesNotClaimDeletion()
{
    datalab::domain::OutputPage page;
    page.method_name = "Outlier Test";
    datalab::domain::OutlierTestFacts facts;
    facts.n = 5;
    facts.g_statistic = 1.7;
    facts.p_value = 0.02;
    facts.alpha = 0.05;
    facts.assumption_status = "not_verified";
    page.facts.outlier_test = facts;
    datalab::application::InterpretationService::enrich(page);
    for (const auto& section : page.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("必须删除") == std::string::npos);
            QVERIFY(bullet.find("已确认异常") == std::string::npos);
            QVERIFY(bullet.find("已证明") == std::string::npos);
        }
    }
    const auto conclusion = std::find_if(
        page.interpretation.cbegin(), page.interpretation.cend(),
        [](const auto& section) { return section.heading == "统计结论"; });
    QVERIFY(conclusion != page.interpretation.cend());
    QVERIFY(conclusion->bullets.front().find("工程调查") != std::string::npos);
}

void GrubbsTest::dixonR10MatchesHandCalculation()
{
    // # source: formula_reference — Dixon r10 high: (yn−y_{n−1})/(yn−y1)
    // Sample {1,2,3,4,10}: r_high=(10−4)/(10−1)=6/9.
    const auto result = datalab::domain::statistics::dixon_r10_outlier_test(
        {1.0, 2.0, 3.0, 4.0, 10.0}, {10, 11, 12, 13, 14});
    QCOMPARE(result.n, std::size_t{5});
    QVERIFY(result.r_statistic.has_value());
    QVERIFY(qAbs(*result.r_statistic - 6.0 / 9.0) < 1.0e-12);
    QCOMPARE(result.direction, std::string{"largest"});
    QCOMPARE(*result.outlier_value, 10.0);
    QCOMPARE(*result.source_row, std::size_t{14});
    QVERIFY(result.critical_value.has_value());
    QVERIFY(result.p_value.has_value());
    // 参考值来自 scipy/numpy 的独立数值积分（同样的求积点数）。
    QVERIFY(qAbs(*result.p_value - 0.07930603696927374) < 1.0e-9);
    QVERIFY(std::none_of(
        result.diagnostics.cbegin(), result.diagnostics.cend(),
        [](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.code == "dixon_p_interpolated";
        }));
}

void GrubbsTest::dixonDistributionMatchesReference()
{
    using datalab::domain::statistics::dixon_ratio_cdf;
    // # source: formula_reference — Dixon (1951) / McBane (2006) 密度，
    // numpy 的 Gauss-Hermite 30、Gauss-Laguerre 30、Gauss-Legendre 16 独立计算。
    QVERIFY(qAbs(dixon_ratio_cdf(0.970, 3, 1, 0) - 0.9748182234893064) < 1.0e-10);
    QVERIFY(qAbs(dixon_ratio_cdf(0.5, 3, 1, 0) - 0.4999999999981711) < 1.0e-10);
    QVERIFY(qAbs(dixon_ratio_cdf(0.466, 10, 1, 0) - 0.9751404803161576) < 1.0e-10);
    QVERIFY(qAbs(dixon_ratio_cdf(0.298, 30, 1, 0) - 0.975019337084549) < 1.0e-10);
    QVERIFY(qAbs(dixon_ratio_cdf(0.5, 10, 2, 1) - 0.8361194633322763) < 1.0e-10);
    QVERIFY(qAbs(dixon_ratio_cdf(0.6, 8, 1, 1) - 0.9699901424840119) < 1.0e-10);
    QVERIFY(qAbs(dixon_ratio_cdf(0.6, 14, 2, 2) - 0.9786115997495026) < 1.0e-10);
    QVERIFY(qAbs(dixon_ratio_cdf(0.2, 100, 1, 0) - 0.9643453749192608) < 1.0e-10);

    // Rorabacher (1991) 双侧 α = 0.05 的 r10 临界值：n = 3 → 0.970，n = 10 → 0.466，n = 30 → 0.298。
    // 表只有三位小数，所以反解出来的临界值应在 0.001 之内。
    std::vector<double> sample(10);
    for (std::size_t index = 0; index < sample.size(); ++index) {
        sample[index] = static_cast<double>(index) * static_cast<double>(index + 3);
    }
    const auto ten = datalab::domain::statistics::dixon_r10_outlier_test(sample);
    QVERIFY(ten.critical_value.has_value());
    QVERIFY(qAbs(*ten.critical_value - 0.466) < 1.0e-3);
    const auto three = datalab::domain::statistics::dixon_r10_outlier_test({1.0, 2.0, 4.0});
    QVERIFY(qAbs(*three.critical_value - 0.970) < 1.0e-3);

    // r21 高端：(y_n − y_{n−2}) / (y_n − y_2)。
    const auto r21 = datalab::domain::statistics::dixon_outlier_test(
        {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 9.0, 12.0}, {}, 2, 1,
        datalab::domain::statistics::TestAlternative::greater);
    QCOMPARE(r21.ratio, std::string{"r21"});
    QVERIFY(qAbs(*r21.r_statistic - 6.0 / 10.0) < 1.0e-12);
    QVERIFY(qAbs(*r21.p_value - (1.0 - dixon_ratio_cdf(0.6, 8, 2, 1))) < 1.0e-12);

    // 大于 30 的样本现在也能算。
    std::vector<double> large(40);
    for (std::size_t index = 0; index < large.size(); ++index) {
        large[index] = std::sin(static_cast<double>(index) * 1.7) + 0.01 * static_cast<double>(index);
    }
    large.back() = 9.0;
    const auto big = datalab::domain::statistics::dixon_r10_outlier_test(large);
    QVERIFY(big.p_value.has_value());
    QVERIFY(*big.p_value < 0.001);
}

void GrubbsTest::dixonServiceBranchesFromMethod()
{
    datalab::domain::DataTable table;
    table.columns = {"Y"};
    table.rows = {{"1"}, {"2"}, {"3"}, {"4"}, {"10"}};
    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {0};
    configuration.selection.measurement_column = 0;
    configuration.inference.confidence_level = 0.95;
    configuration.inference.alternative = "two_sided";
    configuration.inference.outlier_method = "dixon_r10";
    const auto page =
        datalab::application::AnalysisService::outlier_test(table, configuration);
    QCOMPARE(page.title, std::string{"异常值检验"});
    QVERIFY(page.facts.outlier_test.has_value());
    QCOMPARE(page.facts.outlier_test->method, std::string{"dixon_r10"});
    QVERIFY(page.facts.outlier_test->dixon_r.has_value());
    QVERIFY(qAbs(*page.facts.outlier_test->dixon_r - 6.0 / 9.0) < 1.0e-12);
    QVERIFY(!page.facts.outlier_test->g_statistic.has_value());
    QVERIFY(std::any_of(
        page.tables.cbegin(), page.tables.cend(),
        [](const datalab::domain::StatisticTable& table_out) {
            return table_out.title == "方法"
                && !table_out.rows.empty()
                && table_out.rows.front().front() == "Dixon r10";
        }));

    // 其余五个比值也能从配置里选到；r21 高端 = (y_n − y_{n−2}) / (y_n − y_2)。
    datalab::domain::DataTable wide;
    wide.columns = {"Y"};
    wide.rows = {{"1"}, {"2"}, {"3"}, {"4"}, {"5"}, {"6"}, {"9"}, {"12"}};
    configuration.inference.outlier_method = "dixon_r21";
    configuration.inference.alternative = "greater";
    const auto r21_page =
        datalab::application::AnalysisService::outlier_test(wide, configuration);
    QCOMPARE(r21_page.facts.outlier_test->method, std::string{"dixon_r21"});
    QVERIFY(qAbs(*r21_page.facts.outlier_test->dixon_r - 0.6) < 1.0e-12);
    QVERIFY(std::any_of(
        r21_page.tables.cbegin(), r21_page.tables.cend(),
        [](const datalab::domain::StatisticTable& table_out) {
            return table_out.title == "方法" && table_out.rows.front().front() == "Dixon r21";
        }));
    datalab::domain::OutputPage interpreted = r21_page;
    datalab::application::InterpretationService::enrich(interpreted);
    bool mentions_ratio = false;
    for (const auto& section : interpreted.interpretation) {
        for (const auto& bullet : section.bullets) {
            QVERIFY(bullet.find("Dixon r10") == std::string::npos);
            mentions_ratio = mentions_ratio || bullet.find("Dixon r21") != std::string::npos;
        }
    }
    QVERIFY(mentions_ratio);
    configuration.inference.outlier_method = "dixon_r30";
    QCOMPARE(datalab::application::AnalysisService::outlier_test(wide, configuration)
                 .facts.outlier_test->method,
             std::string{"grubbs"});
    configuration.inference.alternative = "two_sided";

    configuration.inference.outlier_method = "grubbs";
    const auto grubbs_page =
        datalab::application::AnalysisService::outlier_test(table, configuration);
    QCOMPARE(grubbs_page.facts.outlier_test->method, std::string{"grubbs"});
    QVERIFY(grubbs_page.facts.outlier_test->g_statistic.has_value());
}

QTEST_APPLESS_MAIN(GrubbsTest)

#include "grubbs_test.moc"
