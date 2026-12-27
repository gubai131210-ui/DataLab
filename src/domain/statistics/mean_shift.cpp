#include "domain/statistics/mean_shift.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace datalab::domain::statistics {
namespace {

struct Moments {
    long double mean = 0;
    long double sse = 0;

    // Center on the segment's first value. Differences of global prefix sums
    // would lose a small shift immediately after a very large step.
    void extend(long double centered, std::size_t length)
    {
        const auto delta = centered - mean;
        mean += delta / length;
        sse += delta * (centered - mean);
    }
};

struct Candidate {
    std::size_t begin;
    Moments moments{};
    // Superset of still possible means, relative to y[begin]. Only one
    // exclusion interval is needed for safe pruning, even if there are more.
    long double low = -std::numeric_limits<long double>::infinity();
    long double high = std::numeric_limits<long double>::infinity();
    long double gap_left = 0;
    long double gap_right = 0;

    void exclude(long double left, long double right)
    {
        if (left >= right) return;
        if (left < gap_right && right > gap_left) {
            gap_left = std::min(gap_left, left);
            gap_right = std::max(gap_right, right);
        } else if (right - left > gap_right - gap_left) {
            // Dropping the smaller disjoint exclusion can only delay pruning.
            gap_left = left;
            gap_right = right;
        }
    }

    bool possible() const
    {
        return low <= high && !(low > gap_left && high < gap_right);
    }
};

struct Optimum {
    long double cost = std::numeric_limits<long double>::infinity();
    std::size_t count = 0;
    std::size_t previous = 0;
};

MeanShiftResult failure(const char* code, std::size_t work = 0)
{
    MeanShiftResult result;
    result.error = code;
    result.work = work;
    return result;
}

long double median(std::vector<long double>& data)
{
    const auto middle = data.begin() + data.size() / 2;
    std::nth_element(data.begin(), middle, data.end());
    if (data.size() % 2) return *middle;
    return (*middle + *std::max_element(data.begin(), middle)) / 2;
}

double automatic_penalty(const std::vector<double>& values, bool& fallback)
{
    std::vector<long double> gaps;
    gaps.reserve(values.size() - 1);
    long double smallest = std::numeric_limits<long double>::infinity();
    for (std::size_t i = 1; i < values.size(); ++i) {
        const auto gap = std::abs(static_cast<long double>(values[i]) - values[i - 1]);
        gaps.push_back(gap);
        if (gap > 0) smallest = std::min(smallest, gap);
    }
    if (!std::isfinite(smallest)) return 0;
    // median(|Z1-Z2|) for independent standard normal errors.
    auto sigma = median(gaps) / 0.95387255240893975L;
    if (sigma == 0) {
        fallback = true;
        sigma = smallest / std::sqrt(12.0L);
    }
    return static_cast<double>(2 * std::log(static_cast<long double>(values.size())) * sigma * sigma);
}

Moments summarize(const std::vector<double>& values, std::size_t begin, std::size_t end)
{
    Moments m;
    const long double origin = values[begin];
    for (auto i = begin; i < end; ++i) m.extend(values[i] - origin, i - begin + 1);
    return m;
}

long double tolerance(long double left, long double right)
{
    return 32 * std::numeric_limits<long double>::epsilon() * std::max(left, right);
}

void consider(std::size_t begin, long double sse, const Optimum& prefix,
              long double penalty, Optimum& best)
{
    const long double cost = prefix.cost + sse + (begin ? penalty : 0);
    const auto count = prefix.count + 1;
    const auto tol = tolerance(best.cost, cost);
    if (best.count == 0 || cost + tol < best.cost
        || (std::abs(cost - best.cost) <= tol && count < best.count)) {
        best = {cost, count, begin};
    }
}

// Merge two nonempty groups whose means use different origins.
Moments join(Moments a, std::size_t na, Moments b, std::size_t nb, long double offset)
{
    const auto delta = offset + (b.mean - a.mean);
    const auto fraction = static_cast<long double>(nb) / (na + nb);
    return {a.mean + delta * fraction, a.sse + b.sse + delta * delta * na * fraction};
}

// The last L points are common to all admissible candidates. Build their
// moments from two blocks, with no subtraction of large prefix sums.
class TrailingWindow {
public:
    explicit TrailingWindow(std::size_t length) : suffix_(length) {}

    Moments next(const std::vector<double>& y, std::size_t start)
    {
        const auto length = suffix_.size();
        const auto shift = start % length;
        if (!shift) {
            Moments current;
            const long double anchor = y[start + length - 1];
            for (std::size_t i = length; i-- > 0;) {
                const long double x = y[start + i];
                current.extend(x - anchor, length - i);
                suffix_[i] = {current.mean + (anchor - x), current.sse};
            }
            incoming_ = {};
            return suffix_[0];
        }
        const long double anchor = y[start + length - shift];
        incoming_.extend(y[start + length - 1] - anchor, shift);
        return join(suffix_[shift], length - shift, incoming_, shift, anchor - y[start]);
    }

private:
    std::vector<Moments> suffix_;
    Moments incoming_;
};

bool keep_candidate(Candidate& old, Candidate& next, const std::vector<Optimum>& dp,
                    long double penalty, long double offset)
{
    const auto length = next.begin - old.begin;
    const auto prior = dp[old.begin].cost + old.moments.sse;
    const auto target = dp[next.begin].cost + (old.begin ? 0 : penalty);
    const auto gain = target - prior;
    const auto epsilon = (128 + 4 * length) * std::numeric_limits<long double>::epsilon();
    const auto slack = epsilon * std::max(prior, target);
    if (gain < -slack) return false; // Scalar PELT inequality.

    // At any later endpoint, the common suffix cancels. The old split can
    // beat the new one only if length * (mu - mean_old)^2 <= gain.
    const auto center = old.moments.mean;
    const auto radius = std::sqrt((gain + slack) / length);
    const auto pad = epsilon * (std::abs(center) + radius);
    old.low = std::max(old.low, center - radius - pad);
    old.high = std::min(old.high, center + radius + pad);
    if (gain > slack) {
        const auto inner = std::sqrt((gain - slack) / length) - pad - epsilon * std::abs(offset);
        const auto relative = center - offset;
        next.exclude(relative - inner, relative + inner);
    }
    return old.possible();
}

bool search(const std::vector<double>& y, const MeanShiftOptions& opt,
            MeanShiftResult& result, std::vector<Optimum>& dp)
{
    const auto length = opt.minimum_length;
    dp[0] = {0, 0, 0};
    TrailingWindow window(length);
    std::vector<Candidate> active{{0}};
    for (std::size_t j = 0; j <= y.size() - length; ++j) {
        const auto tail = window.next(y, j);
        const auto end = j + length;
        Candidate next{j};
        std::size_t kept = 0;
        for (auto& candidate : active) {
            if (result.work >= opt.work_limit) return false;
            ++result.work;
            const auto i = candidate.begin;
            const long double origin = y[i];
            if (j > i) candidate.moments.extend(y[j - 1] - origin, j - i);
            // Splitting at j first becomes feasible at this exact endpoint.
            if (j >= length && !keep_candidate(candidate, next, dp, result.penalty, y[j] - origin))
                continue;
            const auto score = j == i ? tail.sse :
                join(candidate.moments, j - i, tail, length, y[j] - origin).sse;
            consider(i, score, dp[i], result.penalty, dp[end]);
            if (&active[kept] != &candidate) active[kept] = candidate;
            ++kept;
        }
        active.resize(kept);
        if (j >= length) {
            active.push_back(next);
            consider(j, tail.sse, dp[j], result.penalty, dp[end]);
        }
    }
    return true;
}

bool search_one_cut(const std::vector<double>& x, const MeanShiftOptions& opt,
                    MeanShiftResult& result, std::vector<Optimum>& dp, long double total)
{
    // Two feasible segments, but never three. Evaluate every possible cut in
    // two linear passes rather than extending thousands of immature candidates.
    const auto n = x.size(), l = opt.minimum_length;
    dp[n] = {total, 1, 0};
    Moments prefix, suffix;
    const long double first = x.front(), last = x.back();
    for (std::size_t i = 1; i <= n - l; ++i) {
        prefix.extend(x[i - 1] - first, i);
        if (i >= l) dp[i] = {prefix.sse, 1, 0};
    }
    for (std::size_t i = 1; i <= n - l; ++i) {
        suffix.extend(x[n - i] - last, i);
        if (i >= l) {
            if (result.work >= opt.work_limit) return false;
            ++result.work;
            consider(n - i, suffix.sse, dp[n - i], result.penalty, dp[n]);
        }
    }
    return true;
}

bool collect(const std::vector<double>& values, const std::vector<Optimum>& dp,
             MeanShiftResult& result)
{
    long double sse = 0;
    long double later_offset = 0;
    for (std::size_t end = values.size(); end != 0;) {
        const auto begin = dp.empty() ? 0 : dp[end].previous;
        const auto m = summarize(values, begin, end);
        const auto mean = static_cast<double>(values[begin] + m.mean);
        const double sd = static_cast<double>(std::sqrt(m.sse / (end - begin - 1)));
        if (!std::isfinite(sd) || !std::isfinite(mean)) return false;
        if (!result.segments.empty()) {
            // Difference the anchors and offsets before rounding either mean.
            const auto anchors = static_cast<long double>(values[end]) - values[begin];
            const auto shift = static_cast<double>(anchors + (later_offset - m.mean));
            if (!std::isfinite(shift)) return false;
            result.segments.back().change_from_previous = shift;
        }
        later_offset = m.mean;
        result.segments.push_back({begin, end, mean, sd});
        sse += m.sse;
        end = begin;
    }
    std::reverse(result.segments.begin(), result.segments.end());
    result.residual_sse = static_cast<double>(sse);
    if (sse > 0 && result.residual_sse == 0) return false;
    result.objective = static_cast<double>(sse + static_cast<long double>(result.penalty)
                                                * (result.segments.size() - 1));
    return std::isfinite(result.objective);
}

}  // namespace

MeanShiftResult detect_mean_shifts(const std::vector<double>& values,
                                   const MeanShiftOptions& options)
{
    if (values.size() > max_shift_observations) return failure("shift_size");
    if (options.minimum_length < 2 || options.minimum_length > values.size() / 2)
        return failure("shift_length");
    if (!std::all_of(values.begin(), values.end(), [](double x) { return std::isfinite(x); }))
        return failure("shift_missing");
    const auto bounds = std::minmax_element(values.begin(), values.end());
    if (!std::isfinite(*bounds.second - *bounds.first)) return failure("shift_range");
    if (options.penalty && (!std::isfinite(*options.penalty) || *options.penalty <= 0))
        return failure("shift_penalty");

    MeanShiftResult result;
    result.penalty = options.penalty ? *options.penalty
        : automatic_penalty(values, result.resolution_fallback);
    const auto total = summarize(values, 0, values.size());
    if (!std::isfinite(total.sse) || !std::isfinite(result.penalty)
        || (total.sse > 0 && result.penalty == 0)) return failure("shift_range");

    std::vector<Optimum> dp;
    // No split can recover more than the total SSE.
    if (total.sse > result.penalty) {
        dp.resize(values.size() + 1);
        const bool complete = values.size() < 3 * options.minimum_length
            ? search_one_cut(values, options, result, dp, total.sse)
            : search(values, options, result, dp);
        if (!complete) return failure("shift_budget", result.work);
        // Test the selected cost, never the unsplit variance. A large clean
        // step can be resolved exactly, but an unavoidable high residual can
        // swallow the cost of another change even in extended precision.
        if (!std::isfinite(dp.back().cost)) return failure("shift_range", result.work);
        if (result.penalty <= tolerance(dp.back().cost, dp.back().cost))
            return failure("shift_precision", result.work);
    }
    if (!collect(values, dp, result)) return failure("shift_range", result.work);
    return result;
}

}  // namespace datalab::domain::statistics
