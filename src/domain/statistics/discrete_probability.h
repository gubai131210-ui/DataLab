#pragma once

// 二项、泊松分布的概率质量和区间概率。
//
// 质量函数用 Loader (2000) "Fast and Accurate Computation of Binomial Probabilities"
// 的鞍点展开（R 的 dbinom / dpois 用的同一套公式）。和精确值比对（n 到十万、均值到一万、
// 概率小到 1e-46）相对误差都在 1e-14 以内；
// 直接用 lgamma 相减在 n 到十万、均值到百万时只剩 8–10 位有效数字。
//
// 区间概率从区间里离众数最近的一项向两侧累加，各项小到不影响结果时停止，
// 所以耗时只和分布的标准差有关，和 n、区间长度无关；尾部概率不经过 1 − x 相减。

#include <cstddef>

namespace datalab::domain::statistics {

// P(X = k)，X ~ 二项(n, p)。p 不在 [0, 1] 内或 k > n 时返回 0。
double binomial_pmf_accurate(std::size_t k, std::size_t n, double p);

// P(X = k)，X ~ 泊松(mean)。mean ≤ 0 时只有 k = 0 的概率为 1。
double poisson_pmf_accurate(std::size_t k, double mean);

// P(first ≤ X ≤ last)，X ~ 二项(n, p)。区间会截到 [0, n]；first > last 时为 0。
double binomial_range_probability(std::size_t n, double p, long long first, long long last);

// P(X ≤ k)，X ~ 二项(n, p)。k 在众数右侧时用 1 − P(X > k)，结果接近 1 时不丢精度；
// 需要很小的右尾时请直接用 binomial_range_probability(n, p, k + 1, n)。
double binomial_cdf_accurate(std::size_t k, std::size_t n, double p);

// P(first ≤ X ≤ last)，X ~ 泊松(mean)。first > last 时为 0。
double poisson_range_probability(double mean, long long first, long long last);

// P(X ≥ first)，X ~ 泊松(mean)。
double poisson_upper_tail_probability(double mean, long long first);

}  // namespace datalab::domain::statistics
