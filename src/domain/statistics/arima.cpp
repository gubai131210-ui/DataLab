#include "domain/statistics/arima.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <sstream>

namespace datalab::domain::statistics {
namespace {

constexpr double kNormal95 = 1.959963984540054;
constexpr double kMinimumVariance = std::numeric_limits<double>::min();

void error(ArimaResult& result, const char* code, const char* message)
{
    result.diagnostics.push_back(
        {DiagnosticMessage::Severity::error, code, message});
}

void warning(ArimaResult& result, const char* code, const char* message)
{
    result.diagnostics.push_back(
        {DiagnosticMessage::Severity::warning, code, message});
}

bool finite_series(const std::vector<double>& observations)
{
    return std::all_of(observations.begin(), observations.end(),
                       [](double value) { return std::isfinite(value); });
}

std::size_t minimum_sample_size(ArimaModel model)
{
    switch (model) {
    case ArimaModel::arima_0_1_0:
        return 3;
    case ArimaModel::ar_1:
        return 3;
    case ArimaModel::ma_1:
        return 4;
    }
    return std::numeric_limits<std::size_t>::max();
}

std::size_t minimum_sample_size(const ArimaOrder& order)
{
    return static_cast<std::size_t>(std::max({order.p, order.q, order.d, 1}) + 3);
}

void information_criteria(ArimaResult& result, std::size_t n)
{
    if (result.effective_n == 0) {
        result.effective_n = n;
    }
    result.score_n = n;
    result.score_sse = result.sse;
    if (n < result.effective_n) {
        result.score_sse = 0.0;
        for (std::size_t i = result.residuals.size() - n; i < result.residuals.size(); ++i) {
            const double error = result.residuals[i];
            result.score_sse = std::fma(error, error, result.score_sse);
        }
    }
    // Every fitted model estimates a constant (or drift) and the innovation variance.
    const int parameters = result.order.p + result.order.q + 2;
    const double variance = std::max(result.score_sse / static_cast<double>(n),
                                      kMinimumVariance);
    const double parameter_count_value = static_cast<double>(parameters);
    result.log_likelihood =
        -0.5 * static_cast<double>(n)
        * (std::log(2.0 * std::acos(-1.0)) + 1.0 + std::log(variance));
    result.aic = -2.0 * result.log_likelihood + 2.0 * parameter_count_value;
    result.bic = -2.0 * result.log_likelihood
                 + parameter_count_value * std::log(static_cast<double>(n));
    const double denominator = static_cast<double>(n) - parameter_count_value - 1.0;
    const bool was_available = result.aicc_available;
    result.aicc_available = denominator > 0.0;
    if (result.aicc_available) {
        result.aicc = result.aic
                      + 2.0 * parameter_count_value
                            * (parameter_count_value + 1.0) / denominator;
    } else {
        result.aicc = std::numeric_limits<double>::infinity();
        if (was_available || n == result.effective_n) {
            warning(result, "aicc_unavailable", "有效样本不足以计算 AICc，该项以 * 显示。");
        }
    }
    if (variance == kMinimumVariance
        && (n == result.effective_n || result.sse / static_cast<double>(result.effective_n) > kMinimumVariance)) {
        warning(result, "near_zero_residual_variance",
                "残差平方和接近零，信息准则使用数值下限稳定计算。");
    }
}

// Weights of past innovations in the level of the series, y_t = sum psi_j a_{t-j},
// for the fitted model phi(B) (1 - B)^d y_t = theta(B) a_t. The h-step forecast
// error is a_{t+h} + psi_1 a_{t+h-1} + ... + psi_{h-1} a_{t+1}.
std::vector<double> psi_weights(
    const std::vector<double>& ar_coefficients,
    const std::vector<double>& ma_coefficients,
    int d,
    std::size_t count)
{
    std::vector<double> psi(count, 0.0);
    if (count == 0) {
        return psi;
    }
    psi[0] = 1.0;
    for (std::size_t lead = 1; lead < count; ++lead) {
        double value = lead <= ma_coefficients.size() ? ma_coefficients[lead - 1] : 0.0;
        for (std::size_t lag = 1; lag <= ar_coefficients.size() && lag <= lead; ++lag) {
            value += ar_coefficients[lag - 1] * psi[lead - lag];
        }
        psi[lead] = value;
    }
    // Each order of differencing integrates the innovations once more.
    for (int step = 0; step < d; ++step) {
        for (std::size_t lead = 1; lead < count; ++lead) {
            psi[lead] += psi[lead - 1];
        }
    }
    return psi;
}

void intervals(ArimaResult& result, double innovation_variance)
{
    const std::vector<double> psi = psi_weights(
        result.ar_coefficients, result.ma_coefficients, result.order.d,
        result.forecasts.size());
    double response_norm = 0.0;
    const double sigma = std::sqrt(innovation_variance);
    result.lower.reserve(psi.size());
    result.upper.reserve(psi.size());
    for (std::size_t index = 0; index < result.forecasts.size(); ++index) {
        response_norm = std::hypot(response_norm, psi[index]);
        const double margin = kNormal95 * (sigma * response_norm);
        result.lower.push_back(result.forecasts[index] - margin);
        result.upper.push_back(result.forecasts[index] + margin);
    }
}

std::vector<double> difference_series(const std::vector<double>& observations, int d)
{
    std::vector<double> current = observations;
    for (int step = 0; step < d; ++step) {
        if (current.size() < 2) {
            return {};
        }
        std::vector<double> differenced;
        differenced.reserve(current.size() - 1);
        for (std::size_t index = 1; index < current.size(); ++index) {
            differenced.push_back(current[index] - current[index - 1]);
        }
        current = std::move(differenced);
    }
    return current;
}

std::vector<double> integrate_forecasts(
    const std::vector<double>& last_levels,
    const std::vector<double>& diff_forecasts,
    int d)
{
    if (d <= 0) {
        return diff_forecasts;
    }
    // tails[k] is the latest value of the k-times differenced series; a
    // forecast of the d-th difference has to be accumulated through every
    // lower order, otherwise the trend carried by the first difference is lost
    // when d = 2.
    std::vector<double> tails;
    std::vector<double> current = last_levels;
    for (int level = 0; level < d && !current.empty(); ++level) {
        tails.push_back(current.back());
        current = difference_series(current, 1);
    }
    std::vector<double> forecasts;
    forecasts.reserve(diff_forecasts.size());
    for (const double increment : diff_forecasts) {
        double value = increment;
        for (std::size_t level = tails.size(); level-- > 0;) {
            tails[level] += value;
            value = tails[level];
        }
        forecasts.push_back(value);
    }
    return forecasts;
}

bool fit_ar_ols(
    const std::vector<double>& series,
    int p,
    std::vector<double>& ar_coefficients,
    double& intercept,
    std::vector<double>& residuals,
    double& sse)
{
    // A streaming QR factorization avoids squaring the condition number in X'X.
    // Center and scale first so that a change of measurement units or a large
    // constant offset does not turn the lag columns into numerical duplicates.
    constexpr std::size_t max_lags = 3;
    if (p <= 0 || p > static_cast<int>(max_lags) || series.size() <= static_cast<std::size_t>(p)) {
        return false;
    }
    const std::size_t lags = static_cast<std::size_t>(p);
    const std::size_t columns = lags + 1;
    const double origin = series.front();
    double scale = 0.0;
    for (const double value : series) {
        scale = std::max(scale, std::abs(value - origin));
    }
    if (!(scale > 0.0) || !std::isfinite(scale)) {
        return false;
    }
    const auto scaled = [&](std::size_t i) { return (series[i] - origin) / scale; };
    using Row = std::array<double, max_lags + 2>;
    std::array<Row, max_lags + 1> triangular{};
    for (std::size_t i = lags; i < series.size(); ++i) {
        Row row{};
        row[0] = 1.0;
        for (std::size_t j = 1; j <= lags; ++j) {
            row[j] = scaled(i - j);
        }
        row[columns] = scaled(i);
        for (std::size_t j = 0; j < columns; ++j) {
            if (row[j] == 0.0) {
                continue;
            }
            Row& pivot = triangular[j];
            const double length = std::hypot(pivot[j], row[j]);
            const double cosine = pivot[j] / length;
            const double sine = row[j] / length;
            pivot[j] = length;
            for (std::size_t k = j + 1; k <= columns; ++k) {
                const double previous = pivot[k];
                pivot[k] = cosine * previous + sine * row[k];
                row[k] = cosine * row[k] - sine * previous;
            }
        }
    }
    Row beta{};
    const double tolerance = std::numeric_limits<double>::epsilon()
        * static_cast<double>(series.size()) * triangular[0][0];
    for (std::size_t j = columns; j-- > 0;) {
        if (!(triangular[j][j] > tolerance)) {
            return false;
        }
        double rhs = triangular[j][columns];
        for (std::size_t k = j + 1; k < columns; ++k) {
            rhs -= triangular[j][k] * beta[k];
        }
        beta[j] = rhs / triangular[j][j];
    }
    ar_coefficients.assign(beta.begin() + 1, beta.begin() + columns);
    const double sum = std::accumulate(ar_coefficients.begin(), ar_coefficients.end(), 0.0);
    intercept = std::fma(1.0 - sum, origin, scale * beta[0]);
    residuals.assign(series.size(), 0.0);
    sse = 0.0;
    for (std::size_t i = lags; i < series.size(); ++i) {
        double error = scaled(i) - beta[0];
        for (std::size_t j = 1; j <= lags; ++j) {
            error = std::fma(-beta[j], scaled(i - j), error);
        }
        residuals[i] = scale * error;
        sse = std::fma(residuals[i], residuals[i], sse);
    }
    return std::isfinite(sse) && std::isfinite(intercept);
}

bool fit_ma_grid(
    const std::vector<double>& series,
    int q,
    std::vector<double>& ma_coefficients,
    double& intercept,
    std::vector<double>& residuals,
    double& sse)
{
    if (q <= 0 || series.size() < 3) {
        return false;
    }
    intercept = std::accumulate(series.begin(), series.end(), 0.0)
        / static_cast<double>(series.size());
    double best_sse = std::numeric_limits<double>::infinity();
    std::vector<double> best_theta(static_cast<std::size_t>(q), 0.0);
    if (q == 1) {
        for (int step = -99; step <= 99; ++step) {
            const double theta = static_cast<double>(step) / 100.0;
            double previous_error = 0.0;
            double current_sse = 0.0;
            for (std::size_t index = 1; index < series.size(); ++index) {
                const double residual =
                    series[index] - intercept - theta * previous_error;
                previous_error = residual;
                current_sse += residual * residual;
                if (current_sse >= best_sse) {
                    break;
                }
            }
            if (current_sse < best_sse) {
                best_sse = current_sse;
                best_theta[0] = theta;
            }
        }
    } else {
        return false;
    }
    ma_coefficients = best_theta;
    residuals.assign(series.size(), 0.0);
    sse = 0.0;
    for (std::size_t index = 1; index < series.size(); ++index) {
        residuals[index] = (series[index] - intercept) - ma_coefficients[0] * residuals[index - 1];
        sse += residuals[index] * residuals[index];
    }
    return std::isfinite(sse);
}

void fit_random_walk_with_drift(ArimaResult& result,
                                const std::vector<double>& observations,
                                std::size_t forecast_periods)
{
    const std::size_t n = observations.size() - 1;
    result.drift = (observations.back() - observations.front())
                   / static_cast<double>(n);
    result.fitted.resize(observations.size());
    result.residuals.resize(observations.size());
    result.fitted.front() = observations.front();
    result.residuals.front() = 0.0;
    for (std::size_t index = 1; index < observations.size(); ++index) {
        result.fitted[index] = observations[index - 1] + result.drift;
        result.residuals[index] =
            (observations[index] - observations[index - 1]) - result.drift;
        result.sse += result.residuals[index] * result.residuals[index];
    }
    result.forecasts.reserve(forecast_periods);
    for (std::size_t horizon = 1; horizon <= forecast_periods; ++horizon) {
        result.forecasts.push_back(
            observations.back() + static_cast<double>(horizon) * result.drift);
    }
    information_criteria(result, n);
    intervals(result, result.sse / static_cast<double>(n));
}

void fit_ar_one(ArimaResult& result, const std::vector<double>& observations,
                std::size_t forecast_periods)
{
    const std::size_t n = observations.size() - 1;
    if (!fit_ar_ols(observations, 1, result.ar_coefficients, result.intercept,
                    result.residuals, result.sse)) {
        error(result, "ar_fit_failed", "AR(1) 拟合失败。");
        return;
    }
    result.coefficient = result.ar_coefficients.front();
    result.fitted.resize(observations.size());
    result.fitted.front() = observations.front();
    for (std::size_t index = 1; index < observations.size(); ++index) {
        result.fitted[index] = observations[index] - result.residuals[index];
    }
    result.forecasts.reserve(forecast_periods);
    double previous = observations.back();
    for (std::size_t index = 0; index < forecast_periods; ++index) {
        previous = std::fma(result.coefficient, previous, result.intercept);
        result.forecasts.push_back(previous);
    }
    information_criteria(result, n);
    intervals(result, result.sse / static_cast<double>(n));
}

void fit_ma_one(ArimaResult& result, const std::vector<double>& observations,
                std::size_t forecast_periods)
{
    const std::size_t n = observations.size() - 1;
    if (!fit_ma_grid(observations, 1, result.ma_coefficients, result.intercept,
                     result.residuals, result.sse)) {
        error(result, "ma_fit_failed", "MA(1) 拟合失败。");
        return;
    }
    result.coefficient = result.ma_coefficients.front();
    result.fitted.resize(observations.size());
    result.fitted.front() = observations.front();
    for (std::size_t index = 1; index < observations.size(); ++index) {
        result.fitted[index] = result.intercept
            + result.coefficient * result.residuals[index - 1];
    }
    result.forecasts.reserve(forecast_periods);
    result.forecasts.push_back(
        result.intercept + result.coefficient * result.residuals.back());
    for (std::size_t index = 1; index < forecast_periods; ++index) {
        result.forecasts.push_back(result.intercept);
    }
    information_criteria(result, n);
    intervals(result, result.sse / static_cast<double>(n));
}

bool fit_on_differenced_series(
    ArimaResult& result,
    const std::vector<double>& observations,
    const ArimaOrder& order,
    std::size_t forecast_periods)
{
    const std::vector<double> differenced =
        order.d > 0 ? difference_series(observations, order.d) : observations;
    if (differenced.size() < static_cast<std::size_t>(std::max(order.p, order.q) + 3)) {
        error(result, "insufficient_differenced_samples",
              "差分后样本不足以拟合 ARIMA 阶数。");
        return false;
    }
    std::vector<double> diff_forecasts;
    const std::size_t effective_n = differenced.size()
        - static_cast<std::size_t>(std::max(order.p, order.q));
    if (order.p > 0 && order.q == 0) {
        if (effective_n <= static_cast<std::size_t>(order.p + 1)) {
            error(result, "insufficient_differenced_samples",
                  "差分后没有足够的残差自由度估计自回归模型。");
            return false;
        }
        if (!fit_ar_ols(differenced, order.p, result.ar_coefficients, result.intercept,
                        result.residuals, result.sse)) {
            error(result, "ar_fit_failed", "AR 拟合失败或设计矩阵秩亏。");
            return false;
        }
        result.coefficient = result.ar_coefficients.empty() ? 0.0 : result.ar_coefficients.back();
        diff_forecasts.assign(forecast_periods, result.intercept);
        std::vector<double> extended = differenced;
        for (std::size_t horizon = 0; horizon < forecast_periods; ++horizon) {
            double next = result.intercept;
            for (int lag = 1; lag <= order.p; ++lag) {
                const std::size_t index = extended.size() - static_cast<std::size_t>(lag);
                next = std::fma(result.ar_coefficients[static_cast<std::size_t>(lag - 1)],
                                extended[index], next);
            }
            diff_forecasts[horizon] = next;
            extended.push_back(next);
        }
    } else if (order.q > 0 && order.p == 0) {
        if (!fit_ma_grid(differenced, order.q, result.ma_coefficients, result.intercept,
                         result.residuals, result.sse)) {
            error(result, "ma_fit_failed", "MA 拟合失败。");
            return false;
        }
        result.coefficient = result.ma_coefficients.empty() ? 0.0 : result.ma_coefficients.back();
        diff_forecasts.assign(forecast_periods, result.intercept);
        if (!result.residuals.empty()) {
            diff_forecasts[0] = result.intercept + result.coefficient * result.residuals.back();
        }
    } else if (order.p == 0 && order.q == 0) {
        result.intercept = std::accumulate(differenced.begin(), differenced.end(), 0.0)
            / static_cast<double>(differenced.size());
        result.sse = 0.0;
        result.residuals.reserve(differenced.size());
        for (const double value : differenced) {
            const double residual = value - result.intercept;
            result.residuals.push_back(residual);
            result.sse += residual * residual;
        }
        diff_forecasts.assign(forecast_periods, result.intercept);
    } else {
        error(result, "unsupported_arima_order",
              "当前仅支持 AR(p,d,0) 与 MA(0,d,q) 候选，不含混合 ARMA 阶。");
        return false;
    }
    std::vector<double> last_levels;
    if (order.d > 0) {
        last_levels.push_back(observations[observations.size() - static_cast<std::size_t>(order.d) - 1]);
        for (int step = order.d - 1; step >= 0; --step) {
            last_levels.push_back(observations[observations.size() - static_cast<std::size_t>(step) - 1]);
        }
    }
    result.forecasts = order.d > 0
        ? integrate_forecasts(last_levels, diff_forecasts, order.d)
        : diff_forecasts;
    // One-step fits use observed history. Integrating a difference with that
    // history preserves its one-step error on the original scale.
    result.residuals.insert(result.residuals.begin(), static_cast<std::size_t>(order.d), 0.0);
    result.fitted = observations;
    for (std::size_t index = 0; index < observations.size(); ++index) {
        result.fitted[index] -= result.residuals[index];
    }
    information_criteria(result, effective_n);
    intervals(result, result.sse / static_cast<double>(effective_n));
    return true;
}

bool has_error(const ArimaResult& result)
{
    return std::any_of(result.diagnostics.begin(), result.diagnostics.end(),
                       [](const DiagnosticMessage& message) {
                           return message.severity == DiagnosticMessage::Severity::error;
                       });
}

}  // namespace

std::string arima_order_label(const ArimaOrder& order)
{
    std::ostringstream stream;
    stream << "ARIMA(" << order.p << ',' << order.d << ',' << order.q << ')';
    return stream.str();
}

ArimaResult fit_arima(const std::vector<double>& observations, ArimaModel model,
                      std::size_t forecast_periods)
{
    ArimaResult result;
    result.model = model;
    switch (model) {
    case ArimaModel::arima_0_1_0:
        result.order = {0, 1, 0};
        break;
    case ArimaModel::ar_1:
        result.order = {1, 0, 0};
        break;
    case ArimaModel::ma_1:
        result.order = {0, 0, 1};
        break;
    }
    if (observations.size() < minimum_sample_size(model)) {
        error(result, "insufficient_samples",
              "ARIMA 候选要求更多的有限观测值才能拟合。");
        return result;
    }
    if (forecast_periods == 0) {
        error(result, "invalid_forecast_horizon", "预测期数必须大于零。");
        return result;
    }
    if (!finite_series(observations)) {
        error(result, "non_finite_observation", "观测序列必须全部为有限数值。");
        return result;
    }
    switch (model) {
    case ArimaModel::arima_0_1_0:
        fit_random_walk_with_drift(result, observations, forecast_periods);
        break;
    case ArimaModel::ar_1:
        fit_ar_one(result, observations, forecast_periods);
        break;
    case ArimaModel::ma_1:
        fit_ma_one(result, observations, forecast_periods);
        break;
    }
    if (!std::isfinite(result.sse) || !std::isfinite(result.aic)
        || (result.aicc_available && !std::isfinite(result.aicc)) || !std::isfinite(result.bic)
        || !finite_series(result.fitted) || !finite_series(result.residuals)
        || !finite_series(result.forecasts) || !finite_series(result.lower)
        || !finite_series(result.upper)) {
        error(result, "non_finite_result",
              "模型计算产生了非有限结果，请检查数据尺度后重试。");
    }
    return result;
}

ArimaResult fit_arima_order(
    const std::vector<double>& observations,
    const ArimaOrder& order,
    std::size_t forecast_periods)
{
    ArimaResult result;
    result.order = order;
    if (order.p < 0 || order.d < 0 || order.q < 0 || order.p > 3 || order.d > 2 || order.q > 1) {
        error(result, "unsupported_arima_order", "仅支持 p≤3、q≤1、d≤2 的有限阶 ARIMA。");
        return result;
    }
    if (forecast_periods == 0) {
        error(result, "invalid_forecast_horizon", "预测期数必须大于零。");
        return result;
    }
    if (!finite_series(observations)) {
        error(result, "non_finite_observation", "观测序列必须全部为有限数值。");
        return result;
    }
    if (observations.size() < minimum_sample_size(order)) {
        error(result, "insufficient_samples",
              "ARIMA 候选要求更多的有限观测值才能拟合。");
        return result;
    }
    if (order.p == 0 && order.q == 0 && order.d == 0) {
        error(result, "degenerate_arima_order", "ARIMA(0,0,0) 不在候选网格内。");
        return result;
    }
    if (order.p > 0 && order.q > 0) {
        error(result, "unsupported_arima_order",
              "混合 ARMA 阶尚未纳入 Best ARIMA 网格。");
        return result;
    }
    if (order.p == 1 && order.d == 0 && order.q == 0) {
        result.model = ArimaModel::ar_1;
        fit_ar_one(result, observations, forecast_periods);
    } else if (order.p == 0 && order.d == 0 && order.q == 1) {
        result.model = ArimaModel::ma_1;
        fit_ma_one(result, observations, forecast_periods);
    } else if (order.p == 0 && order.d == 1 && order.q == 0) {
        result.model = ArimaModel::arima_0_1_0;
        fit_random_walk_with_drift(result, observations, forecast_periods);
    } else if (!fit_on_differenced_series(result, observations, order, forecast_periods)) {
        return result;
    }
    if (!std::isfinite(result.sse) || !std::isfinite(result.aic)
        || (result.aicc_available && !std::isfinite(result.aicc)) || !std::isfinite(result.bic)
        || !finite_series(result.fitted) || !finite_series(result.residuals)
        || !finite_series(result.forecasts) || !finite_series(result.lower)
        || !finite_series(result.upper)) {
        error(result, "non_finite_result",
              "模型计算产生了非有限结果，请检查数据尺度后重试。");
    }
    return result;
}

std::vector<ArimaResult> fit_arima_candidates(
    const std::vector<double>& observations,
    std::size_t forecast_periods,
    int max_p,
    int max_q,
    int max_d,
    int min_d,
    bool select_by_aicc)
{
    const int bounded_p = std::clamp(max_p, 0, 3);
    // The conditional moving-average estimator currently fits MA(1) only.
    const int bounded_q = std::clamp(max_q, 0, 1);
    const int bounded_d = std::clamp(max_d, 0, 2);
    std::vector<ArimaResult> candidates;
    for (int d = std::max(0, min_d); d <= bounded_d; ++d) {
        const auto first = candidates.size();
        for (int p = 0; p <= bounded_p; ++p) {
            for (int q = 0; q <= bounded_q; ++q) {
                if (p == 0 && q == 0 && d == 0) {
                    continue;
                }
                if (p > 0 && q > 0) {
                    continue;
                }
                ArimaOrder order{p, d, q};
                ArimaResult candidate =
                    fit_arima_order(observations, order, forecast_periods);
                if (!has_error(candidate)) {
                    candidates.push_back(std::move(candidate));
                }
            }
        }
        // Different lag orders lose different numbers of startup observations.
        // Rank on the same dates so that a unit conversion adds the same term to every IC.
        const auto begin = candidates.begin() + first;
        if (begin == candidates.end()) {
            continue;
        }
        const auto eligible = [](const ArimaResult& fit) { return fit.aicc_available; };
        if (select_by_aicc && std::any_of(begin, candidates.end(), eligible)) {
            // An ineligible high-order fit must not shorten the window for a viable lower order.
            candidates.erase(std::remove_if(begin, candidates.end(),
                [](const ArimaResult& fit) { return !fit.aicc_available; }), candidates.end());
        }
        std::size_t common_n = observations.size();
        for (std::size_t i = first; i < candidates.size(); ++i) {
            common_n = std::min(common_n, candidates[i].effective_n);
        }
        for (std::size_t i = first; i < candidates.size(); ++i) {
            if (candidates[i].effective_n != common_n) {
                information_criteria(candidates[i], common_n);
            }
        }
    }
    return candidates;
}

}  // namespace datalab::domain::statistics
