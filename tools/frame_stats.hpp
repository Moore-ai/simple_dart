#ifndef SIMPLE_DART_TOOLS_FRAME_STATS_HPP
#define SIMPLE_DART_TOOLS_FRAME_STATS_HPP

#include "io/serial/serial_struct.hpp"
#include "tools/types.hpp"

namespace dart
{
class FrameStats
{
public:
  void record(
    const DetectionFrame & detections, const SerialSendData & data, Clock::time_point begin,
    Clock::time_point end);
  int processed() const { return processed_; }
  void print_summary() const;

private:
  Clock::time_point start_ = Clock::now();
  int processed_ = 0;
  double total_infer_ms_ = 0;
  double total_age_ms_ = 0;
};
}  // namespace dart

#endif  // SIMPLE_DART_TOOLS_FRAME_STATS_HPP
