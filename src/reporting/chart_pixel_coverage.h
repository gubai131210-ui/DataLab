#pragma once

#include <QRectF>
#include <cmath>
#include <vector>

namespace datalab::reporting {

// A separate mask per marker type keeps overlapping alarms and highlights independent.
// Retain the original coordinates of the first point at each visible pixel.
class ChartPixelCoverage final {
public:
    ChartPixelCoverage(const QRectF& plot, double margin)
        : bounds_(plot.adjusted(-margin, -margin, margin, margin))
    {
        if (!bounds_.isValid()) return;
        const double width = std::ceil(bounds_.width()) + 1;
        const double height = std::ceil(bounds_.height()) + 1;
        // Clip without coalescing on exceptionally large print surfaces.
        if (!(width * height <= 16 * 1024 * 1024)) return;
        stride_ = static_cast<std::size_t>(width);
        seen_.resize(stride_ * static_cast<std::size_t>(height));
    }

    bool first(const QPointF& point)
    {
        if (!std::isfinite(point.x()) || !std::isfinite(point.y()) || !bounds_.contains(point)) return false;
        if (seen_.empty()) return true;
        const auto x = qRound(point.x() - bounds_.left());
        const auto y = qRound(point.y() - bounds_.top());
        const auto index = static_cast<std::size_t>(y) * stride_ + x;
        if (index >= seen_.size() || seen_[index]) return false;
        seen_[index] = true;
        return true;
    }

private:
    QRectF bounds_;
    std::size_t stride_ = 0;
    std::vector<bool> seen_;
};

} // namespace datalab::reporting
