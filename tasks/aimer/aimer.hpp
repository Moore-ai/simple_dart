#ifndef SIMPLE_DART_TASKS_AIMER_AIMER_HPP
#define SIMPLE_DART_TASKS_AIMER_AIMER_HPP

#include <memory>

#include "center_estimator.hpp"
#include "tools/config.hpp"
#include "tools/types.hpp"

namespace dart
{
class Aimer
{
public:
  explicit Aimer(AimerConfig config);
  AimResult aim(const DetectionFrame & frame) const;

private:
  AimerConfig config_;
  std::unique_ptr<ITargetCenterEstimator> estimator_;
};
}  // namespace dart

#endif  // SIMPLE_DART_TASKS_AIMER_AIMER_HPP
