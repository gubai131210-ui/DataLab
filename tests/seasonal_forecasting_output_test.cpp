#include "application/analysis_service.h"
#include "domain/statistics/arima.h"

#include <QtTest/QtTest>

#include <algorithm>
#include <cmath>
#include <string>

class SeasonalForecastingOutputTest final : public QObject {
    Q_OBJECT

private slots:
    void arimaPreservesSmallChangesOnLargeOffsets();
    void arimaRestoresSecondDifferencesAndCountsParameters();
    void arimaScoresOnlyEstimatedResidualsAndKeepsTime();
    void arimaRejectsMismatchedRowsAndIrregularTime();
    void arimaDoesNotSubstituteAicForAicc();
    void additiveIncludesSeasonalIndexAndForecastFacts();
    void multiplicativeUsesDistinctMethodMetadata();
};

namespace {

datalab::domain::DataTable seasonal_table()
{
    datalab::domain::DataTable table;
    table.columns = {"Demand"};
    table.rows = {
        {"100"}, {"110"}, {"120"}, {"105"},
        {"104"}, {"115"}, {"125"}, {"109"},
        {"108"}, {"119"}, {"129"}, {"113"}};
    return table;
}

bool has_table_title(const datalab::domain::OutputPage& page, const std::string& title)
{
    return std::any_of(page.tables.cbegin(), page.tables.cend(),
                       [&](const datalab::domain::StatisticTable& table) {
                           return table.title == title;
                       });
}

}  // namespace

void SeasonalForecastingOutputTest::additiveIncludesSeasonalIndexAndForecastFacts()
{
    datalab::domain::AnalysisConfiguration configuration;
    configuration.selection.measurement_column = 0;
    configuration.time_series.seasonal_period = 4;
    configuration.time_series.forecast_periods = 3;
    configuration.time_series.seasonal_error_model = "additive";
    configuration.time_series.seasonal_trend_model = "additive";
    const auto page = datalab::application::AnalysisService::seasonal_forecasting(
        seasonal_table(), configuration);
    QVERIFY(has_table_title(page, "季节指数"));
    QVERIFY(has_table_title(page, "拟合与预测明细"));
    QVERIFY(page.facts.forecast.has_value());
    QVERIFY(page.facts.forecast->mape.has_value());
    QCOMPARE(page.method_metadata.estimation_method, std::string{"holt_winters_additive"});
    QCOMPARE(page.method_metadata.parameter_source, std::string{"specified"});
}

void SeasonalForecastingOutputTest::multiplicativeUsesDistinctMethodMetadata()
{
    datalab::domain::AnalysisConfiguration configuration;
    configuration.selection.measurement_column = 0;
    configuration.time_series.seasonal_period = 4;
    configuration.time_series.forecast_periods = 3;
    configuration.time_series.seasonal_error_model = "multiplicative";
    configuration.time_series.seasonal_trend_model = "additive";
    const auto page = datalab::application::AnalysisService::seasonal_forecasting(
        seasonal_table(), configuration);
    QVERIFY(has_table_title(page, "季节指数"));
    QVERIFY(has_table_title(page, "拟合与预测明细"));
    QVERIFY(page.facts.forecast.has_value());
    QVERIFY(page.facts.forecast->mape.has_value());
    QCOMPARE(page.method_metadata.estimation_method, std::string{"holt_winters_multiplicative"});
}

void SeasonalForecastingOutputTest::arimaPreservesSmallChangesOnLargeOffsets()
{
    using namespace datalab::domain::statistics;
    // The centered sums Sxx=58/3 and Sxy=29/3 give phi=1/2.
    const std::vector<double> observations{0, 0, 0, 1, 5, 2, 8};
    for (const double offset : {0.0, 1.0e10}) {
        auto shifted = observations;
        for (double& value : shifted) {
            value += offset;
        }
        const auto result = fit_arima_order(shifted, {1, 0, 0}, 2);
        QCOMPARE(result.forecasts.size(), std::size_t{2});
        QVERIFY(std::abs(result.coefficient - 0.5) < 1.0e-12);
        QVERIFY(std::abs(result.sse - 46.5) < 1.0e-10);
        QVERIFY(std::abs(result.forecasts.front() - offset - 6.0) < 1.0e-5);
        const double width_ratio = (result.upper[1] - result.lower[1])
            / (result.upper[0] - result.lower[0]);
        QVERIFY(std::abs(width_ratio * width_ratio - 1.25) < 1.0e-6);
    }
    auto tiny = observations;
    for (double& value : tiny) {
        value *= 1.0e-9;
    }
    const auto scaled = fit_arima_order(tiny, {1, 0, 0});
    QCOMPARE(scaled.upper.size(), std::size_t{1});
    const double margin = (scaled.upper.front() - scaled.lower.front()) / 2.0;
    QVERIFY(std::abs(margin * 1.0e9 - 1.959963984540054 * std::sqrt(46.5 / 6)) < 1.0e-10);
}

void SeasonalForecastingOutputTest::arimaRestoresSecondDifferencesAndCountsParameters()
{
    using namespace datalab::domain::statistics;
    const auto quadratic = fit_arima_order(
        {1, 4, 9, 16, 25, 36, 49, 64, 81, 100, 121, 144}, {0, 2, 0}, 3);
    QCOMPARE(quadratic.effective_n, std::size_t{10});
    QVERIFY(quadratic.forecasts == std::vector<double>({169, 196, 225}));
    const auto ar = fit_arima_order({3, 7, 4, 9, 5, 11, 6, 14, 11, 19, 13, 17}, {2, 1, 0});
    QCOMPARE(ar.effective_n, std::size_t{9});
    QVERIFY(ar.aicc_available);
    // k=4 (two slopes, intercept and variance), n=9.
    QVERIFY(std::abs(ar.aic + 2 * ar.log_likelihood - 8) < 1.0e-10);
    QVERIFY(std::abs(ar.aicc - ar.aic - 10) < 1.0e-10);
    QVERIFY(std::abs(ar.bic + 2 * ar.log_likelihood - 4 * std::log(9.0)) < 1.0e-10);
}

void SeasonalForecastingOutputTest::arimaScoresOnlyEstimatedResidualsAndKeepsTime()
{
    datalab::domain::DataTable table;
    table.columns = {"Hour", "Value"};
    table.rows = {{"10", "2"}, {"20", "3"}, {"30", "6"}, {"40", "7"}, {"50", "10"}};
    datalab::domain::AnalysisConfiguration config;
    config.time_series.arima_time_column = 0;
    config.time_series.arima_value_column = 1;
    config.time_series.forecast_periods = 2;
    const auto page = datalab::application::AnalysisService::arima(table, config);
    QVERIFY(page.tables.size() >= 3 && !page.tables[1].rows.empty());
    QCOMPARE(page.tables[1].rows.front()[0], std::string("ARIMA(0,1,0)"));
    QCOMPARE(page.tables[2].rows.size(), std::size_t{7});
    QCOMPARE(page.tables[2].rows[0][3], std::string("*"));
    QCOMPARE(page.tables[2].rows[0][4], std::string("*"));
    QCOMPARE(page.tables[2].rows[5][0], std::string("60"));
    QVERIFY(page.facts.forecast && page.facts.forecast->mase && page.facts.forecast->mape);
    QVERIFY(std::abs(*page.facts.forecast->mase - 0.5) < 1.0e-12);
    const double mape = 25 * (1.0 / 3 + 1.0 / 6 + 1.0 / 7 + 1.0 / 10);
    QVERIFY(std::abs(*page.facts.forecast->mape - mape) < 1.0e-12);
    QVERIFY(!page.plots.empty() && page.plots.front().series.size() >= 3);
    const auto& plot = page.plots.front();
    QVERIFY(plot.series[0].x_values == std::vector<double>({10, 20, 30, 40, 50}));
    QVERIFY(plot.series[1].x_values == std::vector<double>({20, 30, 40, 50}));
    QVERIFY(plot.series[2].x_values == std::vector<double>({60, 70}));
    QCOMPARE(plot.values.size(), plot.source_rows.size());
}

void SeasonalForecastingOutputTest::arimaRejectsMismatchedRowsAndIrregularTime()
{
    using datalab::application::AnalysisService;
    datalab::domain::DataTable table;
    table.columns = {"Period", "Value"};
    table.rows = {{"1", "2"}, {"", "3"}, {"3", ""}, {"4", "7"}, {"5", "10"}, {"6", "9"}};
    datalab::domain::AnalysisConfiguration config;
    config.time_series.arima_time_column = 0;
    config.time_series.arima_value_column = 1;
    const auto mismatch = AnalysisService::arima(table, config);
    QVERIFY(mismatch.tables.empty() && !mismatch.diagnostics.empty());
    QVERIFY(mismatch.diagnostics.front().message.find("有效行") != std::string::npos);
    table.rows[1][0] = "2";
    table.rows[2][1] = "6";
    for (const auto* time : {"5", "4", "7"}) {
        table.rows[5][0] = time;
        const auto bad = AnalysisService::arima(table, config);
        QVERIFY(bad.tables.empty() && !bad.diagnostics.empty());
    }
    config.time_series.arima_time_column.reset();
    QVERIFY(!AnalysisService::arima(table, config).tables.empty());
}

void SeasonalForecastingOutputTest::arimaDoesNotSubstituteAicForAicc()
{
    using datalab::application::AnalysisService;
    datalab::domain::DataTable table;
    table.columns = {"Value"};
    table.rows = {{"2"}, {"3"}, {"6"}, {"7"}};
    datalab::domain::AnalysisConfiguration config;
    config.time_series.arima_value_column = 0;
    const auto page = AnalysisService::arima(table, config);
    QVERIFY(page.tables.empty() && !page.diagnostics.empty());
    QVERIFY(page.diagnostics.front().message.find("AICc") != std::string::npos);
    config.time_series.arima_selection_criterion = "aic";
    const auto aic = AnalysisService::arima(table, config);
    QVERIFY(!aic.tables.empty() && !aic.tables.front().rows.empty());
    QCOMPARE(aic.tables.front().rows.front()[3], std::string("*"));
    QVERIFY(!aic.plots.empty() && aic.plots.front().series.size() >= 3);
    QVERIFY(aic.plots.front().series[2].show_points);
    QCOMPARE(aic.plots.front().series[2].values.size(), std::size_t{1});
}

QTEST_APPLESS_MAIN(SeasonalForecastingOutputTest)

#include "seasonal_forecasting_output_test.moc"
