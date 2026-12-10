#include "box_center_estimator.hpp"

#include <cmath>

namespace dart
{
std::optional<cv::Point2d> BoxCenterEstimator::estimate(const Detection & detection) const
{
  const auto & box = detection.box;
  if (
    !std::isfinite(box.x) || !std::isfinite(box.y) || !std::isfinite(box.width) ||
    !std::isfinite(box.height) || box.width <= 0 || box.height <= 0)
    return std::nullopt;
  cv::Point2d center(box.x + box.width / 2, box.y + box.height / 2);
  if (!std::isfinite(center.x) || !std::isfinite(center.y)) return std::nullopt;
  return center;
}
}  // namespace dart
