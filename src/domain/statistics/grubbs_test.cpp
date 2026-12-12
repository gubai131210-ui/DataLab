#include "domain/statistics/grubbs_test.h"

#include "domain/statistics/normal_distribution.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>
#include <string>
#include <utility>

namespace datalab::domain::statistics {
namespace {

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

std::string alternative_name(TestAlternative alternative)
{
    if (alternative == TestAlternative::less) {
        return "less";
    }
    if (alternative == TestAlternative::greater) {
        return "greater";
    }
    return "two_sided";
}

}  // namespace

GrubbsTestResult grubbs_outlier_test(
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows,
    TestAlternative alternative,
    double alpha,
    std::size_t missing_count)
{
    GrubbsTestResult result;
    result.n = observations.size();
    result.missing_count = missing_count;
    result.alternative = alternative_name(alternative);
    result.alpha = (alpha > 0.0 && alpha < 1.0) ? alpha : 0.05;
    result.assumption_status = "not_verified";
    add_warning(result.diagnostics, "grubbs_normality_assumption",
                "Grubbs 检验假设观测近似正态且至多一个异常值；本分析未验证正态性。");
    if (observations.size() < 3) {
        add_error(result.diagnostics, "insufficient_observations",
                  "Grubbs 异常值检验至少需要三个有效观测。");
        return result;
    }
    const double total = std::accumulate(observations.cbegin(), observations.cend(), 0.0);
    result.mean = total / static_cast<double>(observations.size());
    double sum_squared = 0.0;
    for (const double observation : observations) {
        const double residual = observation - result.mean;
        sum_squared += residual * residual;
    }
    result.sample_standard_deviation = std::sqrt(
        sum_squared / static_cast<double>(observations.size() - 1));
    if (!(result.sample_standard_deviation > 0.0)
        || !std::isfinite(result.sample_standard_deviation)) {
        add_error(result.diagnostics, "zero_variance",
                  "样本标准差为 0，无法计算 Grubbs 统计量。");
        return result;
    }

    std::size_t selected = 0;
    if (alternative == TestAlternative::less) {
        selected = static_cast<std::size_t>(
            std::min_element(observations.cbegin(), observations.cend())
            - observations.cbegin());
    } else if (alternative == TestAlternative::greater) {
        selected = static_cast<std::size_t>(
            std::max_element(observations.cbegin(), observations.cend())
            - observations.cbegin());
    } else {
        double best = -1.0;
        for (std::size_t index = 0; index < observations.size(); ++index) {
            const double deviation = std::abs(observations[index] - result.mean);
            if (deviation > best) {
                best = deviation;
                selected = index;
            }
        }
    }
    result.outlier_index = selected;
    result.outlier_value = observations[selected];
    result.direction = observations[selected] >= result.mean ? "largest" : "smallest";
    if (selected < source_rows.size()) {
        result.source_row = source_rows[selected];
    }
    result.g_statistic = std::abs(observations[selected] - result.mean)
        / result.sample_standard_deviation;

    const double n = static_cast<double>(observations.size());
    const double g = *result.g_statistic;
    const double denominator = (n - 1.0) * (n - 1.0) - n * g * g;
    if (!(denominator > 1.0e-15) || !std::isfinite(denominator)) {
        result.p_value = 0.0;
        return result;
    }
    const double t = g * std::sqrt(n * (n - 2.0) / denominator);
    const double tail = student_t_upper_tail(t, n - 2.0);
    double p_one = n * tail;
    if (!std::isfinite(p_one) || p_one < 0.0) {
        p_one = 1.0;
    }
    const double p = alternative == TestAlternative::two_sided ? 2.0 * p_one : p_one;
    result.p_value = std::clamp(p, 0.0, 1.0);
    return result;
}

namespace {

// Gauss-Hermite 30 点（权函数 e^{-u²}）、Gauss-Laguerre 30 点（权函数 e^{-t}）、
// Gauss-Legendre 16 点（区间 [-1, 1]）的节点与权重。
const double kHermiteNodes[] = {
    -6.8633452935298918, -6.1382792201239349, -5.5331471515674959,
    -4.9889189685899442, -4.4830553570925185, -4.0039086038612286,
    -3.54444387315535, -3.0999705295864417, -2.6671321245356174,
    -2.2433914677615041, -1.826741143603688, -1.4155278001981886,
    -1.0083382710467235, -0.60392105862555234, -0.20112857654887151,
    0.20112857654887151, 0.60392105862555234, 1.0083382710467235,
    1.4155278001981886, 1.826741143603688, 2.2433914677615041,
    2.6671321245356174, 3.0999705295864417, 3.54444387315535,
    4.0039086038612286, 4.4830553570925185, 4.9889189685899442,
    5.5331471515674959, 6.1382792201239349, 6.8633452935298918
};
const double kHermiteWeights[] = {
    2.9082547001312045e-21, 2.8103336027508752e-17, 2.8786070805487023e-14,
    8.1061862974630327e-12, 9.1785804243784853e-10, 5.108522450775958e-08,
    1.579094887324711e-06, 2.938725228922988e-05, 0.00034831012431868485,
    0.0027379224730676565, 0.014703829704826678, 0.055144176870234186,
    0.14673584754089003, 0.28013093083921264, 0.38639488954181395,
    0.38639488954181395, 0.28013093083921264, 0.14673584754089003,
    0.055144176870234186, 0.014703829704826678, 0.0027379224730676565,
    0.00034831012431868485, 2.938725228922988e-05, 1.579094887324711e-06,
    5.108522450775958e-08, 9.1785804243784853e-10, 8.1061862974630327e-12,
    2.8786070805487023e-14, 2.8103336027508752e-17, 2.9082547001312045e-21
};
const double kLaguerreNodes[] = {
    0.047407180540805262, 0.24992391675315939, 0.61483345439276837,
    1.1431958256661015, 1.8364545546225723, 2.6965218745572161,
    3.7258145077795093, 4.9272937658498819, 6.3045155909650736,
    7.8616932933702603, 9.6037759854792633, 11.536546597956139,
    13.666744693064235, 16.002221188981068, 18.55213484014315,
    21.327204321783128, 24.340035764532693, 27.605554796780961,
    31.141586701111237, 34.969652008249071, 39.11608494906789,
    43.613652908484831, 48.5039861638042, 53.841385406507506,
    59.699121859235497, 66.18061779443849, 73.441238595559881,
    81.736810506727679, 91.556466522536837, 104.15752443105889
};
const double kLaguerreWeights[] = {
    0.11604408602043889, 0.22085112475067714, 0.24139982758785372,
    0.19463676844641709, 0.12372841596687649, 0.063678780368986609,
    0.026860475273379727, 0.0093380708816039257, 0.0026806968913368197,
    0.00063512912194085564, 0.00012390745990688301, 1.9828788438952331e-05,
    2.5893509291313925e-06, 2.7409428405360132e-07, 2.3328311650257382e-08,
    1.580745574778328e-09, 8.4274791230567164e-11, 3.4851612349078554e-12,
    1.0990180597534515e-13, 2.5883126649590802e-15, 4.437838059840029e-17,
    5.3659183082120453e-19, 4.3939468922916045e-21, 2.3114097943885432e-23,
    7.2745884982922481e-26, 1.2391497014482679e-28, 9.8323750831058875e-32,
    2.8423235534027009e-35, 1.8786080317495154e-39, 8.7459804404650116e-45
};
const double kLegendreNodes[] = {
    -0.98940093499164994, -0.9445750230732326, -0.86563120238783176,
    -0.755404408355003, -0.61787624440264377, -0.45801677765722737,
    -0.28160355077925892, -0.095012509837637441, 0.095012509837637441,
    0.28160355077925892, 0.45801677765722737, 0.61787624440264377,
    0.755404408355003, 0.86563120238783176, 0.9445750230732326,
    0.98940093499164994
};
const double kLegendreWeights[] = {
    0.027152459411754176, 0.062253523938647456, 0.095158511682492605,
    0.12462897125553407, 0.14959598881657671, 0.16915651939500265,
    0.18260341504492364, 0.18945061045506864, 0.18945061045506864,
    0.18260341504492364, 0.16915651939500265, 0.14959598881657671,
    0.12462897125553407, 0.095158511682492605, 0.062253523938647456,
    0.027152459411754176
};

// Dixon 比值 r_ij 的概率密度（Dixon 1951；McBane 2006），按 Minitab 帮助文档
// “P-values for Dixon's test statistics” 的写法：内层积分用 30 点 Gauss-Laguerre，
// 外层积分用 30 点 Gauss-Hermite。
double dixon_ratio_density(double r, std::size_t n, int i, int j)
{
    const double count = static_cast<double>(n);
    const int middle = static_cast<int>(n) - i - j - 2;
    const double log_constant = std::lgamma(count + 1.0) - 1.5 * std::log(2.0 * 3.14159265358979323846)
        - std::lgamma(static_cast<double>(j) + 1.0)
        - std::lgamma(static_cast<double>(middle) + 1.0)
        - std::lgamma(static_cast<double>(i));
    const double scale = 1.0 + r * r;
    const double exponent_factor = 2.0 * (1.0 + r) / std::sqrt(3.0 * scale);
    double total = 0.0;
    for (std::size_t outer = 0; outer < std::size(kHermiteNodes); ++outer) {
        const double u = kHermiteNodes[outer];
        const double x = u * std::sqrt(2.0 / 3.0);
        const double upper_cdf = standard_normal_cdf(x);
        double inner_sum = 0.0;
        for (std::size_t inner = 0; inner < std::size(kLaguerreNodes); ++inner) {
            const double t = kLaguerreNodes[inner];
            const double v = std::sqrt(2.0 * t / scale);
            const double low_cdf = standard_normal_cdf(x - v);
            const double mid_cdf = standard_normal_cdf(x - r * v);
            double jacobian = 1.0;
            if (j > 0) {
                jacobian *= std::pow(low_cdf, j);
            }
            if (middle > 0) {
                jacobian *= std::pow(std::max(mid_cdf - low_cdf, 0.0), middle);
            }
            if (i > 1) {
                jacobian *= std::pow(std::max(upper_cdf - mid_cdf, 0.0), i - 1);
            }
            inner_sum += kLaguerreWeights[inner] * jacobian
                * std::exp(exponent_factor * u * std::sqrt(t));
        }
        total += kHermiteWeights[outer] * inner_sum;
    }
    return std::exp(log_constant) * std::sqrt(2.0 / 3.0) / scale * total;
}

}  // namespace

double dixon_ratio_cdf(double r, std::size_t n, int i, int j)
{
    if (i < 1 || i > 2 || j < 0 || j > 2 || n < static_cast<std::size_t>(i + j + 2)
        || !std::isfinite(r)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (r <= 0.0) {
        return 0.0;
    }
    if (r >= 1.0) {
        return 1.0;
    }
    // F(r) = ∫₀ʳ f(s) ds，16 点 Gauss-Legendre。
    double total = 0.0;
    for (std::size_t index = 0; index < std::size(kLegendreNodes); ++index) {
        const double s = 0.5 * r * (kLegendreNodes[index] + 1.0);
        total += kLegendreWeights[index] * dixon_ratio_density(s, n, i, j);
    }
    return std::clamp(0.5 * r * total, 0.0, 1.0);
}

DixonTestResult dixon_outlier_test(
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows,
    int same_side,
    int opposite_side,
    TestAlternative alternative,
    double alpha,
    std::size_t missing_count)
{
    DixonTestResult result;
    result.n = observations.size();
    result.missing_count = missing_count;
    result.alternative = alternative_name(alternative);
    result.alpha = (alpha > 0.0 && alpha < 1.0) ? alpha : 0.05;
    result.assumption_status = "not_verified";
    result.ratio = "r" + std::to_string(same_side) + std::to_string(opposite_side);
    add_warning(result.diagnostics, "dixon_normality_assumption",
                "Dixon 检验假设近似正态；本分析未验证正态性。");
    if (same_side < 1 || same_side > 2 || opposite_side < 0 || opposite_side > 2) {
        add_error(result.diagnostics, "dixon_invalid_ratio",
                  "Dixon 比值只支持 r10、r11、r12、r20、r21、r22。");
        return result;
    }
    const std::size_t minimum = static_cast<std::size_t>(same_side + opposite_side + 2);
    if (observations.size() < minimum) {
        add_error(result.diagnostics, "insufficient_observations",
                  "有效观测太少，无法计算所选的 Dixon 比值。");
        return result;
    }
    if (observations.size() > 100) {
        add_error(result.diagnostics, "dixon_n_too_large",
                  "Dixon 检验这里只支持 n≤100；更大样本请用 Grubbs。");
        return result;
    }

    const double total = std::accumulate(observations.cbegin(), observations.cend(), 0.0);
    result.mean = total / static_cast<double>(observations.size());
    double sum_squared = 0.0;
    for (const double observation : observations) {
        const double residual = observation - result.mean;
        sum_squared += residual * residual;
    }
    result.sample_standard_deviation = std::sqrt(
        sum_squared / static_cast<double>(observations.size() - 1));

    std::vector<std::pair<double, std::size_t>> ordered;
    ordered.reserve(observations.size());
    for (std::size_t index = 0; index < observations.size(); ++index) {
        ordered.push_back({observations[index], index});
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    const std::size_t count = ordered.size();
    const std::size_t i = static_cast<std::size_t>(same_side);
    const std::size_t j = static_cast<std::size_t>(opposite_side);
    // 低端：(y_{i+1} − y_1) / (y_{n−j} − y_1)；高端：(y_n − y_{n−i}) / (y_n − y_{j+1})。
    const double low_denominator = ordered[count - 1 - j].first - ordered.front().first;
    const double high_denominator = ordered.back().first - ordered[j].first;
    const bool need_low = alternative != TestAlternative::greater;
    const bool need_high = alternative != TestAlternative::less;
    if ((need_low && !(low_denominator > 0.0)) || (need_high && !(high_denominator > 0.0))
        || !std::isfinite(low_denominator) || !std::isfinite(high_denominator)) {
        add_error(result.diagnostics, "zero_range",
                  "Dixon 比值的分母为 0，无法计算。");
        return result;
    }
    const double r_low = need_low
        ? (ordered[i].first - ordered.front().first) / low_denominator : 0.0;
    const double r_high = need_high
        ? (ordered.back().first - ordered[count - 1 - i].first) / high_denominator : 0.0;

    std::size_t selected = ordered.front().second;
    double r = r_low;
    std::string direction = "smallest";
    if (alternative == TestAlternative::greater
        || (alternative == TestAlternative::two_sided && r_high >= r_low)) {
        selected = ordered.back().second;
        r = r_high;
        direction = "largest";
    }

    result.r_statistic = r;
    result.outlier_index = selected;
    result.outlier_value = observations[selected];
    result.direction = direction;
    if (selected < source_rows.size()) {
        result.source_row = source_rows[selected];
    }

    // 单侧 P = 1 − F(r)；双侧 P ≈ 2(1 − F(r))（King 1953），r ≥ 1/2 时取等号。
    const bool two_sided = alternative == TestAlternative::two_sided;
    const double upper_tail = 1.0 - dixon_ratio_cdf(r, count, same_side, opposite_side);
    result.p_value = std::clamp(two_sided ? 2.0 * upper_tail : upper_tail, 0.0, 1.0);

    // 临界值：1 − F(r) 等于 α（单侧）或 α/2（双侧）的 r。
    const double target = 1.0 - (two_sided ? 0.5 * result.alpha : result.alpha);
    double lower = 0.0;
    double upper = 1.0;
    for (int iteration = 0; iteration < 40; ++iteration) {
        const double middle = 0.5 * (lower + upper);
        if (dixon_ratio_cdf(middle, count, same_side, opposite_side) < target) {
            lower = middle;
        } else {
            upper = middle;
        }
    }
    result.critical_value = 0.5 * (lower + upper);
    return result;
}

DixonTestResult dixon_r10_outlier_test(
    const std::vector<double>& observations,
    const std::vector<std::size_t>& source_rows,
    TestAlternative alternative,
    double alpha,
    std::size_t missing_count)
{
    if (observations.size() < 3) {
        DixonTestResult result;
        result.n = observations.size();
        result.missing_count = missing_count;
        result.alternative = alternative_name(alternative);
        result.alpha = (alpha > 0.0 && alpha < 1.0) ? alpha : 0.05;
        add_warning(result.diagnostics, "dixon_normality_assumption",
                    "Dixon 检验假设近似正态；本分析未验证正态性。");
        add_error(result.diagnostics, "insufficient_observations",
                  "Dixon r10 至少需要三个有效观测。");
        return result;
    }
    return dixon_outlier_test(
        observations, source_rows, 1, 0, alternative, alpha, missing_count);
}

}  // namespace datalab::domain::statistics
