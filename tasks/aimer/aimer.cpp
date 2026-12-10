#include "aimer.hpp"

#include <cmath>
#include <limits>
#include <utility>

#include "center_estimator_factory.hpp"

namespace dart
{
Aimer::Aimer(AimerConfig config)
: config_(std::move(config)), estimator_(make_center_estimator(config_.center_estimator))
{
}

AimResult Aimer::aim(const DetectionFrame & frame) const
{
  AimResult result;
  result.id = frame.id;
  result.captured_at = frame.captured_at;
  if (frame.image_size.width <= 0 || frame.image_size.height <= 0) return result;
  result.ideal = {
    config_.ideal_x.value_or(frame.image_size.width / 2.0),
    config_.ideal_y.value_or(frame.image_size.height / 2.0)};
  if (
    !std::isfinite(result.ideal.x) || !std::isfinite(result.ideal.y) || result.ideal.x < 0 ||
    result.ideal.y < 0 || result.ideal.x >= frame.image_size.width ||
    result.ideal.y >= frame.image_size.height)
    return result;
  const Detection * best = nullptr;
  for (const auto & detection : frame.detections) {
    if (!std::isfinite(detection.score) || detection.score < 0) continue;
    auto center = estimator_->estimate(detection);
    if (
      !center || center->x < 0 || center->y < 0 || center->x >= frame.image_size.width ||
      center->y >= frame.image_size.height)
      continue;
    if (!best || detection.score > best->score) {
      best = &detection;
      result.center = *center;
    }
  }
  if (!best) return result;
  const double error = result.center.x - result.ideal.x;
  if (
    !std::isfinite(error) || error < std::numeric_limits<int>::min() ||
    error > std::numeric_limits<int>::max())
    return result;
  result.pixel_error = static_cast<int>(error);
  result.valid = true;
  return result;
}
}  // namespace dart
