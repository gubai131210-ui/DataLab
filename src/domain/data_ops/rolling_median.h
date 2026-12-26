#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace datalab::domain::data_ops::detail {

constexpr std::size_t kMaxWindowRadius = 1024;

// C++17 下避免同号大数相加溢出，同时保留相邻小数的舍入精度。
inline double midpoint(double low, double high)
{
    if (std::max(std::abs(low), std::abs(high)) <= std::numeric_limits<double>::max() / 2.0) {
        return (low + high) / 2.0;
    }
    return low / 2.0 + high / 2.0;
}

inline double sample_median(std::vector<double>& sample)
{
    auto middle = sample.begin() + sample.size() / 2;
    std::nth_element(sample.begin(), middle, sample.end());
    if (sample.size() % 2 != 0) {
        return *middle;
    }
    return midpoint(*std::max_element(sample.begin(), middle), *middle);
}

// 有界窗口用连续存储，避免逐点分配树节点。重复的测量值按出现次数保留。
class RollingMedian {
public:
    explicit RollingMedian(std::size_t radius) { sorted_.reserve(2 * radius + 1); }

    void add(double value)
    {
        sorted_.insert(std::lower_bound(sorted_.begin(), sorted_.end(), value), value);
    }

    void remove(double value)
    {
        sorted_.erase(std::lower_bound(sorted_.begin(), sorted_.end(), value));
    }

    std::size_t size() const { return sorted_.size(); }

    double median() const
    {
        return midpoint(sorted_[(size() - 1) / 2], sorted_[size() / 2]);
    }

    bool is_spike(double value, double threshold) const
    {
        // 偶数个参考值时保留两个中点，避免先把中位数舍入回大基数的测量值。
        const Distances distances(sorted_, value);
        const auto left = distances.order_statistic((size() - 1) / 2);
        const auto right = size() % 2 == 0 ? distances.order_statistic(size() / 2) : left;
        const long double mad = (left + right) / 2;
        constexpr long double normal_quartile = 0.67448975019608174320L;
        return distances.from_center(value) > threshold * (mad / normal_quartile);
    }

private:
    class Distances {
    public:
        Distances(const std::vector<double>& sample, double value)
            : sample_(sample)
            , split_(sample.size() / 2)
        {
            if constexpr (std::numeric_limits<long double>::max_exponent
                          == std::numeric_limits<double>::max_exponent) {
                const double magnitude = std::max({std::abs(sample.front()), std::abs(sample.back()),
                                                   std::abs(value)});
                if (magnitude > std::numeric_limits<double>::max() / 8.0) {
                    factor_ = 0.125L;
                }
            }
            low_ = sample[(sample.size() - 1) / 2] * factor_;
            half_gap_ = (sample[split_] * factor_ - low_) / 2;
        }

        long double from_center(double value) const
        {
            return std::abs((value * factor_ - low_) - half_gap_);
        }

        // 中心左右两侧的距离各自有序。二分选出前 rank+1 个距离的分界，
        // 只需比较分界两侧的元素，无需为每行重建并排序偏差数组。
        long double order_statistic(std::size_t rank) const
        {
            const std::size_t count = rank + 1;
            const std::size_t right_size = sample_.size() - split_;
            std::size_t lo = count > right_size ? count - right_size : 0;
            std::size_t hi = std::min(count, split_);
            while (lo < hi) {
                const std::size_t left = lo + (hi - lo) / 2;
                const std::size_t right = count - left;
                if (from_center(sample_[split_ - 1 - left]) < from_center(sample_[split_ + right - 1])) {
                    lo = left + 1;
                } else {
                    hi = left;
                }
            }
            const std::size_t right = count - lo;
            const auto a = lo ? from_center(sample_[split_ - lo]) : 0.0L;
            const auto b = right ? from_center(sample_[split_ + right - 1]) : 0.0L;
            return std::max(a, b);
        }

    private:
        const std::vector<double>& sample_;
        const std::size_t split_;
        long double factor_ = 1.0L;
        long double low_ = 0.0L;
        long double half_gap_ = 0.0L;
    };

    std::vector<double> sorted_;
};

}  // namespace datalab::domain::data_ops::detail
