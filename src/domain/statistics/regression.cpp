#include "domain/statistics/regression.h"

#include "domain/quality_diagnostics.h"
#include "domain/statistics/hypothesis_tests.h"
#include "domain/statistics/model_scale.h"
#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace datalab::domain::statistics {

using datalab::domain::has_diagnostic_code;

namespace {

using Matrix = std::vector<std::vector<double>>;

void add_error(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::error, code, message});
}

void add_warning(
    std::vector<DiagnosticMessage>& diagnostics,
    const char* code,
    const char* message)
{
    diagnostics.push_back({DiagnosticMessage::Severity::warning, code, message});
}

// Savin–White style α=0.05 bounds (with intercept); k' = regressors excluding intercept.
// # source: formula_reference — published-table style grid, not Minitab golden.
struct DwTablePoint {
    int n = 0;
    double dl[5] = {};
    double du[5] = {};
};

constexpr DwTablePoint k_dw_table[] = {
    {15, {1.08, 0.95, 0.82, 0.69, 0.56}, {1.36, 1.54, 1.75, 1.97, 2.21}},
    {20, {1.20, 1.10, 1.00, 0.90, 0.79}, {1.41, 1.54, 1.68, 1.83, 1.99}},
    {25, {1.29, 1.21, 1.12, 1.04, 0.95}, {1.45, 1.55, 1.66, 1.77, 1.89}},
    {30, {1.35, 1.28, 1.21, 1.14, 1.07}, {1.49, 1.57, 1.65, 1.74, 1.83}},
    {40, {1.44, 1.39, 1.34, 1.29, 1.23}, {1.54, 1.60, 1.66, 1.72, 1.79}},
    {50, {1.50, 1.46, 1.42, 1.38, 1.34}, {1.59, 1.63, 1.67, 1.72, 1.77}},
    {60, {1.55, 1.51, 1.48, 1.44, 1.41}, {1.62, 1.65, 1.69, 1.73, 1.77}},
    {80, {1.61, 1.59, 1.56, 1.53, 1.51}, {1.66, 1.69, 1.72, 1.74, 1.77}},
    {100, {1.65, 1.63, 1.61, 1.59, 1.57}, {1.69, 1.72, 1.74, 1.76, 1.78}},
};

bool lookup_dw_bounds(
    const std::size_t n,
    const std::size_t k_prime,
    double& dl,
    double& du)
{
    if (n < 15 || n > 100 || k_prime < 1 || k_prime > 5) {
        return false;
    }
    const std::size_t k_index = k_prime - 1;
    const DwTablePoint* lower = nullptr;
    const DwTablePoint* upper = nullptr;
    for (const DwTablePoint& point : k_dw_table) {
        if (static_cast<std::size_t>(point.n) == n) {
            dl = point.dl[k_index];
            du = point.du[k_index];
            return true;
        }
        if (static_cast<std::size_t>(point.n) < n) {
            lower = &point;
        } else if (upper == nullptr) {
            upper = &point;
            break;
        }
    }
    if (lower == nullptr || upper == nullptr) {
        return false;
    }
    const double t = (static_cast<double>(n) - static_cast<double>(lower->n))
        / (static_cast<double>(upper->n) - static_cast<double>(lower->n));
    dl = lower->dl[k_index] + t * (upper->dl[k_index] - lower->dl[k_index]);
    du = lower->du[k_index] + t * (upper->du[k_index] - lower->du[k_index]);
    return true;
}

std::string classify_durbin_watson(
    const double dw,
    const double dl,
    const double du)
{
    if (dw < dl) {
        return "positive_autocorr";
    }
    if (dw <= du) {
        return "inconclusive";
    }
    if (dw < 4.0 - du) {
        return "no_evidence";
    }
    if (dw <= 4.0 - dl) {
        return "inconclusive_neg";
    }
    return "negative_autocorr";
}

void apply_durbin_watson_critical(
    RegressionResult& result,
    const std::size_t k_prime)
{
    auto& summary = result.diagnostics_summary;
    double dl = 0.0;
    double du = 0.0;
    if (!lookup_dw_bounds(result.observation_count, k_prime, dl, du)) {
        summary.durbin_watson_dl = std::nullopt;
        summary.durbin_watson_du = std::nullopt;
        summary.durbin_watson_decision = "not_computed";
        summary.assumptions.push_back({
            "residual_independence", "not_computed", result.durbin_watson,
            std::nullopt,
            "Durbin-Watson 按输入顺序计算；n 或回归元数超出 α=0.05 界表范围，未给 dL/dU。"});
        add_warning(result.diagnostics, "durbin_watson_bounds_unavailable",
                    "Durbin-Watson 临界界不可用（需要 15≤n≤100 且 1≤k'≤5）。");
        return;
    }
    summary.durbin_watson_dl = dl;
    summary.durbin_watson_du = du;
    summary.durbin_watson_decision =
        classify_durbin_watson(result.durbin_watson, dl, du);
    std::string status = "not_computed";
    if (summary.durbin_watson_decision == "positive_autocorr"
        || summary.durbin_watson_decision == "negative_autocorr") {
        status = "evidence_against";
    } else if (summary.durbin_watson_decision == "no_evidence") {
        status = "no_evidence_against";
    } else {
        status = "not_computed";
    }
    summary.assumptions.push_back({
        "residual_independence", status, result.durbin_watson, std::nullopt,
        "Durbin-Watson 按输入顺序；判定区对照 α=0.05 近似 dL/dU，不能写成已证明无自相关。"});
}

bool invert_matrix(const Matrix& input, Matrix& inverse)
{
    const std::size_t size = input.size();
    inverse.assign(size, std::vector<double>(size, 0.0));
    Matrix augmented(size, std::vector<double>(size * 2, 0.0));
    for (std::size_t row = 0; row < size; ++row) {
        if (input[row].size() != size) {
            return false;
        }
        for (std::size_t column = 0; column < size; ++column) {
            augmented[row][column] = input[row][column];
        }
        augmented[row][size + row] = 1.0;
    }
    for (std::size_t column = 0; column < size; ++column) {
        std::size_t pivot = column;
        for (std::size_t row = column + 1; row < size; ++row) {
            if (std::abs(augmented[row][column])
                > std::abs(augmented[pivot][column])) {
                pivot = row;
            }
        }
        if (std::abs(augmented[pivot][column]) < 1.0e-12) {
            return false;
        }
        std::swap(augmented[pivot], augmented[column]);
        const double divisor = augmented[column][column];
        for (double& value : augmented[column]) {
            value /= divisor;
        }
        for (std::size_t row = 0; row < size; ++row) {
            if (row == column) {
                continue;
            }
            const double factor = augmented[row][column];
            for (std::size_t value = 0; value < size * 2; ++value) {
                augmented[row][value] -= factor * augmented[column][value];
            }
        }
    }
    for (std::size_t row = 0; row < size; ++row) {
        for (std::size_t column = 0; column < size; ++column) {
            inverse[row][column] = augmented[row][size + column];
        }
    }
    return true;
}

double two_sided_p(double statistic, double degrees_of_freedom)
{
    return std::clamp(2.0 * student_t_cdf(
        -std::abs(statistic), degrees_of_freedom), 0.0, 1.0);
}

// x_j = origin_j + 2^e_j z_j, y = origin_y + 2^e_y w.
// Fit in z,w, but return coefficients, (X'X)^-1 and residuals in input units.
struct RegressionUnits {
    detail::ModelScale y;
    std::vector<detail::ModelScale> columns{{0.0, 0.0}}; // intercept
    std::vector<double> scaled_y;

    RegressionUnits(Matrix& design, const std::vector<double>& response)
        : y(response)
    {
        scaled_y.reserve(response.size());
        for (double value : response) {
            scaled_y.push_back(y(value));
        }
        for (std::size_t j = 1; j < design.front().size(); ++j) {
            double low = design.front()[j];
            double high = low;
            for (const auto& row : design) {
                low = std::min(low, row[j]);
                high = std::max(high, row[j]);
            }
            columns.emplace_back(low, high);
            for (auto& row : design) {
                row[j] = columns.back()(row[j]);
            }
        }
    }

    double intercept_weight(std::size_t j) const
    {
        return j == 0 ? 1.0 : columns[j](0.0);
    }

    double intercept(const std::vector<double>& coefficients) const
    {
        detail::CompensatedSum sum;
        for (std::size_t j = 0; j < columns.size(); ++j) {
            sum.add(static_cast<long double>(intercept_weight(j)) * coefficients[j]);
        }
        return static_cast<double>(y.origin + std::ldexp(sum.value(), y.exponent));
    }

    Matrix original_inverse(const Matrix& inverse) const
    {
        // In B inverse B', only the intercept row of B is non-diagonal.
        Matrix out = inverse;
        detail::CompensatedSum diagonal;
        for (std::size_t j = 0; j < columns.size(); ++j) {
            detail::CompensatedSum row;
            for (std::size_t i = 0; i < columns.size(); ++i) {
                row.add(static_cast<long double>(intercept_weight(i)) * inverse[i][j]);
                if (i != 0 && j != 0) {
                    out[i][j] = detail::restore_moment(
                        inverse[i][j], -columns[i].exponent - columns[j].exponent);
                }
            }
            diagonal.add(row.value() * intercept_weight(j));
            out[0][j] = out[j][0] = detail::restore_moment(row.value(), -columns[j].exponent);
        }
        out[0][0] = static_cast<double>(diagonal.value());
        return out;
    }

    void restore_sums(RegressionResult& result) const
    {
        result.total_sum_of_squares = y.square(result.total_sum_of_squares);
        result.error_sum_of_squares = y.square(result.error_sum_of_squares);
        result.regression_sum_of_squares = y.square(result.regression_sum_of_squares);
        result.error_mean_square = y.square(result.error_mean_square);
        result.regression_mean_square = y.square(result.regression_mean_square);
        result.press = y.square(result.press);
        result.residual_standard_deviation = y.distance(result.residual_standard_deviation);
        for (auto& effect : result.anova_effects) {
            for (auto* value : {&effect.sequential_sum_of_squares,
                                &effect.adjusted_sum_of_squares, &effect.mean_square}) {
                if (value->has_value()) {
                    *value = y.square(**value);
                }
            }
        }
    }
};

std::optional<double> regression_rss(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& full_design,
    const std::vector<std::size_t>& predictor_indices)
{
    if (response.empty() || full_design.size() != response.size()) {
        return std::nullopt;
    }
    const std::size_t observation_count = response.size();
    const std::size_t parameter_count = predictor_indices.size() + 1;
    if (observation_count < parameter_count) {
        return std::nullopt;
    }
    Matrix design(observation_count, std::vector<double>(parameter_count, 1.0));
    for (std::size_t row = 0; row < observation_count; ++row) {
        for (std::size_t index = 0; index < predictor_indices.size(); ++index) {
            const std::size_t column = predictor_indices[index] + 1; // skip intercept
            if (column >= full_design[row].size() || !std::isfinite(full_design[row][column])
                || !std::isfinite(response[row])) {
                return std::nullopt;
            }
            design[row][index + 1] = full_design[row][column];
        }
    }
    Matrix q(observation_count, std::vector<double>(parameter_count, 0.0));
    Matrix r(parameter_count, std::vector<double>(parameter_count, 0.0));
    for (std::size_t column = 0; column < parameter_count; ++column) {
        std::vector<double> vector(observation_count, 0.0);
        for (std::size_t row = 0; row < observation_count; ++row) {
            vector[row] = design[row][column];
        }
        for (std::size_t previous = 0; previous < column; ++previous) {
            double projection = 0.0;
            for (std::size_t row = 0; row < observation_count; ++row) {
                projection += q[row][previous] * vector[row];
            }
            r[previous][column] = projection;
            for (std::size_t row = 0; row < observation_count; ++row) {
                vector[row] -= projection * q[row][previous];
            }
        }
        double norm = 0.0;
        for (const double value : vector) {
            norm += value * value;
        }
        norm = std::sqrt(norm);
        if (norm < 1.0e-10) {
            return std::nullopt;
        }
        r[column][column] = norm;
        for (std::size_t row = 0; row < observation_count; ++row) {
            q[row][column] = vector[row] / norm;
        }
    }
    std::vector<double> q_transposed_y(parameter_count, 0.0);
    for (std::size_t column = 0; column < parameter_count; ++column) {
        for (std::size_t row = 0; row < observation_count; ++row) {
            q_transposed_y[column] += q[row][column] * response[row];
        }
    }
    std::vector<double> coefficients(parameter_count, 0.0);
    for (std::size_t index = parameter_count; index-- > 0;) {
        double value = q_transposed_y[index];
        for (std::size_t next = index + 1; next < parameter_count; ++next) {
            value -= r[index][next] * coefficients[next];
        }
        coefficients[index] = value / r[index][index];
    }
    double rss = 0.0;
    for (std::size_t row = 0; row < observation_count; ++row) {
        double fitted = 0.0;
        for (std::size_t column = 0; column < parameter_count; ++column) {
            fitted += design[row][column] * coefficients[column];
        }
        const double residual = response[row] - fitted;
        rss += residual * residual;
    }
    return rss;
}

void populate_regression_anova_effects(
    RegressionResult& result,
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& full_design,
    const std::vector<std::string>& predictor_labels)
{
    if (result.predictor_count == 0 || has_diagnostic_code(
            result.diagnostics, "rank_deficient_design")) {
        return;
    }
    const double error_df = static_cast<double>(
        result.observation_count - result.predictor_count - 1);
    const bool inference_available = error_df > 0.0 && result.error_mean_square > 0.0;
    std::vector<std::size_t> sequential_indices;
    std::optional<double> previous_rss = result.total_sum_of_squares;
    for (std::size_t predictor = 0; predictor < result.predictor_count; ++predictor) {
        sequential_indices.push_back(predictor);
        RegressionAnovaEffect effect;
        effect.term = predictor_labels.empty()
            ? "X" + std::to_string(predictor + 1)
            : predictor_labels[predictor];
        effect.degrees_of_freedom = 1;
        const std::optional<double> current_rss =
            regression_rss(response, full_design, sequential_indices);
        if (!current_rss.has_value() || !previous_rss.has_value()) {
            effect.estimable = false;
            result.anova_effects.push_back(effect);
            add_warning(result.diagnostics, "regression_anova_not_estimable",
                        effect.term + " 的顺序平方和不可估计。");
            continue;
        }
        effect.sequential_sum_of_squares =
            std::max(0.0, *previous_rss - *current_rss);
        previous_rss = current_rss;

        std::vector<std::size_t> reduced_indices;
        for (std::size_t index = 0; index < result.predictor_count; ++index) {
            if (index != predictor) {
                reduced_indices.push_back(index);
            }
        }
        const std::optional<double> reduced_rss =
            regression_rss(response, full_design, reduced_indices);
        if (!reduced_rss.has_value()) {
            effect.estimable = false;
        } else {
            effect.adjusted_sum_of_squares =
                std::max(0.0, *reduced_rss - result.error_sum_of_squares);
            effect.mean_square = *effect.adjusted_sum_of_squares;
            if (inference_available) {
                effect.f_statistic = *effect.mean_square / result.error_mean_square;
                effect.p_value = f_right_tail(*effect.f_statistic, 1.0, error_df);
            }
        }
        result.anova_effects.push_back(effect);
    }
    if (result.predictor_count > 1 && inference_available) {
        add_warning(result.diagnostics, "regression_seq_adj_may_differ",
                    "多预测变量回归应同时查看 Seq SS 与 Adj SS；两者不一致常见于不平衡或共线设计。");
    }
}

}  // namespace

RegressionResult fit_linear_regression(
    const std::vector<double>& response,
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::string>& predictor_labels,
    double confidence_level,
    const std::vector<std::size_t>& source_rows)
{
    RegressionResult result;
    result.evidence.method_version = "2";
    result.evidence.assumption_status = "not_verified";
    result.evidence.confidence_level = confidence_level;
    result.evidence.source_rows = source_rows;
    if (response.size() < 2 || predictors.empty()
        || predictors.size() != response.size()) {
        add_error(result.diagnostics, "invalid_regression_shape",
                  "回归至少需要两个观测、一个响应列和一个预测列。");
        return result;
    }
    if (!std::isfinite(confidence_level)
        || !(confidence_level > 0.0 && confidence_level < 1.0)) {
        add_error(result.diagnostics, "invalid_confidence_level",
                  "置信水平必须为 (0,1) 内的有限数。");
        return result;
    }
    const std::size_t predictor_count = predictors.front().size();
    if (predictor_count == 0
        || (!predictor_labels.empty() && predictor_labels.size() != predictor_count)) {
        add_error(result.diagnostics, "invalid_predictor_count",
                  "预测变量数量和标签数量必须有效且一致。");
        return result;
    }
    for (const auto& row : predictors) {
        if (row.size() != predictor_count) {
            add_error(result.diagnostics, "ragged_predictor_matrix",
                      "每行预测变量必须具有相同列数。");
            return result;
        }
    }
    result.observation_count = response.size();
    result.predictor_count = predictor_count;
    result.confidence_level = confidence_level;
    result.evidence.valid_count = response.size();
    const std::size_t parameter_count = predictor_count + 1;
    if (result.observation_count < parameter_count) {
        add_error(result.diagnostics, "insufficient_data",
                  "回归观测数必须不少于参数个数。");
        return result;
    }
    const bool inference_available = result.observation_count > parameter_count;
    if (!inference_available) {
        add_warning(result.diagnostics, "no_error_degrees_of_freedom",
                    "误差自由度 N-p-1 ≤ 0，不输出 t、F 与 P。");
    }

    Matrix design(result.observation_count,
                  std::vector<double>(parameter_count, 1.0));
    for (std::size_t row = 0; row < result.observation_count; ++row) {
        if (!std::isfinite(response[row])) {
            add_error(result.diagnostics, "invalid_response",
                      "响应变量必须全部为有限数值。");
            return result;
        }
        for (std::size_t column = 0; column < predictor_count; ++column) {
            if (!std::isfinite(predictors[row][column])) {
                add_error(result.diagnostics, "invalid_predictor",
                          "预测变量必须全部为有限数值。");
                return result;
            }
            design[row][column + 1] = predictors[row][column];
        }
        if (predictor_count == 1) {
            result.simple_predictor_values.push_back(predictors[row][0]);
        }
    }

    const RegressionUnits units(design, response);
    Matrix q(result.observation_count,
             std::vector<double>(parameter_count, 0.0));
    Matrix r(parameter_count, std::vector<double>(parameter_count, 0.0));
    for (std::size_t column = 0; column < parameter_count; ++column) {
        std::vector<double> vector(result.observation_count, 0.0);
        for (std::size_t row = 0; row < result.observation_count; ++row) {
            vector[row] = design[row][column];
        }
        for (std::size_t previous = 0; previous < column; ++previous) {
            double projection = 0.0;
            for (std::size_t row = 0; row < result.observation_count; ++row) {
                projection += q[row][previous] * vector[row];
            }
            r[previous][column] = projection;
            for (std::size_t row = 0; row < result.observation_count; ++row) {
                vector[row] -= projection * q[row][previous];
            }
        }
        double norm = 0.0;
        for (const double value : vector) {
            norm += value * value;
        }
        norm = std::sqrt(norm);
        if (norm < 1.0e-10) {
            add_error(result.diagnostics, "rank_deficient_design",
                      "设计矩阵存在完全共线或常量预测变量。");
            result.diagnostics_summary.rules.push_back({
                "rank_deficiency", "triggered",
                "设计矩阵秩亏，已拒绝拟合。", {},
                "秩亏时不要解释系数；先检查常量列或完全共线预测变量。"});
            return result;
        }
        r[column][column] = norm;
        for (std::size_t row = 0; row < result.observation_count; ++row) {
            q[row][column] = vector[row] / norm;
        }
    }

    std::vector<double> q_transposed_y(parameter_count, 0.0);
    for (std::size_t column = 0; column < parameter_count; ++column) {
        for (std::size_t row = 0; row < result.observation_count; ++row) {
            q_transposed_y[column] += q[row][column] * units.scaled_y[row];
        }
    }
    std::vector<double> coefficients(parameter_count, 0.0);
    for (std::size_t index = parameter_count; index-- > 0;) {
        double value = q_transposed_y[index];
        for (std::size_t next = index + 1; next < parameter_count; ++next) {
            value -= r[index][next] * coefficients[next];
        }
        coefficients[index] = value / r[index][index];
    }

    Matrix cross_product(parameter_count,
                         std::vector<double>(parameter_count, 0.0));
    for (const auto& row : design) {
        for (std::size_t first = 0; first < parameter_count; ++first) {
            for (std::size_t second = 0; second < parameter_count; ++second) {
                cross_product[first][second] += row[first] * row[second];
            }
        }
    }
    Matrix cross_inverse;
    if (!invert_matrix(cross_product, cross_inverse)) {
        add_error(result.diagnostics, "singular_covariance_matrix",
                  "无法计算回归系数协方差矩阵。");
        return result;
    }
    result.xtx_inverse = units.original_inverse(cross_inverse);

    const double response_mean = detail::measurement_mean(units.scaled_y);
    detail::CompensatedSum total_ss;
    detail::CompensatedSum residual_ss;
    result.observations.reserve(result.observation_count);
    std::vector<double> leverages(result.observation_count, 0.0);
    for (std::size_t row = 0; row < result.observation_count; ++row) {
        double fitted = 0.0;
        for (std::size_t column = 0; column < parameter_count; ++column) {
            fitted += design[row][column] * coefficients[column];
            leverages[row] += q[row][column] * q[row][column];
        }
        const double residual = units.scaled_y[row] - fitted;
        const double difference = units.scaled_y[row] - response_mean;
        total_ss.add(difference * difference);
        residual_ss.add(residual * residual);
        RegressionObservation observation;
        observation.source_row = row < source_rows.size() ? source_rows[row] : row;
        observation.response = response[row];
        observation.fitted = fitted;
        observation.residual = residual;
        observation.leverage = leverages[row];
        result.observations.push_back(observation);
    }
    result.total_sum_of_squares = static_cast<double>(total_ss.value());
    result.error_sum_of_squares = static_cast<double>(residual_ss.value());
    result.regression_sum_of_squares = std::max(
        0.0, result.total_sum_of_squares - result.error_sum_of_squares);
    const double error_df = static_cast<double>(
        result.observation_count - parameter_count);
    result.evidence.degrees_of_freedom = error_df;
    if (inference_available && error_df > 0.0) {
        result.error_mean_square = result.error_sum_of_squares / error_df;
        result.residual_standard_deviation = std::sqrt(result.error_mean_square);
        result.regression_mean_square = result.regression_sum_of_squares
            / static_cast<double>(predictor_count);
        result.r_squared = result.total_sum_of_squares > 0.0
            ? 1.0 - result.error_sum_of_squares / result.total_sum_of_squares : 0.0;
        result.adjusted_r_squared = 1.0
            - (1.0 - result.r_squared)
                * static_cast<double>(result.observation_count - 1) / error_df;
        result.f_statistic = result.error_mean_square > 0.0
            ? result.regression_mean_square / result.error_mean_square : 0.0;
        if (result.error_mean_square > 0.0) {
            result.model_p_value = f_right_tail(
                result.f_statistic, static_cast<double>(predictor_count), error_df);
        } else {
            add_warning(result.diagnostics, "zero_error_variance",
                        "残差均方为零，模型 F 和系数 t 检验不可用。");
        }
    } else {
        result.r_squared = result.total_sum_of_squares > 0.0
            ? 1.0 - result.error_sum_of_squares / result.total_sum_of_squares : 0.0;
    }

    const bool estimable = inference_available && result.error_mean_square > 0.0;
    const double critical = estimable
        ? student_t_quantile(0.5 + confidence_level / 2.0, error_df)
        : std::numeric_limits<double>::quiet_NaN();
    for (std::size_t index = 0; index < parameter_count; ++index) {
        RegressionCoefficient coefficient;
        coefficient.term = index == 0 ? "Constant"
            : predictor_labels.empty()
                ? "X" + std::to_string(index)
                : predictor_labels[index - 1];
        const int exponent = units.y.exponent - units.columns[index].exponent;
        coefficient.coefficient = index == 0 ? units.intercept(coefficients)
            : detail::restore_moment(coefficients[index], exponent);
        if (estimable) {
            const double diagonal = index == 0 ? result.xtx_inverse[0][0]
                                                : cross_inverse[index][index];
            const double se = result.residual_standard_deviation * std::sqrt(std::max(0.0, diagonal));
            coefficient.standard_error = detail::restore_moment(se, exponent);
            if (se > 0.0) {
                coefficient.t_statistic = index == 0
                    ? coefficient.coefficient / coefficient.standard_error
                    : coefficients[index] / se;
                if (!std::isnan(coefficient.t_statistic)) {
                    coefficient.p_value = two_sided_p(coefficient.t_statistic, error_df);
                }
            }
            coefficient.confidence_lower = coefficient.coefficient
                - critical * coefficient.standard_error;
            coefficient.confidence_upper = coefficient.coefficient
                + critical * coefficient.standard_error;
        }
        if (index > 0) {
            long double predictor_mean = 0.0L;
            for (const auto& row : design) {
                predictor_mean += row[index];
            }
            predictor_mean /= static_cast<long double>(design.size());
            long double centered_sum_squares = 0.0L;
            for (const auto& row : design) {
                const long double difference = row[index] - predictor_mean;
                centered_sum_squares += difference * difference;
            }
            coefficient.vif = cross_inverse[index][index]
                * static_cast<double>(centered_sum_squares);
            if (coefficient.vif.has_value() && *coefficient.vif > 5.0) {
                add_warning(result.diagnostics, "collinearity_investigation",
                            "VIF>5 提示共线性调查，不会自动删除预测变量。");
            }
        }
        result.coefficients.push_back(coefficient);
    }
    const bool exact_linear_fit = result.error_sum_of_squares
        <= 1.0e-24 * std::max(1.0, result.total_sum_of_squares);
    for (auto& observation : result.observations) {
        const double residual_scale = result.residual_standard_deviation
            * std::sqrt(std::max(1.0e-15, 1.0 - observation.leverage));
        observation.internally_standardized_residual =
            (!exact_linear_fit && residual_scale > 0.0)
                ? observation.residual / residual_scale : 0.0;
        observation.standardized_residual = observation.internally_standardized_residual;
        observation.cooks_distance = (!exact_linear_fit && result.error_mean_square > 0.0)
            ? observation.standardized_residual * observation.standardized_residual
                * observation.leverage / (static_cast<double>(parameter_count)
                    * std::max(1.0e-15, 1.0 - observation.leverage))
            : 0.0;
        // “学生化残差”按通行定义取内学生化残差 e / (s·√(1−h))，与标准化残差同值。
        observation.studentized_residual = observation.internally_standardized_residual;
    }
    const double residual_degrees_of_freedom = error_df - 1.0;
    for (auto& observation : result.observations) {
        const double one_minus_leverage = std::max(
            1.0e-15, 1.0 - observation.leverage);
        const double deleted_error_sum_of_squares =
            result.error_sum_of_squares
            - observation.residual * observation.residual / one_minus_leverage;
        const double deleted_mean_square =
            residual_degrees_of_freedom > 0.0
                ? std::max(0.0, deleted_error_sum_of_squares
                    / residual_degrees_of_freedom)
                : 0.0;
        const double deleted_scale = std::sqrt(deleted_mean_square);
        // 删除 t 残差 t_i = e_i / (s(i)·√(1−h_i))，s(i) 为去掉第 i 个观测后重新估计的残差标准差。
        // 注意分母是 √(1−h)，不是 (1−h)：e/(1−h) 是删除残差，它的标准差是 s(i)/√(1−h)。
        observation.deleted_studentized_residual = (!exact_linear_fit && deleted_scale > 0.0)
            ? observation.residual / (deleted_scale * std::sqrt(one_minus_leverage))
            : 0.0;
        // DFITS 必须用删除 t 残差，用内学生化残差算出来的是另一个量（接近 √(p·Cook)）。
        observation.dfits = observation.deleted_studentized_residual
            * std::sqrt(std::max(0.0, observation.leverage / one_minus_leverage));
    }
    // A unit leverage means that deleting this observation destroys the rank.
    // Replacing 1-h by a small constant would fabricate a leave-one-out prediction.
    const double missing_press = std::numeric_limits<double>::quiet_NaN();
    const double leverage_tolerance = 32.0 * std::numeric_limits<double>::epsilon()
        * static_cast<double>(parameter_count);
    long double press = 0.0L;
    for (const auto& observation : result.observations) {
        const double denominator = 1.0 - observation.leverage;
        if (!(denominator > leverage_tolerance)) {
            press = missing_press;
            add_warning(result.diagnostics, "press_not_estimable",
                        "存在杠杆值接近 1 的观测，删除该行后无法可靠估计模型，PRESS 和预测 R² 留空。");
            break;
        }
        const long double residual = static_cast<long double>(observation.residual) / denominator;
        press += residual * residual;
    }
    result.press = std::isfinite(static_cast<double>(press))
        ? static_cast<double>(press) : missing_press;
    result.predicted_r_squared = result.total_sum_of_squares > 0.0
        ? 1.0 - result.press / result.total_sum_of_squares : missing_press;

    // The input row order is the observation order used by Durbin-Watson.
    double successive_difference_sum = 0.0;
    for (std::size_t index = 1; index < result.observations.size(); ++index) {
        const double difference = result.observations[index].residual
            - result.observations[index - 1].residual;
        successive_difference_sum += difference * difference;
    }
    result.durbin_watson =
        result.error_sum_of_squares > 0.0
            ? successive_difference_sum / result.error_sum_of_squares : 0.0;
    result.diagnostics_summary.durbin_watson = result.durbin_watson;

    std::vector<double> residuals;
    residuals.reserve(result.observations.size());
    for (auto& observation : result.observations) {
        observation.fitted = static_cast<double>(units.y.origin
            + std::ldexp(static_cast<long double>(observation.fitted), units.y.exponent));
        observation.residual = units.y.distance(observation.residual);
        residuals.push_back(observation.residual);
    }
    result.diagnostics_summary.residual_normality = normality_test(residuals);

    const double observation_count =
        static_cast<double>(result.observation_count);
    const double parameter_count_value = static_cast<double>(parameter_count);
    const double leverage_threshold = 2.0 * parameter_count_value
        / observation_count;
    const double minitab_leverage_threshold = std::min(
        3.0 * parameter_count_value / observation_count, 0.99);
    const double cooks_threshold = 4.0 / observation_count;
    const double dfits_threshold = 2.0 * std::sqrt(
        parameter_count_value / observation_count);
    for (std::size_t index = 0; index < result.observations.size(); ++index) {
        auto& observation = result.observations[index];
        observation.is_outlier = std::abs(observation.deleted_studentized_residual)
            > 3.0;
        observation.is_high_leverage = observation.leverage > leverage_threshold;
        observation.is_influential = observation.cooks_distance > cooks_threshold
            || std::abs(observation.dfits) > dfits_threshold;
        observation.unusual_r =
            std::abs(observation.internally_standardized_residual) > 2.0;
        observation.unusual_x = observation.leverage > minitab_leverage_threshold;
        if (observation.is_outlier) {
            observation.diagnostic_flags.push_back("outlier");
            ++result.diagnostics_summary.outlier_count;
        }
        if (observation.is_high_leverage) {
            observation.diagnostic_flags.push_back("high_leverage");
            ++result.diagnostics_summary.high_leverage_count;
        }
        if (observation.is_influential) {
            observation.diagnostic_flags.push_back("influential");
            ++result.diagnostics_summary.influential_count;
        }
        if (!observation.diagnostic_flags.empty()) {
            result.diagnostics_summary.flagged_observations.push_back(index);
        }
        result.diagnostics_summary.residual_vs_fitted_x.push_back(observation.fitted);
        result.diagnostics_summary.residual_vs_fitted_y.push_back(observation.residual);
        result.diagnostics_summary.residual_vs_order_x.push_back(
            static_cast<double>(index + 1));
        result.diagnostics_summary.residual_vs_order_y.push_back(observation.residual);
    }

    if (result.diagnostics_summary.residual_normality.has_value()) {
        const auto& normality = *result.diagnostics_summary.residual_normality;
        const std::string status = normality.decision == "reject"
            ? "evidence_against"
            : normality.decision == "fail_to_reject"
                ? "no_evidence_against"
                : "not_computed";
        result.diagnostics_summary.assumptions.push_back({
            "residual_normality", status, normality.anderson_darling,
            normality.p_value,
            "Anderson-Darling 只能在 alpha 下拒绝或未拒绝残差正态假设。"});
    } else {
        result.diagnostics_summary.assumptions.push_back({
            "residual_normality", "not_computed", std::nullopt, std::nullopt,
            "残差正态性未计算。"});
    }
    apply_durbin_watson_critical(result, result.predictor_count);
    result.diagnostics_summary.assumptions.push_back({
        "homoscedasticity", "not_verified", std::nullopt, std::nullopt,
        "方差齐性主要依据残差对拟合值图，当前不单独给出数值判定。"});
    result.evidence.assumption_status = "not_verified";
    for (const auto& check : result.diagnostics_summary.assumptions) {
        if (check.status == "evidence_against") {
            result.evidence.assumption_status = "evidence_against";
            break;
        }
    }
    if (!inference_available) {
        result.diagnostics_summary.rules.push_back({
            "error_df", "triggered",
            "误差自由度 N-p-1 ≤ 0，不输出 t、F 与 P。", {},
            "增加独立观测或减少模型项后再解释系数显著性。"});
    } else if (!estimable) {
        result.diagnostics_summary.rules.push_back({
            "zero_error_variance", "triggered",
            "残差均方为零，系数检验和置信区间不可用。", {},
            "检查响应列是否为常量，或数据是否完全落在拟合面上。"});
    } else {
        result.diagnostics_summary.rules.push_back({
            "error_df", "not_triggered",
            "误差自由度为正，系数推断可用。", {},
            "仍需结合残差图和影响点解释模型。"});
    }
    result.diagnostics_summary.rules.push_back({
        "rank_deficiency",
        has_diagnostic_code(result.diagnostics, "rank_deficient_design")
            ? "triggered" : "not_triggered",
        has_diagnostic_code(result.diagnostics, "rank_deficient_design")
            ? "设计矩阵秩亏，已拒绝拟合。"
            : "当前设计矩阵可估计。",
        {},
        "秩亏时不要解释系数；先检查常量列或完全共线预测变量。"});
    if (result.diagnostics_summary.outlier_count > 0) {
        std::vector<RowId> rows;
        for (const auto& observation : result.observations) {
            if (observation.is_outlier) {
                rows.push_back(static_cast<RowId>(observation.source_row));
            }
        }
        result.diagnostics_summary.rules.push_back({
            "outlier", "triggered",
            "存在删除学生化残差绝对值大于 3 的观测。", rows,
            "回查原始行；解释层不会自动删除这些观测。"});
    } else if (inference_available) {
        result.diagnostics_summary.rules.push_back({
            "outlier", "not_triggered",
            "没有 |删除学生化残差| > 3 的观测。", {},
            "仍应检查残差图，不能据此宣称没有异常。"});
    }
    if (result.diagnostics_summary.high_leverage_count > 0) {
        std::vector<RowId> rows;
        for (const auto& observation : result.observations) {
            if (observation.is_high_leverage) {
                rows.push_back(static_cast<RowId>(observation.source_row));
            }
        }
        result.diagnostics_summary.rules.push_back({
            "leverage", "triggered",
            "存在杠杆值超过 2p/n 的高杠杆点。", rows,
            "高杠杆点需要调查，不自动删除。"});
    }
    if (result.diagnostics_summary.influential_count > 0) {
        std::vector<RowId> rows;
        for (const auto& observation : result.observations) {
            if (observation.is_influential) {
                rows.push_back(static_cast<RowId>(observation.source_row));
            }
        }
        result.diagnostics_summary.rules.push_back({
            "influence", "triggered",
            "Cook's D 或 DFITS 超过常用调查阈值。", rows,
            "影响点提示需要调查，解释层不会自动删除这些观测。"});
    }
    bool collinear = false;
    for (const auto& coefficient : result.coefficients) {
        if (coefficient.vif.has_value() && *coefficient.vif > 5.0) {
            collinear = true;
        }
    }
    result.diagnostics_summary.rules.push_back({
        "collinearity", collinear ? "triggered" : "not_triggered",
        collinear ? "至少一个预测变量 VIF>5。" : "未发现 VIF>5 的预测变量。",
        {},
        "VIF>5 只提示共线性调查，不会自动删除变量。"});
    populate_regression_anova_effects(
        result, units.scaled_y, design, predictor_labels);
    units.restore_sums(result);
    return result;
}

std::vector<RegressionBandPoint> fitted_line_bands(
    const RegressionResult& result,
    std::size_t grid_count)
{
    std::vector<RegressionBandPoint> bands;
    if (result.predictor_count != 1
        || result.simple_predictor_values.empty()
        || result.coefficients.size() < 2
        || result.xtx_inverse.size() < 2
        || result.xtx_inverse.front().size() < 2
        || result.residual_standard_deviation <= 0.0
        || !result.evidence.degrees_of_freedom.has_value()
        || *result.evidence.degrees_of_freedom <= 0.0
        || grid_count < 2) {
        return bands;
    }
    const auto [x_min_it, x_max_it] = std::minmax_element(
        result.simple_predictor_values.cbegin(),
        result.simple_predictor_values.cend());
    const double x_min = *x_min_it;
    const double x_max = *x_max_it;
    if (!(x_max > x_min)) {
        return bands;
    }
    const detail::CenteredScale x_center(result.simple_predictor_values, x_min, x_max);
    detail::CompensatedSum sxx;
    for (double value : result.simple_predictor_values) {
        const auto delta = x_center.deviation(value);
        sxx.add(delta * delta);
    }
    // Use the fitted line through (mean x, mean y), without subtracting
    // three large terms from the raw inverse to recover a small leverage.
    const bool have_data = result.observations.size() == result.simple_predictor_values.size();
    const auto n = static_cast<long double>(result.simple_predictor_values.size());
    double y_low = 0.0;
    double y_high = 0.0;
    if (have_data) {
        y_low = y_high = result.observations.front().response;
        for (const auto& obs : result.observations) {
            y_low = std::min(y_low, obs.response);
            y_high = std::max(y_high, obs.response);
        }
    }
    const detail::ModelScale y_scale(y_low, y_high);
    detail::CompensatedSum y_sum;
    detail::CompensatedSum sxy;
    if (have_data) {
        for (std::size_t i = 0; i < result.observations.size(); ++i) {
            const auto y = y_scale(result.observations[i].response);
            y_sum.add(y);
            sxy.add(y * x_center.deviation(result.simple_predictor_values[i]));
        }
    }
    const double error_df = *result.evidence.degrees_of_freedom;
    const double critical = student_t_quantile(
        0.5 + result.confidence_level / 2.0, error_df);
    if (!std::isfinite(critical)) {
        return bands;
    }
    const double intercept = result.coefficients[0].coefficient;
    const double slope = result.coefficients[1].coefficient;
    const double s = result.residual_standard_deviation;
    bands.reserve(grid_count);
    for (std::size_t index = 0; index < grid_count; ++index) {
        const double fraction = static_cast<double>(index)
            / static_cast<double>(grid_count - 1);
        const double x = x_min < 0.0 && x_max > 0.0
            ? (1.0 - fraction) * x_min + fraction * x_max
            : x_min + fraction * (x_max - x_min);
        const auto delta = x_center.deviation(x);
        const double leverage = static_cast<double>(1.0L / n + delta * delta / sxx.value());
        RegressionBandPoint point;
        point.x = x;
        point.fitted = have_data
            ? static_cast<double>(y_scale.origin + std::ldexp(
                y_sum.value() / n + delta * sxy.value() / sxx.value(), y_scale.exponent))
            : std::fma(slope, x, intercept);
        point.se_fit = s * std::sqrt(std::max(0.0, leverage));
        point.se_pred = s * std::sqrt(std::max(0.0, 1.0 + leverage));
        point.ci_lower = point.fitted - critical * point.se_fit;
        point.ci_upper = point.fitted + critical * point.se_fit;
        point.pi_lower = point.fitted - critical * point.se_pred;
        point.pi_upper = point.fitted + critical * point.se_pred;
        bands.push_back(point);
    }
    return bands;
}

}  // namespace datalab::domain::statistics
