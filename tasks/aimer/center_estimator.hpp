#ifndef SIMPLE_DART_TASKS_AIMER_CENTER_ESTIMATOR_HPP
#define SIMPLE_DART_TASKS_AIMER_CENTER_ESTIMATOR_HPP

#include <optional>

#include "tools/types.hpp"

namespace dart
{
class ITargetCenterEstimator
{
public:
  virtual ~ITargetCenterEstimator() = default;
  virtual std::optional<cv::Point2d> estimate(const Detection & detection) const = 0;
};
}  // namespace dart

#endif  // SIMPLE_DART_TASKS_AIMER_CENTER_ESTIMATOR_HPP
