#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

// The interactive report materializes each horizon in two tables and multiple plot series.
inline constexpr int kMaxArimaReportPeriods = 10000;

enum class ArimaModel {
    arima_0_1_0,
    ar_1,
    ma_1
};

struct ArimaOrder {
    int p = 0;
    int d = 0;
    int q = 0;
};

struct ArimaResult {
    ArimaModel model = ArimaModel::arima_0_1_0;
    ArimaOrder order;
    double intercept = 0.0;
    double coefficient = 0.0;
    double drift = 0.0;
    double log_likelihood = 0.0;
    double sse = 0.0;
    // Conditional residuals start at observations.size() - effective_n.
    std::size_t effective_n = 0;
    // A candidate grid scores the common suffix at each d. Standalone fits use all residuals.
    std::size_t score_n = 0;
    double score_sse = 0.0;
    bool aicc_available = false;
    double aic = 0.0;
    double aicc = 0.0;
    double bic = 0.0;
    std::vector<double> ar_coefficients;
    std::vector<double> ma_coefficients;
    std::vector<double> fitted;
    std::vector<double> residuals;
    std::vector<double> forecasts;
    std::vector<double> lower;
    std::vector<double> upper;
    std::vector<DiagnosticMessage> diagnostics;
};

std::string arima_order_label(const ArimaOrder& order);

ArimaResult fit_arima(
    const std::vector<double>& observations,
    ArimaModel model,
    std::size_t forecast_periods = 1);

ArimaResult fit_arima_order(
    const std::vector<double>& observations,
    const ArimaOrder& order,
    std::size_t forecast_periods = 1);

std::vector<ArimaResult> fit_arima_candidates(
    const std::vector<double>& observations,
    std::size_t forecast_periods = 1,
    int max_p = 3,
    int max_q = 3,
    int max_d = 2,
    int min_d = 0,
    bool select_by_aicc = false);

}  // namespace datalab::domain::statistics
