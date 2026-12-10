#include "frame_stats.hpp"

#include <chrono>
#include <iostream>

namespace dart
{
void FrameStats::record(
  const DetectionFrame & detections, const SerialSendData & data, Clock::time_point begin,
  Clock::time_point end)
{
  ++processed_;
  const double infer_ms = std::chrono::duration<double, std::milli>(end - begin).count();
  const double age_ms =
    std::chrono::duration<double, std::milli>(end - detections.captured_at).count();
  total_infer_ms_ += infer_ms;
  total_age_ms_ += age_ms;
  std::cout << "frame=" << detections.id << " detections=" << detections.detections.size()
            << " valid=" << (data.Distance >= 0) << " Pixel_Error=" << data.Pixel_Error
            << " Distance=" << data.Distance << " infer_ms=" << infer_ms << " age_ms=" << age_ms
            << '\n';
}

void FrameStats::print_summary() const
{
  const double seconds = std::chrono::duration<double>(Clock::now() - start_).count();
  std::cout << "processed=" << processed_ << " fps=" << (seconds > 0 ? processed_ / seconds : 0)
            << " mean_infer_ms=" << (processed_ ? total_infer_ms_ / processed_ : 0)
            << " mean_age_ms=" << (processed_ ? total_age_ms_ / processed_ : 0) << '\n';
}
}  // namespace dart
