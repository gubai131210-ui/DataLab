#include "domain/statistics/pls_regression.h"
#include "domain/statistics/analysis_cancellation.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace datalab::domain::statistics {
namespace {

constexpr std::size_t kMinPredictors = 2;
constexpr std::size_t kMaxPredictors = 20;
constexpr std::size_t kMinResponses = 2;
constexpr std::size_t kMaxResponses = 4;
constexpr std::size_t kMaxComponents = 10;

// Residual sums of squares below this share of the original data are rounding
// noise left by deflation; a component extracted from them would fit that noise.
constexpr double kExhaustedShare = 1.0e-14;
// Cosine between the X residual and the Y residual below which no covariance
// is left to build another component on.
constexpr double kNoCovarianceCosine = 1.0e-10;

// Row-major: matrix[observation][variable].
using Matrix = std::vector<std::vector<double>>;

void add_diagnostic(std::vector<DiagnosticMessage>& diagnostics,
                    DiagnosticMessage::Severity severity,
                    const char* code,
                    const char* message)
{
    diagnostics.push_back({severity, code, message});
}

void add_error(std::vector<DiagnosticMessage>& diagnostics,
               const char* code,
               const char* message)
{
    add_diagnostic(diagnostics, DiagnosticMessage::Severity::error, code, message);
}

double dot(const std::vector<double>& a, const std::vector<double>& b)
{
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
        sum += a[i] * b[i];
    }
    return sum;
}

double sum_of_squares(const Matrix& matrix)
{
    double sum = 0.0;
    for (const auto& row : matrix) {
        sum += dot(row, row);
    }
    return sum;
}

std::vector<double> times(const Matrix& matrix, const std::vector<double>& vector)
{
    std::vector<double> out(matrix.size(), 0.0);
    for (std::size_t row = 0; row < matrix.size(); ++row) {
        out[row] = dot(matrix[row], vector);
    }
    return out;
}

std::vector<double> transpose_times(const Matrix& matrix, const std::vector<double>& vector)
{
    const std::size_t columns = matrix.empty() ? 0 : matrix.front().size();
    std::vector<double> out(columns, 0.0);
    for (std::size_t row = 0; row < matrix.size(); ++row) {
        for (std::size_t col = 0; col < columns; ++col) {
            out[col] += matrix[row][col] * vector[row];
        }
    }
    return out;
}

struct ColumnScaling {
    std::vector<double> mean;
    std::vector<double> scale;
};

ColumnScaling column_scaling(const Matrix& data)
{
    ColumnScaling scaling;
    const std::size_t rows = data.size();
    const std::size_t columns = data.empty() ? 0 : data.front().size();
    scaling.mean.assign(columns, 0.0);
    scaling.scale.assign(columns, 1.0);
    for (std::size_t col = 0; col < columns; ++col) {
        double sum = 0.0;
        for (std::size_t row = 0; row < rows; ++row) {
            sum += data[row][col];
        }
        scaling.mean[col] = sum / static_cast<double>(rows);
        double squares = 0.0;
        for (std::size_t row = 0; row < rows; ++row) {
            const double centered = data[row][col] - scaling.mean[col];
            squares += centered * centered;
        }
        const double sd = std::sqrt(squares / static_cast<double>(rows > 1 ? rows - 1 : 1));
        // A constant column stays at zero after centring; scale 1 avoids 0/0.
        scaling.scale[col] = sd > 0.0 ? sd : 1.0;
    }
    return scaling;
}

std::vector<double> standardized_row(const std::vector<double>& row, const ColumnScaling& scaling)
{
    std::vector<double> out(row.size(), 0.0);
    for (std::size_t col = 0; col < row.size(); ++col) {
        out[col] = (row[col] - scaling.mean[col]) / scaling.scale[col];
    }
    return out;
}

Matrix standardized(const Matrix& data, const ColumnScaling& scaling)
{
    Matrix out;
    out.reserve(data.size());
    for (const auto& row : data) {
        out.push_back(standardized_row(row, scaling));
    }
    return out;
}

struct PlsComponent {
    std::vector<double> weight;     // unit length, per predictor
    std::vector<double> score;      // per observation
    std::vector<double> y_loading;  // per response, regression of Y residual on the score
};

struct PlsModel {
    Matrix weights;                   // [component][predictor]
    Matrix x_loadings;                // [component][predictor]
    Matrix y_loadings;                // [component][response]
    std::vector<double> x_explained;  // cumulative share of the X sum of squares
};

std::optional<PlsComponent> extract_component(
    const Matrix& x_residual,
    const Matrix& y_residual,
    double tolerance,
    std::size_t max_iterations)
{
    const std::size_t rows = x_residual.size();
    const std::size_t responses = y_residual.front().size();
    const double x_norm = std::sqrt(sum_of_squares(x_residual));

    std::size_t start = 0;
    double largest = -1.0;
    for (std::size_t resp = 0; resp < responses; ++resp) {
        double squares = 0.0;
        for (std::size_t row = 0; row < rows; ++row) {
            squares += y_residual[row][resp] * y_residual[row][resp];
        }
        if (squares > largest) {
            largest = squares;
            start = resp;
        }
    }
    std::vector<double> y_score(rows, 0.0);
    for (std::size_t row = 0; row < rows; ++row) {
        y_score[row] = y_residual[row][start];
    }

    std::optional<PlsComponent> current;
    const std::size_t iterations = std::max<std::size_t>(2, max_iterations);
    for (std::size_t iteration = 0; iteration < iterations; ++iteration) {
        PlsComponent next;
        next.weight = transpose_times(x_residual, y_score);
        const double weight_norm = std::sqrt(dot(next.weight, next.weight));
        const double y_score_norm = std::sqrt(dot(y_score, y_score));
        if (!(weight_norm > kNoCovarianceCosine * x_norm * y_score_norm)) {
            break;
        }
        for (double& value : next.weight) {
            value /= weight_norm;
        }
        next.score = times(x_residual, next.weight);
        const double score_squares = dot(next.score, next.score);
        if (!(score_squares > 0.0)) {
            break;
        }
        next.y_loading = transpose_times(y_residual, next.score);
        for (double& value : next.y_loading) {
            value /= score_squares;
        }
        const double loading_squares = dot(next.y_loading, next.y_loading);
        if (!(loading_squares > 0.0)) {
            break;
        }
        bool converged = false;
        if (current.has_value()) {
            double change = 0.0;
            for (std::size_t row = 0; row < rows; ++row) {
                const double difference = next.score[row] - current->score[row];
                change += difference * difference;
            }
            converged = change <= tolerance * tolerance * score_squares;
        }
        current = std::move(next);
        if (converged) {
            break;
        }
        y_score = times(y_residual, current->y_loading);
        for (double& value : y_score) {
            value /= loading_squares;
        }
    }
    return current;
}

PlsModel nipals(Matrix x_residual,
                Matrix y_residual,
                std::size_t max_components,
                double tolerance,
                std::size_t max_iterations)
{
    PlsModel model;
    const std::size_t rows = x_residual.size();
    if (rows < 2 || x_residual.front().empty() || y_residual.front().empty()) {
        return model;
    }
    const std::size_t predictors = x_residual.front().size();
    const double x_total = sum_of_squares(x_residual);
    const double y_total = sum_of_squares(y_residual);
    const std::size_t limit = std::min(max_components, std::min(rows - 1, predictors));

    for (std::size_t component = 0; component < limit; ++component) {
        if (!(sum_of_squares(x_residual) > kExhaustedShare * x_total)
            || !(sum_of_squares(y_residual) > kExhaustedShare * y_total)) {
            break;
        }
        const std::optional<PlsComponent> extracted =
            extract_component(x_residual, y_residual, tolerance, max_iterations);
        if (!extracted.has_value()) {
            break;
        }
        const double score_squares = dot(extracted->score, extracted->score);
        std::vector<double> x_loading = transpose_times(x_residual, extracted->score);
        for (double& value : x_loading) {
            value /= score_squares;
        }
        for (std::size_t row = 0; row < rows; ++row) {
            for (std::size_t col = 0; col < predictors; ++col) {
                x_residual[row][col] -= extracted->score[row] * x_loading[col];
            }
            for (std::size_t resp = 0; resp < extracted->y_loading.size(); ++resp) {
                y_residual[row][resp] -= extracted->score[row] * extracted->y_loading[resp];
            }
        }
        model.weights.push_back(extracted->weight);
        model.x_loadings.push_back(std::move(x_loading));
        model.y_loadings.push_back(extracted->y_loading);
        model.x_explained.push_back(
            std::clamp(1.0 - sum_of_squares(x_residual) / x_total, 0.0, 1.0));
    }
    return model;
}

// Coefficients on the standardized scale for 1, 2, ... components, each as
// [predictor][response]. Scores come from deflated X, so the weights have to be
// rotated back to the undeflated predictors (B = W (P'W)^-1 C') before they
// can be applied to a new observation.
std::vector<Matrix> coefficients_by_component_count(const PlsModel& model)
{
    std::vector<Matrix> sets;
    if (model.weights.empty()) {
        return sets;
    }
    const std::size_t predictors = model.weights.front().size();
    const std::size_t responses = model.y_loadings.front().size();
    Matrix rotations;
    Matrix cumulative(predictors, std::vector<double>(responses, 0.0));
    for (std::size_t component = 0; component < model.weights.size(); ++component) {
        std::vector<double> rotation = model.weights[component];
        for (std::size_t earlier = 0; earlier < component; ++earlier) {
            const double overlap = dot(model.x_loadings[earlier], model.weights[component]);
            for (std::size_t col = 0; col < predictors; ++col) {
                rotation[col] -= overlap * rotations[earlier][col];
            }
        }
        for (std::size_t col = 0; col < predictors; ++col) {
            for (std::size_t resp = 0; resp < responses; ++resp) {
                cumulative[col][resp] += rotation[col] * model.y_loadings[component][resp];
            }
        }
        rotations.push_back(std::move(rotation));
        sets.push_back(cumulative);
    }
    return sets;
}

std::vector<double> predict_standardized(const std::vector<double>& x_row,
                                         const Matrix& coefficients)
{
    const std::size_t responses = coefficients.empty() ? 0 : coefficients.front().size();
    std::vector<double> prediction(responses, 0.0);
    for (std::size_t col = 0; col < x_row.size(); ++col) {
        for (std::size_t resp = 0; resp < responses; ++resp) {
            prediction[resp] += x_row[col] * coefficients[col][resp];
        }
    }
    return prediction;
}

// Leave-one-out PRESS for 1..max_components components, on the standardized
// response scale of the full data. Centring and scaling are redone inside
// every fold so the held-out row never influences the model that predicts it.
std::vector<double> leave_one_out_press(
    const Matrix& predictors,
    const Matrix& responses,
    const ColumnScaling& full_response_scaling,
    std::size_t max_components,
    const PlsRegressionOptions& options)
{
    const std::size_t rows = predictors.size();
    const std::size_t response_count = responses.front().size();
    std::vector<double> press(max_components, 0.0);
    for (std::size_t hold = 0; hold < rows; ++hold) {
        check_analysis_cancellation();
        Matrix train_x;
        Matrix train_y;
        train_x.reserve(rows - 1);
        train_y.reserve(rows - 1);
        for (std::size_t row = 0; row < rows; ++row) {
            if (row != hold) {
                train_x.push_back(predictors[row]);
                train_y.push_back(responses[row]);
            }
        }
        const ColumnScaling x_scaling = column_scaling(train_x);
        const ColumnScaling y_scaling = column_scaling(train_y);
        const PlsModel model = nipals(
            standardized(train_x, x_scaling), standardized(train_y, y_scaling),
            max_components, options.tolerance, options.max_nipals_iterations);
        const std::vector<Matrix> coefficient_sets = coefficients_by_component_count(model);
        const std::vector<double> held_x = standardized_row(predictors[hold], x_scaling);

        for (std::size_t components = 1; components <= max_components; ++components) {
            // A fold that cannot support this many components predicts with
            // the ones it has; with none it predicts the training mean.
            const std::size_t usable = std::min(components, coefficient_sets.size());
            const std::vector<double> prediction = usable == 0
                ? std::vector<double>(response_count, 0.0)
                : predict_standardized(held_x, coefficient_sets[usable - 1]);
            for (std::size_t resp = 0; resp < response_count; ++resp) {
                const double predicted =
                    y_scaling.mean[resp] + y_scaling.scale[resp] * prediction[resp];
                const double residual = (responses[hold][resp] - predicted)
                    / full_response_scaling.scale[resp];
                press[components - 1] += residual * residual;
            }
        }
    }
    return press;
}

struct PlsFit {
    ColumnScaling x_scaling;
    ColumnScaling y_scaling;
    Matrix selected_coefficients;  // standardized scale, [predictor][response]
};

std::optional<PlsFit> run_pls(const Matrix& predictors,
                              const Matrix& responses,
                              const PlsRegressionOptions& options,
                              PlsRegressionResult& result)
{
    const std::size_t rows = predictors.size();
    const std::size_t predictor_count = predictors.front().size();
    const std::size_t response_count = responses.front().size();

    const std::size_t component_cap = std::min(kMaxComponents, predictor_count);
    const std::size_t max_components = options.max_components == 0
        ? component_cap
        : std::min(options.max_components, component_cap);
    const std::size_t min_components = std::max<std::size_t>(1, options.min_components);
    if (min_components > max_components) {
        add_error(result.diagnostics, "pls_component_range", "成分数范围无效。");
        return std::nullopt;
    }

    PlsFit fit;
    fit.x_scaling = column_scaling(predictors);
    fit.y_scaling = column_scaling(responses);
    const Matrix x = standardized(predictors, fit.x_scaling);
    const Matrix y = standardized(responses, fit.y_scaling);

    const PlsModel model = nipals(
        x, y, max_components, options.tolerance, options.max_nipals_iterations);
    const std::size_t available = model.weights.size();
    if (available < min_components) {
        add_error(result.diagnostics, "pls_no_component",
                  "无法提取所需数量的 PLS 成分：响应为常数，或预测变量与响应之间没有可用的协方差。");
        return std::nullopt;
    }
    if (available < max_components) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::info,
                       "pls_components_exhausted",
                       "可提取的 PLS 成分数少于设定的最大成分数（X 或 Y 的变异已被解释完）；"
                       "模型选择表只列出可提取的成分。");
    }

    const std::vector<Matrix> coefficient_sets = coefficients_by_component_count(model);
    const double total_squares = sum_of_squares(y);

    // Each fold fits on rows - 1 observations, which supports at most rows - 2 components.
    const std::size_t cross_validated_limit =
        options.use_cross_validation ? std::min(available, rows - 2) : 0;
    const std::vector<double> press = cross_validated_limit >= min_components
        ? leave_one_out_press(predictors, responses, fit.y_scaling,
                              cross_validated_limit, options)
        : std::vector<double>{};
    // A single response is reported in its own units; several responses are
    // pooled on the standardized scale because their units differ.
    const double press_unit = response_count == 1
        ? fit.y_scaling.scale.front() * fit.y_scaling.scale.front()
        : 1.0;

    std::optional<std::size_t> best_index;
    for (std::size_t components = min_components; components <= available; ++components) {
        PlsComponentSummary summary;
        summary.component_count = components;
        double residual_squares = 0.0;
        for (std::size_t row = 0; row < rows; ++row) {
            const std::vector<double> prediction =
                predict_standardized(x[row], coefficient_sets[components - 1]);
            for (std::size_t resp = 0; resp < response_count; ++resp) {
                const double residual = y[row][resp] - prediction[resp];
                residual_squares += residual * residual;
            }
        }
        summary.r_squared = total_squares > 0.0 ? 1.0 - residual_squares / total_squares : 0.0;
        summary.x_variance_explained = model.x_explained[components - 1];
        if (components <= press.size()) {
            summary.press = press[components - 1] * press_unit;
            summary.r_squared_pred = total_squares > 0.0
                ? std::optional<double>(1.0 - press[components - 1] / total_squares)
                : std::nullopt;
            const std::size_t index = result.model_selection.size();
            if (!best_index.has_value()
                || *summary.press < *result.model_selection[*best_index].press) {
                best_index = index;
            }
        }
        result.model_selection.push_back(summary);
    }

    if (!options.use_cross_validation) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::info,
                       "pls_cv_not_requested",
                       "未进行交叉验证：PRESS 与 R-Sq(pred) 不可用，已按可提取的最大成分数拟合。");
    } else if (press.size() < available) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::warning,
                       "pls_cv_unavailable",
                       "留一交叉验证要求 N ≥ 成分数 + 2；观测数不足的成分数其 PRESS 与 "
                       "R-Sq(pred) 显示为 *，不参与成分数选择。");
    }
    if (response_count > 1) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::info,
                       "pls2_pooled_standardized",
                       "多响应：R-Sq、PRESS 与 R-Sq(pred) 按各响应标准化后合并计算。");
    }

    // Without a cross-validated PRESS there is no out-of-sample criterion, so
    // the largest requested model is kept rather than ranking by training fit.
    const std::size_t selected_index =
        best_index.value_or(result.model_selection.size() - 1);
    const PlsComponentSummary& selected = result.model_selection[selected_index];
    result.selected_component_count = selected.component_count;
    result.r_squared = selected.r_squared;
    result.press = selected.press;
    result.r_squared_pred = selected.r_squared_pred;
    fit.selected_coefficients = coefficient_sets[selected.component_count - 1];
    return fit;
}

// Converts standardized coefficients of one response to the original units;
// element 0 is the intercept.
std::vector<double> original_scale_coefficients(const PlsFit& fit, std::size_t response)
{
    const std::size_t predictor_count = fit.x_scaling.mean.size();
    std::vector<double> coefficients(predictor_count + 1, 0.0);
    double intercept = fit.y_scaling.mean[response];
    for (std::size_t col = 0; col < predictor_count; ++col) {
        const double slope = fit.selected_coefficients[col][response]
            * fit.y_scaling.scale[response] / fit.x_scaling.scale[col];
        coefficients[col + 1] = slope;
        intercept -= slope * fit.x_scaling.mean[col];
    }
    coefficients[0] = intercept;
    return coefficients;
}

bool rectangular_and_finite(const Matrix& matrix, std::size_t columns)
{
    return std::all_of(matrix.cbegin(), matrix.cend(), [columns](const auto& row) {
        return row.size() == columns
            && std::all_of(row.cbegin(), row.cend(),
                           [](double value) { return std::isfinite(value); });
    });
}

}  // namespace

PlsRegressionResult fit_pls_regression(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& predictor_labels,
    const PlsRegressionOptions& options,
    const std::vector<std::size_t>& source_rows)
{
    (void)source_rows;
    PlsRegressionResult result;
    result.predictor_labels = predictor_labels;

    if (response.size() < 4 || predictors.size() != response.size()
        || predictors.empty() || predictors.front().size() < kMinPredictors) {
        add_error(result.diagnostics, "pls_invalid",
                  "PLS 需要 ≥4 观测与 2～20 个预测变量。");
        return result;
    }
    const std::size_t p = predictors.front().size();
    if (p > kMaxPredictors || predictor_labels.size() != p) {
        add_error(result.diagnostics, "pls_predictor_count",
                  "预测变量数须在 2～20 且与标签一致。");
        return result;
    }
    Matrix responses;
    responses.reserve(response.size());
    for (double value : response) {
        responses.push_back({value});
    }
    if (!rectangular_and_finite(predictors, p) || !rectangular_and_finite(responses, 1)) {
        add_error(result.diagnostics, "pls_non_finite",
                  "PLS 的响应与预测变量必须全部为有限数值，且每行预测变量个数一致。");
        return result;
    }

    result.observation_count = response.size();
    result.predictor_count = p;
    result.response_count = 1;

    const std::optional<PlsFit> fit = run_pls(predictors, responses, options, result);
    if (!fit.has_value()) {
        return result;
    }
    const std::vector<double> beta = original_scale_coefficients(*fit, 0);
    result.coefficients.push_back({"Constant", beta.front()});
    for (std::size_t col = 0; col < p; ++col) {
        result.coefficients.push_back({predictor_labels[col], beta[col + 1]});
    }
    return result;
}

PlsRegressionResult fit_pls_regression_multi(
    const std::vector<std::vector<double>>& responses,
    const std::vector<std::string>& response_labels,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& predictor_labels,
    const PlsRegressionOptions& options,
    const std::vector<std::size_t>& source_rows)
{
    (void)source_rows;
    PlsRegressionResult result;
    result.predictor_labels = predictor_labels;
    result.algorithm_id = "pls_regression_nipals2";

    const std::size_t m = responses.size();
    if (m < kMinResponses || m > kMaxResponses) {
        add_error(result.diagnostics, "pls_response_count",
                  "PLS2 需要 2～4 个响应列。");
        return result;
    }
    if (response_labels.size() != m) {
        add_error(result.diagnostics, "pls_response_labels",
                  "响应标签数须与响应列数一致。");
        return result;
    }
    const std::size_t n = responses.empty() ? 0 : responses.front().size();
    for (std::size_t resp = 1; resp < m; ++resp) {
        if (responses[resp].size() != n) {
            add_error(result.diagnostics, "pls_response_length",
                      "各响应列长度须一致。");
            return result;
        }
    }
    if (n < 4 || predictors.size() != n || predictors.empty()
        || predictors.front().size() < kMinPredictors) {
        add_error(result.diagnostics, "pls_invalid",
                  "PLS2 需要 ≥4 观测与 2～20 个预测变量。");
        return result;
    }
    const std::size_t p = predictors.front().size();
    if (p > kMaxPredictors || predictor_labels.size() != p) {
        add_error(result.diagnostics, "pls_predictor_count",
                  "预测变量数须在 2～20 且与标签一致。");
        return result;
    }
    Matrix response_rows(n, std::vector<double>(m, 0.0));
    for (std::size_t resp = 0; resp < m; ++resp) {
        for (std::size_t row = 0; row < n; ++row) {
            response_rows[row][resp] = responses[resp][row];
        }
    }
    if (!rectangular_and_finite(predictors, p) || !rectangular_and_finite(response_rows, m)) {
        add_error(result.diagnostics, "pls_non_finite",
                  "PLS 的响应与预测变量必须全部为有限数值，且每行预测变量个数一致。");
        return result;
    }

    result.observation_count = n;
    result.predictor_count = p;
    result.response_count = m;

    const std::optional<PlsFit> fit = run_pls(predictors, response_rows, options, result);
    if (!fit.has_value()) {
        return result;
    }
    for (std::size_t resp = 0; resp < m; ++resp) {
        const std::vector<double> beta = original_scale_coefficients(*fit, resp);
        const std::string prefix = response_labels[resp] + ": ";
        result.coefficients.push_back({prefix + "Constant", beta.front()});
        for (std::size_t col = 0; col < p; ++col) {
            result.coefficients.push_back({prefix + predictor_labels[col], beta[col + 1]});
        }
    }
    return result;
}

}  // namespace datalab::domain::statistics
