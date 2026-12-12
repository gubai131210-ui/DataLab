#pragma once

#include <array>
#include <cstddef>

namespace datalab::domain::statistics::detail {

// Games-Howell uses a single family size but different degrees of freedom
// for every pair. Reuse the normal-range distribution over the entire family.
class WelchRange {
public:
    explicit WelchRange(std::size_t groups);
    double survival(double q, double df) const;
    double critical(double alpha, double df) const;

private:
    static constexpr int order = 16;
    static constexpr int panels = 20;
    double groups_;
    std::array<std::array<double, order>, panels> log_tail_{};
    double normal_survival(double width) const;
};

}  // namespace datalab::domain::statistics::detail
