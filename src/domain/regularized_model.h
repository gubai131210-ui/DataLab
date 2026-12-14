#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace datalab::domain {

// A mean may fall between representable sensor values. Retain its correction
// separately so prediction never needs the original observation used as origin.
struct RegressionCenter {
    double mean = 0;
    double correction = 0;

    static RegressionCenter from_offsets(long double origin, long double offset)
    {
        const double rounded = static_cast<double>(origin + offset);
        const long double residual = std::abs(origin) >= std::abs(offset)
            ? (origin - rounded) + offset : (offset - rounded) + origin;
        return {rounded, static_cast<double>(residual)};
    }

    bool finite() const { return std::isfinite(mean) && std::isfinite(correction); }
};

struct RegressionFeature {
    std::string name;
    RegressionCenter center;
    double slope = 0;
};

struct FittedRegularizedModel {
    std::string method;
    std::string response;
    std::size_t training_rows = 0;
    double penalty = 0;
    double l1_ratio = 0;
    RegressionCenter response_center;
    std::vector<RegressionFeature> features;

    bool valid() const
    {
        if (training_rows < 3 || features.empty() || !response_center.finite()
            || !std::isfinite(penalty) || penalty <= 0 || !(l1_ratio >= 0 && l1_ratio <= 1)
            || !(method == "elastic_net" || (method == "ridge" && l1_ratio == 0)
                 || (method == "lasso" && l1_ratio == 1))) {
            return false;
        }
        for (const auto& feature : features) {
            if (!feature.center.finite() || !std::isfinite(feature.slope)) {
                return false;
            }
        }
        return true;
    }
};

enum class PredictionStatus { predicted, excluded, missing, invalid, overflow };

struct PredictionRow {
    std::uint64_t label = 0;
    double prediction = 0;
    PredictionStatus status = PredictionStatus::missing;
};

inline const char* prediction_status_text(PredictionStatus status)
{
    switch (status) {
    case PredictionStatus::predicted: return "已预测";
    case PredictionStatus::excluded: return "已排除";
    case PredictionStatus::missing: return "缺少数值";
    case PredictionStatus::invalid: return "无效数值";
    case PredictionStatus::overflow: return "数值超出范围";
    }
    return "未知状态";
}

}  // namespace datalab::domain
