#include "domain/statistics/descriptive_statistics.h"

#include <QtTest/QtTest>

#include <cmath>
#include <vector>

using datalab::domain::statistics::DescriptiveStatistics;

class DescriptiveStatisticsTest final : public QObject {
    Q_OBJECT

private slots:
    void calculatesMeanAndRange();
    void calculatesPopulationAndSampleStandardDeviation();
    void calculatesStandardErrorOfMean();
    void usesNistNumAcc4Reference();
    void retainsSmallSpreadAroundLargeOffset();
    void standardizedMomentsSurviveScaleChanges();
    void rejectsEmptyInput();
};

void DescriptiveStatisticsTest::calculatesMeanAndRange()
{
    const auto result = DescriptiveStatistics::calculate({1.0, 2.0, 3.0, 4.0});

    QVERIFY(result.has_value());
    QCOMPARE(result->count, std::size_t{4});
    QCOMPARE(result->mean, 2.5);
    QCOMPARE(result->minimum, 1.0);
    QCOMPARE(result->maximum, 4.0);
    QCOMPARE(result->median, 2.5);
    // Minitab 口径：四分位数的位置是 p(n+1)。
    QCOMPARE(result->first_quartile, 1.25);
    QCOMPARE(result->third_quartile, 3.75);
}

void DescriptiveStatisticsTest::calculatesPopulationAndSampleStandardDeviation()
{
    const auto result = DescriptiveStatistics::calculate({1.0, 2.0, 3.0, 4.0});

    QVERIFY(result.has_value());
    QVERIFY(result->sample_standard_deviation.has_value());
    QVERIFY(qFuzzyCompare(result->population_standard_deviation, std::sqrt(1.25)));
    QVERIFY(qFuzzyCompare(*result->sample_standard_deviation, std::sqrt(5.0 / 3.0)));
}

void DescriptiveStatisticsTest::calculatesStandardErrorOfMean()
{
    const auto result = DescriptiveStatistics::calculate({1.0, 2.0, 3.0, 4.0});

    QVERIFY(result.has_value());
    QVERIFY(result->standard_error_of_mean.has_value());
    QVERIFY(qFuzzyCompare(*result->standard_error_of_mean,
                          std::sqrt(5.0 / 3.0) / 2.0));
    QCOMPARE(result->missing_count, std::size_t{0});
}

void DescriptiveStatisticsTest::usesNistNumAcc4Reference()
{
    // NIST StRD NumAcc4. Allow rounding of the decimal input to binary64.
    std::vector<double> data = {10000000.2};
    for (int i = 0; i < 500; ++i) {
        data.push_back(10000000.1);
        data.push_back(10000000.3);
    }
    const auto result = DescriptiveStatistics::calculate(data);
    QVERIFY(result && result->sample_standard_deviation);
    QVERIFY(std::abs(result->mean - 10000000.2) < 3.0e-9);
    QVERIFY(std::abs(*result->sample_standard_deviation - 0.1) < 1.0e-9);
}

void DescriptiveStatisticsTest::retainsSmallSpreadAroundLargeOffset()
{
    // The exact mean base + 3 is not representable as double.
    const double base = std::ldexp(1.0, 53);
    const auto result = DescriptiveStatistics::calculate({base, base + 2, base + 4, base + 6});
    QVERIFY(result && result->sample_standard_deviation && result->standard_error_of_mean);
    QVERIFY(result->skewness && result->excess_kurtosis);
    QCOMPARE(result->variance, 20.0 / 3.0);
    QCOMPARE(result->population_standard_deviation, std::sqrt(5.0));
    QCOMPARE(*result->standard_error_of_mean, std::sqrt(5.0 / 3.0));
    QVERIFY(std::abs(*result->skewness) < 1.0e-12);
    QCOMPARE(*result->excess_kurtosis, -1.2);
    const auto cancellation = DescriptiveStatistics::calculate({1.0e20, 1, -1.0e20});
    QVERIFY(cancellation);
    QCOMPARE(cancellation->sum, 1.0);
    const auto mixed = DescriptiveStatistics::calculate({1.0e200, 1.0e-200, -1.0e200});
    QVERIFY(mixed);
    QCOMPARE(mixed->sum / 1.0e-200, 1.0);
    QCOMPARE(mixed->mean / 1.0e-200, 1.0 / 3.0);
    const auto single = DescriptiveStatistics::calculate({42.0});
    QVERIFY(single && !single->sample_standard_deviation);
    QVERIFY(std::isnan(single->variance));
}

void DescriptiveStatisticsTest::standardizedMomentsSurviveScaleChanges()
{
    for (const double unit : {1.0e-200, 1.0, 1.0e200}) {
        const auto result = DescriptiveStatistics::calculate({-unit, unit, -unit, unit});
        QVERIFY(result && result->sample_standard_deviation && result->standard_error_of_mean);
        QVERIFY(result->skewness && result->excess_kurtosis);
        QCOMPARE(*result->sample_standard_deviation / unit, std::sqrt(4.0 / 3.0));
        QCOMPARE(*result->standard_error_of_mean / unit, std::sqrt(1.0 / 3.0));
        QCOMPARE(*result->excess_kurtosis, -6.0);
        if (unit != 1.0) {
            QVERIFY(std::isnan(result->variance));
        }
    }
    const auto opposite = DescriptiveStatistics::calculate({-1.0e308, 1.0e308});
    QVERIFY(opposite);
    QCOMPARE(opposite->median, 0.0);
}

void DescriptiveStatisticsTest::rejectsEmptyInput()
{
    QVERIFY(!DescriptiveStatistics::calculate({}).has_value());
}

QTEST_APPLESS_MAIN(DescriptiveStatisticsTest)

#include "descriptive_statistics_test.moc"
