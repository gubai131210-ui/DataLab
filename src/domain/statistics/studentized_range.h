#pragma once

namespace datalab::domain::statistics {

// 学生化极差分布 Q(k, df)：k 个独立标准正态的极差除以独立的 s（s² ~ χ²_df / df）。
// 用于 Tukey 多重比较。数值积分实现，与 scipy.stats.studentized_range 对照到约 1e-8。
// 参数非法（k < 2、df <= 0、非有限）时返回 NaN。
double studentized_range_cdf(double q, double group_count, double degrees_of_freedom);

// 右尾概率 P(Q >= q)。绝对精度约 1e-9，因此小于 1e-8 的结果只能当作“非常小”。
double studentized_range_upper_tail(double q, double group_count, double degrees_of_freedom);

// 分位数：返回满足 cdf(q) = probability 的 q，probability 必须在 (0, 1) 内。
double studentized_range_quantile(
    double probability, double group_count, double degrees_of_freedom);

}  // namespace datalab::domain::statistics
