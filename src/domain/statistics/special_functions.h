#pragma once

namespace datalab::domain::statistics {

// 正则化上不完全伽马函数 Q(a, x) = Γ(a, x) / Γ(a)。
// 卡方右尾概率为 Q(df / 2, x / 2)。参数非法时返回 NaN。
double upper_regularized_gamma(double shape, double value);

// 正则化下不完全伽马函数 P(a, x) = 1 - Q(a, x)。
double lower_regularized_gamma(double shape, double value);

// 卡方分布右尾概率 P(χ²_df ≥ statistic)。
// 统计量为负、非有限，或自由度不为正时返回 NaN，调用方应显示为“不可用”。
double chi_square_survival(double statistic, double degrees_of_freedom);

}  // namespace datalab::domain::statistics
