#include "domain/statistics/best_subsets_regression.h"
#include "application/analysis_service.h"
#include "domain/statistics/regression.h"
#include <cmath>

#include <QtTest/QtTest>

#include <algorithm>
#include <string>
#include <vector>

class RegressionOutputTest final : public QObject {
    Q_OBJECT

private slots:
    void distinguishesExactFitFromWeakSignal()
    {
        using datalab::domain::statistics::fit_linear_regression;
        const std::vector<std::vector<double>> x{{-1}, {1}, {-1}, {1}};
        const auto exact = fit_linear_regression({-1, 1, -1, 1}, x);
        QCOMPARE(exact.error_sum_of_squares, 0.0);
        QVERIFY(!exact.model_p_value && !exact.coefficients.at(1).p_value);
        QVERIFY(!exact.anova_effects.at(0).p_value && !exact.anova_effects.at(0).f_statistic);
        QCOMPARE(exact.diagnostics_summary.durbin_watson_decision, std::string("not_computed"));
        QVERIFY(!std::isfinite(exact.durbin_watson));
        const double delta = std::ldexp(1.0, -28);
        const auto weak = fit_linear_regression({-1-delta, -1+delta, 1-delta, 1+delta}, x);
        QVERIFY(std::abs(weak.r_squared / (delta * delta) - 1.0) < 1e-6);
        QCOMPARE(weak.regression_sum_of_squares, *weak.anova_effects.at(0).sequential_sum_of_squares);
        QVERIFY(weak.f_statistic > 0 && weak.model_p_value);
        const auto almost = fit_linear_regression({-1-delta, 1-delta, -1+delta, 1+delta}, x);
        QVERIFY(almost.error_sum_of_squares > 0 && almost.model_p_value);
        datalab::domain::DataTable table;
        table.columns = {"Y", "X"};
        table.rows = {{"-1", "-1"}, {"1", "1"}, {"-1", "-1"}, {"1", "1"}};
        datalab::domain::AnalysisConfiguration config;
        config.variable_columns = {0, 1};
        const auto page = datalab::application::AnalysisService::regression(table, config);
        QVERIFY(page.tables.size() >= 4);
        QCOMPARE(page.tables[0].rows.at(0).at(5), std::string("*"));
        QCOMPARE(page.tables[2].rows.at(1).at(4), std::string("*"));
        QCOMPARE(page.tables[3].rows.at(0).back(), std::string("*"));
        QVERIFY(page.facts.regression && !page.facts.regression->durbin_watson);
        table.rows = {{"5", "1"}, {"5", "2"}, {"5", "3"}, {"5", "4"}};
        const auto flat = datalab::application::AnalysisService::regression(table, config);
        QVERIFY(flat.facts.regression && !flat.facts.regression->r_squared);
        QVERIFY(!flat.facts.regression->durbin_watson);
    }

    void scaledCollinearityAndEffects()
    {
        using datalab::domain::statistics::fit_linear_regression;
        std::vector<std::vector<double>> x;
        std::vector<double> y;
        for (unsigned i = 0; i < 8; ++i) {
            const double a = (i & 1) ? 1 : -1;
            const double b = (i & 2) ? 1 : -1;
            const double c = (i & 4) ? 1 : -1;
            x.push_back({a, 3 * a + b});
            y.push_back(7 - 3 * a - 2 * b + 0.25 * c);
        }
        for (const int exponent : {0, -320, 320}) {
            auto scaled = x;
            for (auto& row : scaled) {
                row[0] = std::ldexp(64 + row[0], exponent);
                row[1] = std::ldexp(row[1], -exponent);
            }
            const auto result = fit_linear_regression(y, scaled, {"Gauge", "Copy"});
            QVERIFY(result.standardized_condition_number);
            QVERIFY(std::abs(*result.standardized_condition_number - 3 - std::sqrt(10.0)) < 1e-10);
            QCOMPARE(result.coefficients.size(), std::size_t{3});
            QVERIFY(!result.coefficients[0].vif);
            for (std::size_t j : {1u, 2u}) {
                QVERIFY(result.coefficients[j].vif);
                QVERIFY(std::abs(*result.coefficients[j].vif - 10.0) < 1e-10);
            }
            QCOMPARE(result.anova_effects.size(), std::size_t{2});
            const auto& a = result.anova_effects[0];
            const auto& b = result.anova_effects[1];
            QVERIFY(a.sequential_sum_of_squares && a.adjusted_sum_of_squares);
            QVERIFY(b.sequential_sum_of_squares && b.adjusted_sum_of_squares);
            QVERIFY(std::abs(*a.sequential_sum_of_squares - 72) < 1e-10);
            QVERIFY(std::abs(*a.adjusted_sum_of_squares - 7.2) < 1e-10);
            QVERIFY(std::abs(*b.sequential_sum_of_squares - 32) < 1e-10);
            QVERIFY(std::abs(*b.adjusted_sum_of_squares - 32) < 1e-10);
        }
        for (auto& row : x) {
            row[1] = row[0] + std::ldexp(row[1] - 3 * row[0], -18);
        }
        const auto close = fit_linear_regression(y, x);
        QVERIFY(close.standardized_condition_number && close.coefficients[1].vif);
        QVERIFY(std::abs(*close.coefficients[1].vif / (std::ldexp(1.0, 36) + 1) - 1) < 1e-8);
        for (auto& row : x) {
            row.push_back(row[0] - 2 * row[1]);
        }
        const auto bad = fit_linear_regression(y, x, {"A", "B", "Duplicate"});
        QVERIFY(bad.coefficients.empty() && !bad.standardized_condition_number);
        QVERIFY(std::any_of(bad.diagnostics.begin(), bad.diagnostics.end(), [](const auto& d) {
            return d.code == "rank_deficient_design" && d.message.find("Duplicate") != std::string::npos;
        }));
    }

    void pressUsesLeaveOneOutAndRejectsUnitLeverage()
    {
        using datalab::domain::statistics::fit_linear_regression;
        // y=x²: fitted mean 2, leverages .6, .3, .2, .3, .6.
        const auto fit = fit_linear_regression({4, 1, 0, 1, 4},
                                               {{-2}, {-1}, {0}, {1}, {2}}, {"X"});
        const double expected = 50.0 + 2.0 / 0.49 + 6.25;
        QVERIFY(std::abs(fit.press - expected) < 1.0e-9);
        QVERIFY(std::abs(fit.predicted_r_squared - (1.0 - expected / 14.0)) < 1.0e-9);

        const auto singular = fit_linear_regression({1, 2, 3, 6}, {{0}, {0}, {0}, {1}}, {"X"});
        QVERIFY(!std::isfinite(singular.press));
        QVERIFY(!std::isfinite(singular.predicted_r_squared));
        QVERIFY(std::any_of(singular.diagnostics.begin(), singular.diagnostics.end(),
            [](const auto& message) { return message.code == "press_not_estimable"; }));
    }

    void regressionCountsIncompleteRowsOnlyOnce()
    {
        datalab::domain::DataTable table;
        table.columns = {"Y", "X"};
        table.rows = {{"1", "1"}, {"*", ""}, {"3", "2"}, {"2", "3"}, {"4", "4"}, {"", ""}};
        datalab::domain::AnalysisConfiguration config;
        config.variable_columns = {0, 1};
        config.excluded_rows = {5};
        const auto page = datalab::application::AnalysisService::regression(table, config);
        QCOMPARE(page.method_metadata.valid_count, std::size_t{4});
        QCOMPARE(page.method_metadata.missing_count, std::size_t{1});
        config.variable_columns = {0, 0};
        QVERIFY(datalab::application::AnalysisService::regression(table, config).tables.empty());
    }

    void subsetsPreserveExplicitExclusionsAndRejectInvalidConfidence()
    {
        datalab::domain::DataTable table;
        table.columns = {"Y", "X"};
        table.rows = {{"1", "1 "}, {"2", "2"}, {"4", "3"}, {"3", "4"}, {"*", ""}};
        datalab::domain::AnalysisConfiguration config;
        config.best_subsets_regression.response_column = 0;
        config.best_subsets_regression.predictor_columns = {1};
        config.excluded_rows = {4};
        const auto valid = datalab::application::AnalysisService::best_subsets_regression(table, config);
        QVERIFY(valid.facts.best_subsets_regression.has_value());
        QCOMPARE(valid.facts.best_subsets_regression->n, std::size_t{4});
        QVERIFY(std::none_of(valid.diagnostics.begin(), valid.diagnostics.end(),
            [](const auto& message) { return message.code == "missing_values"; }));
        config.inference.confidence_level = 0.0;
        const auto invalid = datalab::application::AnalysisService::best_subsets_regression(table, config);
        QVERIFY(!invalid.facts.best_subsets_regression && invalid.tables.empty());
        QVERIFY(std::any_of(invalid.diagnostics.begin(), invalid.diagnostics.end(),
            [](const auto& message) { return message.code == "best_subsets_invalid_data"; }));
    }

    void subsetsRequireEstimableFitsAndFullModelVariance()
    {
        using datalab::domain::statistics::fit_best_subsets_regression;
        const std::vector<double> y{2.5, 3.5, 5.5, 8.5};
        const auto orthogonal = fit_best_subsets_regression(
            y, {{-1, -1}, {-1, 1}, {1, -1}, {1, 1}}, {"A", "B"});
        QCOMPARE(orthogonal.model_summaries.size(), std::size_t{2});
        QVERIFY(orthogonal.full_model_mse && std::abs(*orthogonal.full_model_mse - 1.0) < 1e-10);
        QVERIFY(std::abs(orthogonal.model_summaries[0].mallows_cp - 5.0) < 1e-10);
        QVERIFY(std::abs(orthogonal.model_summaries[1].mallows_cp - 3.0) < 1e-10);

        const auto singular = fit_best_subsets_regression(
            y, {{1, 2}, {2, 4}, {3, 6}, {4, 8}}, {"A", "2A"}, 1, 2, 2);
        QVERIFY(!singular.full_model_mse);
        QCOMPARE(singular.model_summaries.size(), std::size_t{2});
        for (const auto& model : singular.model_summaries) {
            QCOMPARE(model.predictor_count, std::size_t{1});
            QVERIFY(!std::isfinite(model.mallows_cp));
        }
        const auto ragged = fit_best_subsets_regression(
            y, {{1, 2}, {2}, {3, 6}, {4, 8}}, {"A", "B"});
        QVERIFY(!ragged.best_overall && ragged.model_summaries.empty());
    }

    void buildsStructuredRegressionContract();
    void classifiesDurbinWatsonZones();
    void buildsResidualPlotPerPredictor();
    void omitsUnusualObservationsWhenNoneFlagged();
    void buildsUnusualObservationsTableForLargeResidual();
    void buildsFittedLineBandsForSinglePredictor();
    void omitsFittedLineWhenMultiplePredictors();
};

void RegressionOutputTest::buildsStructuredRegressionContract()
{
    datalab::domain::DataTable table;
    table.columns = {"Temperature", "Pressure", "Response"};
    table.rows = {
        {"20", "2.1", "12.1"},
        {"22", "2.4", "13.4"},
        {"24", "", "14.2"},
        {"26", "3.0", "15.8"},
        {"28", "3.4", "17.1"},
        {"30", "3.7", "18.5"}};

    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {2, 0, 1};
    configuration.inference.confidence_level = 0.95;

    const datalab::domain::OutputPage page =
        datalab::application::AnalysisService::regression(table, configuration);

    QCOMPARE(page.method_name, std::string{"Linear Regression"});
    QCOMPARE(page.tables.size(), std::size_t{8});
    QCOMPARE(page.tables[0].title, std::string{"模型摘要"});
    QCOMPARE(page.tables[0].headers.back(), std::string{"标准化条件数"});
    QVERIFY(std::stod(page.tables[0].rows.front().back()) >= 1.0);
    QCOMPARE(page.tables[2].headers.back(), std::string{"容差 1/VIF"});
    QVERIFY(page.tables[2].rows.front().back().empty());
    for (std::size_t i = 1; i < page.tables[2].rows.size(); ++i) {
        const auto& row = page.tables[2].rows[i];
        QVERIFY(std::abs(std::stod(row[6]) * std::stod(row.back()) - 1.0) < 2e-5);
    }
    QCOMPARE(page.tables[1].title, std::string{"Durbin-Watson"});
    QCOMPARE(page.tables[3].title, std::string{"回归方差分析"});
    QCOMPARE(page.tables[4].title, std::string{"假设检查"});
    QCOMPARE(page.tables[5].title, std::string{"拟合与诊断"});
    QCOMPARE(page.tables[6].title, std::string{"异常观测"});
    QCOMPARE(page.tables[7].title, std::string{"规则证据"});
    QVERIFY(!page.tables[7].rows.empty());
    QVERIFY(page.parameter_summary.find("响应 = Response") != std::string::npos);
    QVERIFY(page.parameter_summary.find("预测变量 = Temperature, Pressure") != std::string::npos);
    QVERIFY(page.parameter_summary.find("有效观测 = 5") != std::string::npos);
    QVERIFY(page.facts.regression.has_value());
    QVERIFY(page.facts.regression->durbin_watson.has_value());
    QCOMPARE(page.facts.regression->durbin_watson_decision, std::string{"not_computed"});
    QCOMPARE(page.facts.regression->assumptions.size(), std::size_t{3});
    QVERIFY(page.method_metadata.parameters.find("Response") != std::string::npos);
    QCOMPARE(page.method_metadata.source_rows,
             (std::vector<datalab::domain::RowId>{0, 1, 3, 4, 5}));

    QVERIFY(std::any_of(
        page.diagnostics.cbegin(), page.diagnostics.cend(),
        [](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.code == "missing_values";
        }));
    QVERIFY(std::any_of(
        page.diagnostics.cbegin(), page.diagnostics.cend(),
        [](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.code == "durbin_watson_bounds_unavailable";
        }));
    QCOMPARE(page.tables[4].headers,
             (std::vector<std::string>{"检查项", "状态", "统计量", "P-Value", "说明"}));
    QCOMPARE(page.tables[4].rows[0][0], std::string{"residual_normality"});
    QCOMPARE(page.tables[5].headers[2], std::string{"响应"});
    QCOMPARE(page.tables[5].headers[7], std::string{"学生化残差"});
    QCOMPARE(page.tables[5].rows.size(), std::size_t{5});
    QCOMPARE(page.tables[5].row_ids, (std::vector<datalab::domain::RowId>{0, 1, 3, 4, 5}));
    QCOMPARE(page.tables[6].row_ids.size(), page.tables[6].rows.size());
    QCOMPARE(page.tables[5].rows.front()[1], std::string{"1"});
    QCOMPARE(page.tables[5].rows.front()[2], std::string{"12.1"});
    // The fourth source row has high influence in this small sample.
    QVERIFY(std::any_of(page.tables[6].rows.begin(), page.tables[6].rows.end(),
        [](const auto& row) {
            return row.size() == 10 && row[1] == "4" && row.back().find('I') != std::string::npos;
        }));
}

void RegressionOutputTest::classifiesDurbinWatsonZones()
{
    // # source: formula_reference — n=20, k'=1 → dL=1.20, dU=1.41
    // Five copies of (+1,-1,-1,+1) have zero intercept and slope
    // projections. There are ten jumps of size 2, hence DW = 40/20.
    datalab::domain::DataTable table;
    table.columns = {"X", "Y"};
    const double noise[] = {1.0, -1.0, -1.0, 1.0};
    for (int index = 0; index < 20; ++index) {
        const double x = static_cast<double>(index + 1);
        table.rows.push_back({
            std::to_string(x),
            std::to_string(2.0 * x + 1.0 + noise[index % 4])});
    }
    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {1, 0};
    auto page = datalab::application::AnalysisService::regression(table, configuration);
    QVERIFY(page.facts.regression.has_value());
    QVERIFY(page.facts.regression->durbin_watson_dl.has_value());
    QVERIFY(page.facts.regression->durbin_watson_du.has_value());
    QVERIFY(std::abs(*page.facts.regression->durbin_watson_dl - 1.20) < 1.0e-9);
    QVERIFY(std::abs(*page.facts.regression->durbin_watson_du - 1.41) < 1.0e-9);
    QCOMPARE(page.facts.regression->durbin_watson_decision, std::string{"no_evidence"});
    QVERIFY(page.facts.regression->durbin_watson.has_value());
    QVERIFY(std::abs(*page.facts.regression->durbin_watson - 2.0) < 1.0e-9);
    QVERIFY(*page.facts.regression->durbin_watson > 1.41);
    QVERIFY(*page.facts.regression->durbin_watson < 4.0 - 1.41);
    QVERIFY(std::none_of(
        page.diagnostics.cbegin(), page.diagnostics.cend(),
        [](const datalab::domain::DiagnosticMessage& diagnostic) {
            return diagnostic.message.find("1.5") != std::string::npos
                || diagnostic.message.find("2.5") != std::string::npos;
        }));
}

void RegressionOutputTest::buildsResidualPlotPerPredictor()
{
    datalab::domain::DataTable table;
    table.columns = {"Temperature", "Pressure", "Response"};
    table.rows = {
        {"20", "2.1", "12.1"},
        {"22", "2.4", "13.4"},
        {"24", "2.8", "14.2"},
        {"26", "3.0", "15.8"},
        {"28", "3.4", "17.1"},
        {"30", "3.7", "18.5"}};

    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {2, 0, 1};

    const datalab::domain::OutputPage page =
        datalab::application::AnalysisService::regression(table, configuration);

    QCOMPARE(page.plots.size(), std::size_t{5});
    QCOMPARE(page.plots[0].title, std::string{"残差与拟合值"});
    QCOMPARE(page.plots[1].title, std::string{"残差与观测顺序"});
    QCOMPARE(page.plots[2].title, std::string{"残差与预测变量 - Temperature"});
    QCOMPARE(page.plots[3].title, std::string{"残差与预测变量 - Pressure"});
    QCOMPARE(page.plots[4].title, std::string{"残差正态概率图"});
    QCOMPARE(page.plots[2].source_rows, page.plots[3].source_rows);
    QCOMPARE(page.plots[2].x_values.size(), std::size_t{6});
    QCOMPARE(page.plots[3].x_values.size(), std::size_t{6});
    QCOMPARE(page.plots[2].x_axis_title, std::string{"Temperature"});
    QCOMPARE(page.plots[3].x_axis_title, std::string{"Pressure"});
}

void RegressionOutputTest::omitsUnusualObservationsWhenNoneFlagged()
{
    datalab::domain::DataTable table;
    table.columns = {"X", "Y"};
    table.rows = {
        {"1", "1.0"}, {"2", "2.0"}, {"3", "3.0"}, {"4", "4.0"}, {"5", "5.0"}};
    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {1, 0};
    const datalab::domain::OutputPage page =
        datalab::application::AnalysisService::regression(table, configuration);
    QVERIFY(page.facts.regression.has_value());
    QVERIFY(std::none_of(
        page.tables.cbegin(), page.tables.cend(),
        [](const datalab::domain::StatisticTable& table) {
            return table.title == "异常观测";
        }));
}

void RegressionOutputTest::buildsUnusualObservationsTableForLargeResidual()
{
    // # source: formula_reference — |standardized residual| > 2 flags R.
    datalab::domain::DataTable table;
    table.columns = {"X", "Y"};
    table.rows = {
        {"1", "1.0"}, {"2", "2.0"}, {"3", "3.0"}, {"4", "4.0"},
        {"5", "5.0"}, {"6", "6.0"}, {"7", "100.0"}};
    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {1, 0};
    const datalab::domain::OutputPage page =
        datalab::application::AnalysisService::regression(table, configuration);
    const auto unusual = std::find_if(
        page.tables.cbegin(), page.tables.cend(),
        [](const datalab::domain::StatisticTable& table) {
            return table.title == "异常观测";
        });
    QVERIFY(unusual != page.tables.cend());
    QCOMPARE(unusual->headers,
             (std::vector<std::string>{
                 "观测", "原始行", "响应", "拟合值", "残差", "标准化残差",
                 "杠杆", "Cook", "DFITS", "标记"}));
    QVERIFY(!unusual->rows.empty());
    for (const auto& row : unusual->rows) {
        QCOMPARE(row.size(), std::size_t{10});
        QVERIFY(row.back().find('R') != std::string::npos
                || row.back().find('X') != std::string::npos
                || row.back().find('I') != std::string::npos);
    }
    const auto last = unusual->rows.back();
    QCOMPARE(last[1], std::string{"7"});
    QCOMPARE(last[2], std::string{"100"});
    QVERIFY(last.back().find('R') != std::string::npos);
    QVERIFY(page.facts.regression.has_value());
}

void RegressionOutputTest::buildsFittedLineBandsForSinglePredictor()
{
    // # source: formula_reference — PI wider than CI; points keep source_row.
    datalab::domain::DataTable table;
    table.columns = {"X", "Y"};
    table.rows = {
        {"1", "1.0"}, {"2", "2.1"}, {"3", "2.9"}, {"4", "4.2"}, {"5", "4.8"}};
    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {1, 0};
    configuration.inference.confidence_level = 0.95;
    const datalab::domain::OutputPage page =
        datalab::application::AnalysisService::regression(table, configuration);
    QVERIFY(!page.plots.empty());
    QCOMPARE(page.plots.front().title, std::string{"拟合线图"});
    QCOMPARE(page.plots.front().source_rows,
             (std::vector<std::size_t>{0, 1, 2, 3, 4}));
    const auto& series = page.plots.front().series;
    QVERIFY(series.size() >= 4);
    QCOMPARE(series[0].role, datalab::domain::PlotSeriesRole::actual);
    QCOMPARE(series[1].role, datalab::domain::PlotSeriesRole::fitted);
    QCOMPARE(series[2].role, datalab::domain::PlotSeriesRole::confidence_band);
    QCOMPARE(series[3].role, datalab::domain::PlotSeriesRole::confidence_band);
    QVERIFY(series[2].label.find("CI") != std::string::npos);
    QVERIFY(series[3].label.find("PI") != std::string::npos);
    QVERIFY(!series[2].lower.empty());
    QCOMPARE(series[2].lower.size(), series[2].upper.size());
    QCOMPARE(series[3].lower.size(), series[3].upper.size());
    const std::size_t mid = series[2].lower.size() / 2;
    const double ci_width = series[2].upper[mid] - series[2].lower[mid];
    const double pi_width = series[3].upper[mid] - series[3].lower[mid];
    QVERIFY(ci_width > 0.0);
    QVERIFY(pi_width > ci_width);
    bool residual_has_zero_line = false;
    for (const auto& plot : page.plots) {
        if (plot.title == "残差与拟合值") {
            QVERIFY(!plot.series.empty());
            QCOMPARE(plot.series.front().values.front(), 0.0);
            residual_has_zero_line = true;
        }
    }
    QVERIFY(residual_has_zero_line);
    QVERIFY(page.facts.regression.has_value());
    // Full SSE = .091. Deleting row 4 yields s²(-4) = (.091 - .23²/.7)/2.
    const auto fit = datalab::domain::statistics::fit_linear_regression(
        {1.0, 2.1, 2.9, 4.2, 4.8}, {{1.0}, {2.0}, {3.0}, {4.0}, {5.0}});
    QCOMPARE(fit.observations.size(), std::size_t{5});
    QVERIFY(std::abs(fit.observations[3].deleted_studentized_residual
                     - 0.23 / std::sqrt(0.0054)) < 1e-8);
    QVERIFY(fit.observations[3].is_outlier);
    QCOMPARE(page.facts.regression->outlier_count, std::size_t{1});
}

void RegressionOutputTest::omitsFittedLineWhenMultiplePredictors()
{
    datalab::domain::DataTable table;
    table.columns = {"Temperature", "Pressure", "Response"};
    table.rows = {
        {"20", "2.1", "12.1"},
        {"22", "2.4", "13.4"},
        {"24", "2.8", "14.2"},
        {"26", "3.0", "15.8"},
        {"28", "3.4", "17.1"},
        {"30", "3.7", "18.5"}};
    datalab::domain::AnalysisConfiguration configuration;
    configuration.variable_columns = {2, 0, 1};
    const datalab::domain::OutputPage page =
        datalab::application::AnalysisService::regression(table, configuration);
    QVERIFY(std::none_of(
        page.plots.cbegin(), page.plots.cend(),
        [](const datalab::domain::PlotSpec& plot) {
            return plot.title == "拟合线图";
        }));
    QCOMPARE(page.plots.front().title, std::string{"残差与拟合值"});
}

QTEST_APPLESS_MAIN(RegressionOutputTest)

#include "regression_output_test.moc"
