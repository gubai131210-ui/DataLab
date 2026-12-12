#include "domain/statistics/spc_constants.h"

#include <algorithm>
#include <cmath>

namespace datalab::domain::statistics {
namespace {

constexpr int kMinSize = 2;
constexpr int kMaxSize = 100;

// 与 Minitab 帮助文档“Unbiasing constants d2(), d3(), and d4()”一致：
//   d2：N = 2..50 查表（3 位小数），N = 51..100 用文档给出的近似式；
//   d3、d4：N = 2..25 查表（d3 为 4 位小数、d4 为 3 位小数），N = 26..100 用近似式。
// 这里故意不用数值积分的精确值：Minitab 用的就是这张表和这些近似式，
// 换成精确值会让控制限和组内 σ 在第 4 位有效数字上与 Minitab 不一致。
// https://support.minitab.com/en-us/minitab/help-and-how-to/quality-and-process-improvement/control-charts/how-to/variables-charts-for-subgroups/xbar-r-chart/methods-and-formulas/unbiasing-constants-d2-d3-and-d4/
constexpr int kD2TableMax = 50;
constexpr double kD2[kD2TableMax + 1] = {
    0.0, 0.0,
    1.128, 1.693, 2.059, 2.326, 2.534, 2.704, 2.847, 2.970, 3.078, 3.173,
    3.258, 3.336, 3.407, 3.472, 3.532, 3.588, 3.640, 3.689, 3.735, 3.778,
    3.819, 3.858, 3.895, 3.931, 3.964, 3.997, 4.027, 4.057, 4.086, 4.113,
    4.139, 4.165, 4.189, 4.213, 4.236, 4.259, 4.280, 4.301, 4.322, 4.341,
    4.361, 4.379, 4.398, 4.415, 4.433, 4.450, 4.466, 4.482, 4.498
};

constexpr int kD3TableMax = 25;
constexpr double kD3[kD3TableMax + 1] = {
    0.0, 0.0,
    0.8525, 0.8884, 0.8798, 0.8641, 0.8480, 0.8332, 0.8198, 0.8078, 0.7971,
    0.7873, 0.7785, 0.7704, 0.7630, 0.7562, 0.7499, 0.7441, 0.7386, 0.7335,
    0.7287, 0.7242, 0.7199, 0.7159, 0.7121, 0.7084
};

// d4(N)：正态总体下 N 个观测的极差的中位数与 σ 之比（中位数移动极差法用）。
constexpr double kD4[kD3TableMax + 1] = {
    0.0, 0.0,
    0.954, 1.588, 1.978, 2.257, 2.472, 2.645, 2.791, 2.915, 3.024, 3.121,
    3.207, 3.285, 3.356, 3.422, 3.482, 3.538, 3.591, 3.640, 3.686, 3.730,
    3.771, 3.811, 3.847, 3.883
};

bool valid_size(std::size_t subgroup_size)
{
    return subgroup_size >= static_cast<std::size_t>(kMinSize)
        && subgroup_size <= static_cast<std::size_t>(kMaxSize);
}

}  // namespace

std::optional<double> SpcConstants::d2(std::size_t subgroup_size)
{
    if (!valid_size(subgroup_size)) {
        return std::nullopt;
    }
    if (subgroup_size <= static_cast<std::size_t>(kD2TableMax)) {
        return kD2[subgroup_size];
    }
    const double n = static_cast<double>(subgroup_size);
    return 3.4873 + 0.0250141 * n - 0.00009823 * n * n;
}

std::optional<double> SpcConstants::d3(std::size_t subgroup_size)
{
    if (!valid_size(subgroup_size)) {
        return std::nullopt;
    }
    if (subgroup_size <= static_cast<std::size_t>(kD3TableMax)) {
        return kD3[subgroup_size];
    }
    const double n = static_cast<double>(subgroup_size);
    return 0.80818 - 0.0051871 * n + 0.00005098 * n * n - 0.00000019 * n * n * n;
}

std::optional<double> SpcConstants::a2(std::size_t subgroup_size)
{
    const std::optional<double> d2_value = d2(subgroup_size);
    if (!d2_value.has_value()) {
        return std::nullopt;
    }
    return 3.0 / (*d2_value * std::sqrt(static_cast<double>(subgroup_size)));
}

std::optional<double> SpcConstants::d3_limit(std::size_t subgroup_size)
{
    const std::optional<double> d2_value = d2(subgroup_size);
    const std::optional<double> d3_value = d3(subgroup_size);
    if (!d2_value.has_value() || !d3_value.has_value()) {
        return std::nullopt;
    }
    return std::max(0.0, 1.0 - 3.0 * (*d3_value) / (*d2_value));
}

std::optional<double> SpcConstants::d4(std::size_t subgroup_size)
{
    const std::optional<double> d2_value = d2(subgroup_size);
    const std::optional<double> d3_value = d3(subgroup_size);
    if (!d2_value.has_value() || !d3_value.has_value()) {
        return std::nullopt;
    }
    return 1.0 + 3.0 * (*d3_value) / (*d2_value);
}

std::optional<double> SpcConstants::median_moving_range_constant(std::size_t length)
{
    if (!valid_size(length)) {
        return std::nullopt;
    }
    if (length <= static_cast<std::size_t>(kD3TableMax)) {
        return kD4[length];
    }
    const double n = static_cast<double>(length);
    return 2.88606 + 0.051313 * n - 0.00049243 * n * n + 0.00000188 * n * n * n;
}

}  // namespace datalab::domain::statistics
