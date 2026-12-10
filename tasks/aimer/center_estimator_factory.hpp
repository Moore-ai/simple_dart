#ifndef SIMPLE_DART_TASKS_AIMER_CENTER_ESTIMATOR_FACTORY_HPP
#define SIMPLE_DART_TASKS_AIMER_CENTER_ESTIMATOR_FACTORY_HPP

#include <memory>
#include <stdexcept>
#include <string>

#include "box_center_estimator.hpp"
#include "center_estimator.hpp"

namespace dart
{
inline std::unique_ptr<ITargetCenterEstimator> make_center_estimator(const std::string & type)
{
  if (type == "bbox_center") return std::make_unique<BoxCenterEstimator>();
  throw std::invalid_argument("unknown center estimator: " + type);
}
}  // namespace dart

#endif  // SIMPLE_DART_TASKS_AIMER_CENTER_ESTIMATOR_FACTORY_HPP
