#pragma once

namespace datalab::domain::statistics {

double standard_normal_cdf(double z);
// 右尾概率 P(Z > z)。直接用 erfc 计算，z 很大时不会因 1 - cdf 而变成 0。
double standard_normal_upper_tail(double z);
double standard_normal_quantile(double probability);
double normal_pdf(double x, double mean, double sigma);
double expected_ppm_below(double mean, double sigma, double lower);
double expected_ppm_above(double mean, double sigma, double upper);

}  // namespace datalab::domain::statistics
