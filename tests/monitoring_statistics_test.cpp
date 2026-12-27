#include "application/monitoring_analysis.h"
#include "application/monitoring_report.h"
#include "domain/statistics/mean_shift.h"
#include "domain/statistics/multivariate_control.h"
#include "infrastructure/output_serialization.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QtTest/QtTest>

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

using namespace datalab;
using namespace datalab::application;
using namespace datalab::domain::statistics;

namespace {

const ObservationMatrix corners{{1, 1}, {-1, 1}, {1, -1}, {-1, -1}};

domain::DataTable measurements()
{
    domain::DataTable table;
    table.columns = {"A (mm)", "B (V)"};
    table.rows = {{"1", "1"}, {"-1", "1"}, {"", "1"}, {"1", "-1"},
                  {"-1", "-1"}, {"2", "0"}, {"10", "NA"}, {"10", "10"}};
    return table;
}

domain::AnalysisConfiguration history_settings()
{
    domain::AnalysisConfiguration c;
    c.variable_columns = {0, 1};
    c.historical_t2.history_end = 5;
    c.historical_t2.label = "A-01";
    c.historical_t2.alpha = 0.05;
    return c;
}

double exact_cost(const std::vector<double>& x, std::size_t length, double penalty)
{
    // Independent full search: direct residuals, no pruning and no prefix moments.
    std::vector<double> dp(x.size() + 1, std::numeric_limits<double>::infinity());
    dp[0] = 0;
    for (std::size_t i = length; i <= x.size(); ++i) {
        for (std::size_t j = 0; j + length <= i; ++j) {
            if (!std::isfinite(dp[j])) continue;
            double mean = 0, sse = 0;
            for (auto k = j; k < i; ++k) mean += x[k];
            mean /= (i - j);
            for (auto k = j; k < i; ++k) sse += (x[k] - mean) * (x[k] - mean);
            dp[i] = std::min(dp[i], dp[j] + sse + (j == 0 ? 0 : penalty));
        }
    }
    return dp.back();
}

domain::OutputPage round_trip(const domain::OutputPage& page)
{
    const auto bytes = QJsonDocument(infrastructure::output_page_to_json(page)).toJson();
    return infrastructure::output_page_from_json(QJsonDocument::fromJson(bytes).object());
}

}  // namespace

class MonitoringStatisticsTest final : public QObject {
    Q_OBJECT
private slots:
    void shortenedMonitoringTablesPreserveImportantRows()
    {
        auto t = measurements();
        t.rows.resize(5);
        for (int i = 0; i < 500; ++i)
            t.rows.push_back({i == 455 ? "100" : i > 400 ? "15" : "0", "0"});
        const auto page = historical_t2_page(t, history_settings());
        QVERIFY(page.facts.historical_t2);
        QCOMPARE(page.facts.historical_t2->alarm_count, 99u);
        const auto& scores = page.tables.back();
        const auto compact = monitoring_preview(page, scores, 3);
        QVERIFY(compact);
        QCOMPARE(compact->rows.size(), 3u);
        QCOMPARE(compact->rows[0], scores.rows[401]);
        QCOMPARE(compact->rows[1], scores.rows[402]);
        QCOMPARE(compact->rows[2], scores.rows[455]);
        QCOMPARE(compact->row_ids[2], scores.row_ids[455]);
        QCOMPARE(compact->footnotes.size(), scores.footnotes.size() + 1);
        const auto one = monitoring_preview(page, scores, 1);
        QVERIFY(one && one->rows.front() == scores.rows[455]);
        QVERIFY(!monitoring_preview(page, scores, 500));
        QVERIFY(!monitoring_preview(page, scores, 0));
        QCOMPARE(scores.rows.size(), 500u);
        auto shift = page;
        shift.facts.historical_t2.reset();
        shift.facts.mean_shift.emplace();
        auto& changes = shift.tables.back();
        changes.title = "变点前后对比";
        const auto ends = monitoring_preview(shift, changes, 4);
        QVERIFY(ends && ends->row_ids.size() == 4);
        QCOMPARE(ends->row_ids.front(), changes.row_ids.front());
        QCOMPARE(ends->row_ids.back(), changes.row_ids.back());
        QCOMPARE(ends->rows.at(2), changes.rows.at(498));
    }

    void fixedParametersAndOneSidedLimit()
    {
        const auto fit = fit_t2_baseline(corners);
        QVERIFY(fit.error.empty());
        const auto result = monitor_t2(fit.model, {{2, 0}, {10, 10}, {0, 0}}, 0.05);
        QVERIFY(result.error.empty());
        // F(2, 2) at 0.95 is exactly 19. Sample variance is 4/3.
        QVERIFY(std::abs(result.upper_limit - 71.25) < 1e-9);
        QCOMPARE(result.scores.size(), 3u);
        QVERIFY(std::abs(result.scores[0] - 3.0) < 1e-12);
        QVERIFY(std::abs(result.scores[1] - 150.0) < 1e-12);
        QCOMPARE(result.scores[2], 0.0);
        QCOMPARE(result.alarms, 1u);
        QCOMPARE(monitor_t2(fit.model, {{2, 0}}, 0.05).scores.front(), result.scores.front());
        QVERIFY(std::abs(hotelling_prediction_limit(25, 8, 0.001) - 70.029432495723) < 1e-9);
    }

    void scaleAndOffset()
    {
        const auto fit = fit_t2_baseline({{1e-16, 1e14}, {-1e-16, 1e14},
                                          {1e-16, -1e14}, {-1e-16, -1e14}});
        QVERIFY(fit.error.empty());
        const auto scores = monitor_t2(fit.model, {{2e-16, 0}, {1e-16, 1e14}});
        QVERIFY(scores.error.empty());
        QVERIFY(std::abs(scores.scores[0] - 3.0) < 1e-12);
        const auto shifted = fit_t2_baseline({{1e12 + 1, -2}, {1e12 + 1, -1}, {1e12, 3}});
        QVERIFY(shifted.error.empty());
        const auto v = monitor_t2(shifted.model, {{1e12 + 1, 0}}, 0.01);
        const auto other = fit_t2_baseline({{1, -2}, {1, -1}, {0, 3}});
        const auto w = monitor_t2(other.model, {{1, 0}}, 0.01);
        QVERIFY(v.error.empty() && w.error.empty());
        QVERIFY(std::abs(v.scores[0] - w.scores[0]) < 1e-10);
        constexpr double high = 4503599627370496.0;
        QCOMPARE(fit_t2_baseline({{high + 1, 1}, {high, 0}, {high + 1, 1}}).error, "baseline_singular");
        QVERIFY(std::isfinite(hotelling_prediction_limit(3, 2, 1e-6)));
    }

    void equalityAtTheLimitAndLargeHistory()
    {
        const auto fit = fit_t2_baseline(corners);
        const auto r = monitor_t2(fit.model, {{2, 1}, {1, 2}, {2 + 1e-10, 1}, {2 - 1e-10, 1}}, 0.5);
        QVERIFY(r.error.empty());
        QCOMPARE(r.upper_limit, 3.75);
        QCOMPARE(r.scores[0], r.upper_limit);
        QCOMPARE(r.scores[1], r.upper_limit);
        QVERIFY(r.scores[2] > r.upper_limit && r.scores[3] < r.upper_limit);
        QCOMPARE(r.alarms, 1u);
        QCOMPARE(monitor_t2(fit.model, {{4, 2}}, .2).alarms, 0u);
        for (double a : {1e-6, .01, .5}) {
            const auto limit = hotelling_prediction_limit(1000000, 2, a);
            const auto survival = std::exp(-499999.0 * std::log1p(limit * 1e6 / (1e12 - 1)));
            QVERIFY(std::abs(survival - a) < 1e-12 * a);
        }
    }

    void rejectsExactCollinearityRegardlessOfOrder()
    {
        for (int power = 3; power <= 17; ++power) {
            for (int weight : {1, 3, 5, 7, 11, 17}) {
                for (int last = 0; last < 3; ++last) {
                    ObservationMatrix rows;
                    for (const auto& x : corners) {
                        const auto a = x[0], b = x[1], c = a + std::ldexp(weight * b, -power);
                        rows.push_back({a, b, c});
                        std::swap(rows.back()[last], rows.back()[2]);
                    }
                    QCOMPARE(fit_t2_baseline(rows).error, "baseline_singular");
                }
            }
        }
        const double tiny = std::numeric_limits<double>::denorm_min() * 100;
        QVERIFY(!fit_t2_baseline({{tiny, tiny}, {-tiny, -tiny}, {tiny, tiny}, {-tiny, -tiny}}).error.empty());
    }

    void signedComponentsAddToPeak()
    {
        const T2Baseline model{100, {0, 0}, {0, 0}, {1, 2}, {{1, 0.8}, {0.8, 1}}};
        const auto result = monitor_t2(model, {{1, 2}, {2, 2}, {0, 0}});
        QVERIFY(result.error.empty());
        QCOMPARE(result.peak_contributions.size(), 2u);
        QVERIFY(std::abs(result.peak_contributions[0] - 20.0 / 3.0) < 1e-12);
        QVERIFY(std::abs(result.peak_contributions[1] + 5.0 / 3.0) < 1e-12);
        QVERIFY(std::abs(result.scores[1] - 5.0) < 1e-12);
        const auto reversed = monitor_t2(model, {{1, 4}});
        QCOMPARE(reversed.peak_contributions[1], result.peak_contributions[0]);
        QCOMPARE(reversed.peak_contributions[0], result.peak_contributions[1]);
    }

    void noScoresForInvalidModels()
    {
        QVERIFY(!fit_t2_baseline({}).error.empty());
        QVERIFY(!fit_t2_baseline({{1, 2}, {3, 4}}).error.empty());
        QVERIFY(!fit_t2_baseline({{1, 2}, {1, 1}, {1, 4}}).error.empty());
        QVERIFY(!fit_t2_baseline({{1, 2}, {1, 1}, {4}}).error.empty());
        QCOMPARE(fit_t2_baseline({{1, 1}, {2, 2}, {3, 3}}).error, "baseline_singular");
        auto model = fit_t2_baseline(corners).model;
        QVERIFY(!monitor_t2(model, {{1, 2}}, 0).error.empty());
        QVERIFY(!monitor_t2(model, {}).error.empty());
        QVERIFY(!monitor_t2(model, {{0, 0}, {1}}).error.empty());
        QVERIFY(!monitor_t2(model, {{1, 2}, {0, NAN}}).error.empty());
        const auto overflow = monitor_t2(model, {{0, 0}, {1e300, 2}});
        QVERIFY(!overflow.error.empty() && overflow.scores.empty());
        model.correlation[0][1] = 0.1;
        QVERIFY(!validate_t2_baseline(model).empty());
        model.correlation[0][1] = model.correlation[1][0] = 1 - 1e-13;
        QVERIFY(!validate_t2_baseline(model).empty());
    }

    void rawCutoffNeverMoves()
    {
        auto table = measurements();
        auto c = history_settings();
        table.rows[5][0] = "  +2\t";
        c.hidden_rows = {7};
        auto page = historical_t2_page(table, c);
        QVERIFY(page.facts.historical_t2);
        const auto f = *page.facts.historical_t2;
        QCOMPARE(f.history_count, 4u);
        QCOMPARE(f.history_skipped, 1u);
        QCOMPARE(f.skipped_count, 1u);
        QCOMPARE(f.first_alarm_row, 8u);
        QCOMPARE(page.plots[0].source_rows, std::vector<std::size_t>({5, 7}));
        QCOMPARE(page.plots[0].x_values, std::vector<double>({6, 8}));
        QCOMPARE(page.tables[2].row_ids, std::vector<domain::RowId>({5, 7}));
        QVERIFY(page.plots[0].lower.empty() && page.plots[0].center.empty());
        auto restored = round_trip(page);
        QVERIFY(restored.facts.historical_t2);
        QCOMPARE(restored.facts.historical_t2->model_id, f.model_id);
        QCOMPARE(restored.configuration.historical_t2.history_end, 5u);
        QCOMPARE(restored.plots[0].upper, page.plots[0].upper);
        table.rows[7] = {"10000", "0"};
        const auto changed = historical_t2_page(table, c);
        QCOMPARE(changed.facts.historical_t2->model_id, f.model_id);
        QCOMPARE(changed.plots[0].values[0], page.plots[0].values[0]);
        c.excluded_rows = {5, 7};
        QVERIFY(historical_t2_page(table, c).plots.empty());
    }

    void savedReferenceRoundTrip()
    {
        const auto reference = build_t2_reference(measurements(), history_settings());
        const auto json = encode_t2_reference(reference);
        QVERIFY(!json.empty() && json.find("source_path") == std::string::npos);
        const auto loaded = decode_t2_reference(json);
        QCOMPARE(loaded.id.size(), 16u);
        QCOMPARE(loaded.id, reference.id);
        QCOMPARE(loaded.model.correlation, reference.model.correlation);
        auto c = history_settings();
        c.historical_t2.model_json = json;
        QVERIFY(historical_t2_page(measurements(), c).plots.empty());
        c.historical_t2.history_end = 0;
        auto current = measurements();
        current.rows = {{"10", "10"}};
        const auto restored = round_trip(historical_t2_page(current, c));
        QCOMPARE(restored.configuration.historical_t2.model_json, json);
        QVERIFY(restored.facts.historical_t2 && restored.facts.historical_t2->imported);
        QCOMPARE(restored.facts.historical_t2->first_alarm_row, 1u);
        std::swap(current.columns[0], current.columns[1]);
        QVERIFY(historical_t2_page(current, c).plots.empty());
        current.columns[0] = current.columns[1];
        QVERIFY(historical_t2_page(current, c).plots.empty());
    }

    void rejectMalformedFile()
    {
        const auto ref = build_t2_reference(measurements(), history_settings());
        auto obj = QJsonDocument::fromJson(QByteArray::fromStdString(encode_t2_reference(ref))).object();
        for (const auto key : {"label", "count", "columns", "version", "means", "correlation", "sha256"}) {
            auto changed = obj;
            changed.remove(key);
            QVERIFY(!decode_t2_reference(QJsonDocument(changed).toJson().toStdString()).error.empty());
        }
        obj["means"] = QJsonArray{12.0, 0.0};
        QCOMPARE(decode_t2_reference(QJsonDocument(obj).toJson().toStdString()).error, "reference_checksum");
        QVERIFY(!decode_t2_reference(std::string(reference_byte_limit + 1, 'X')).error.empty());
        QVERIFY(!decode_t2_reference("[]").error.empty());
        auto invalid = ref;
        invalid.label = "two\nlines";
        QVERIFY(encode_t2_reference(invalid).empty());
    }

    void delayedPruningAndOptimalCost()
    {
        std::mt19937 engine(260327);
        for (int i = 0; i < 1500; ++i) {
            const auto n = 6 + engine() % 40;
            const std::size_t length = 2 + engine() % (n / 2 - 1);
            const double penalty = 0.2 + (engine() % 40) * 0.31;
            std::vector<double> x(n);
            for (auto& v : x) v = static_cast<int>(engine() % 11) - 5;
            const auto r = detect_mean_shifts(x, {length, penalty});
            QVERIFY(r.error.empty());
            QVERIFY(std::abs(exact_cost(x, length, penalty) - r.objective) < 1e-8);
            std::size_t previous = 0;
            for (const auto& s : r.segments) {
                QCOMPARE(s.begin, previous);
                QVERIFY(s.end >= s.begin + length);
                previous = s.end;
            }
            QCOMPARE(previous, n);
        }
    }

    void penalizationAndLimits()
    {
        constexpr double h = 4503599627370496.0;
        const auto fine = detect_mean_shifts({h, h, h, h, h + 1, h, h + 1, h}, {4, 0.1});
        QCOMPARE(fine.segments.size(), 2u);
        QCOMPARE(fine.segments[1].change_from_previous, 0.5);
        std::vector<double> signal(80, 1e12);
        for (auto i = 40; i < 80; ++i) signal[i] += 0.25;
        auto result = detect_mean_shifts(signal, {5, std::nullopt});
        QVERIFY(result.resolution_fallback);
        QCOMPARE(result.segments.size(), 2u);
        QCOMPARE(result.segments[1].begin, 40u);
        QCOMPARE(result.residual_sse, 0.0);
        QCOMPARE(detect_mean_shifts(signal, {5, 2.0}).segments.size(), 1u);
        QCOMPARE(detect_mean_shifts(signal, {5, 1.25}).segments.size(), 1u); // Equal objective.
        const auto stopped = detect_mean_shifts(signal, {5, 0.1, 10});
        QCOMPARE(stopped.error, "shift_budget");
        QVERIFY(stopped.segments.empty());
        QVERIFY(!detect_mean_shifts(signal, {1, 1}).error.empty());
        QVERIFY(!detect_mean_shifts(signal, {41, 1}).error.empty());
        QVERIFY(!detect_mean_shifts(signal, {5, NAN}).error.empty());
        QVERIFY(!detect_mean_shifts(signal, {5, 0}).error.empty());
        QCOMPARE(detect_mean_shifts({-1e308, -1e308, 1e308, 1e308}, {2, 1}).error,
                 "shift_range");
        signal[32] = INFINITY;
        QVERIFY(!detect_mean_shifts(signal).error.empty());
        const auto flat = detect_mean_shifts(std::vector<double>(250000, 0.0));
        QCOMPARE(flat.segments.size(), 1u);
        QCOMPARE(flat.work, 0u);
        QVERIFY(!detect_mean_shifts(std::vector<double>(250001, 0.0)).error.empty());
    }

    void changesUseOriginalRowsAndLabels()
    {
        auto t = measurements();
        t.rows = {{"", "x"}, {"1", "Q"}, {"1", "P"}, {"1", "Z"}, {"3", "A"}, {"3", "B"}, {"3", "C"}};
        t.rows[2][0] = " 1.0\t";
        domain::AnalysisConfiguration c;
        c.mean_shift = {2, 1.0};
        c.selection.time_column = 1;
        c.excluded_rows = {0};
        c.hidden_rows = {4};
        auto page = mean_shift_page(t, c);
        QVERIFY(page.facts.mean_shift);
        QCOMPARE(page.facts.mean_shift->starts, std::vector<std::size_t>{5});
        QCOMPARE(page.tables[0].rows[0].front(), "4");
        QCOMPARE(page.tables[0].rows[0].back(), "A");
        QCOMPARE(page.plots.at(0).source_rows.front(), 1u);
        QCOMPARE(page.plots[0].series[0].x_values, std::vector<double>({2, 4.5, 4.5, 7}));
        auto restored = round_trip(page);
        QVERIFY(restored.facts.mean_shift);
        QCOMPARE(restored.facts.mean_shift->starts, page.facts.mean_shift->starts);
        QCOMPARE(restored.plots[0].series[0].values, page.plots[0].series[0].values);
        QCOMPARE(restored.configuration.mean_shift.penalty.value_or(0.0), 1.0);
        c.excluded_rows.push_back(3);
        auto gap = mean_shift_page(t, c);
        QVERIFY(gap.plots.empty() && !gap.facts.mean_shift);
        QCOMPARE(gap.diagnostics[0].code, "shift_gap");
        QCOMPARE(gap.diagnostics[0].related_rows.front(), 3u);
        c.excluded_rows = {0};
        t.rows[2][0] = "NaN";
        QCOMPARE(mean_shift_page(t, c).diagnostics.front().code, "shift_missing");
    }

    void largeSignalsRespectMinimumAndBudget()
    {
        std::vector<double> x(240000, 3.0);
        std::fill(x.begin() + 80000, x.begin() + 160000, 7.0);
        const auto three = detect_mean_shifts(x, {80000, 1.0});
        QVERIFY(three.error.empty());
        QCOMPARE(three.segments.size(), 3u);
        QCOMPARE(three.segments[1].begin, 80000u);
        QCOMPARE(three.segments[2].begin, 160000u);
        QCOMPARE(three.objective, 2.0);
        std::mt19937 rng(79241);
        for (auto& v : x) v = 1e12 + static_cast<double>(rng() % 513) / 512;
        const auto stable = detect_mean_shifts(x, {10, 50.0});
        QVERIFY(stable.error.empty());
        QCOMPARE(stable.segments.size(), 1u);
        for (std::size_t i = 120000; i < x.size(); ++i) x[i] += 3.0;
        const auto changed = detect_mean_shifts(x, {10, 50.0});
        QVERIFY(changed.error.empty());
        QCOMPARE(changed.segments.size(), 2u);
        QCOMPARE(changed.segments.back().begin, 120000u);
    }

    void lostPenaltyIsNotAValidSegmentation()
    {
        std::vector<double> y{1e11, 0, 1, 1, 1, 1, 5, 5, 5, 5, 5, 5};
        const auto bad = detect_mean_shifts(y, {2, 1.0});
        QCOMPARE(bad.error, "shift_precision");
        QVERIFY(bad.segments.empty());
        QCOMPARE(detect_mean_shifts(y, {2, std::nullopt}).error, "shift_precision");
        y[1] = y.front();
        const auto resolved = detect_mean_shifts(y, {2, 1.0});
        QVERIFY(resolved.error.empty());
        QCOMPARE(resolved.segments.size(), 3u);
        QCOMPARE(resolved.segments[1].begin, 2u);
        QCOMPARE(resolved.segments[2].begin, 6u);
        QCOMPARE(resolved.objective, 2.0);
    }

    void longMinimumLength()
    {
        std::vector<double> x(24000, 1.0);
        std::fill_n(x.begin(), 12000, 0.0);
        for (const std::size_t minimum : {12000, 11999}) {
            const auto result = detect_mean_shifts(x, {minimum, 1.0});
            QCOMPARE(result.work, 24001 - 2 * minimum);
            QCOMPARE(result.segments.size(), 2u);
            QCOMPARE(result.segments.back().begin, 12000u);
            QCOMPARE(result.objective, 1.0);
        }
    }
};

QTEST_APPLESS_MAIN(MonitoringStatisticsTest)
#include "monitoring_statistics_test.moc"
