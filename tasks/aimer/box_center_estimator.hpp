#ifndef SIMPLE_DART_TASKS_AIMER_BOX_CENTER_ESTIMATOR_HPP
#define SIMPLE_DART_TASKS_AIMER_BOX_CENTER_ESTIMATOR_HPP

#include "center_estimator.hpp"

namespace dart
{
class BoxCenterEstimator final : public ITargetCenterEstimator
{
public:
  std::optional<cv::Point2d> estimate(const Detection & detection) const override;
};
}  // namespace dart

#endif  // SIMPLE_DART_TASKS_AIMER_BOX_CENTER_ESTIMATOR_HPP
