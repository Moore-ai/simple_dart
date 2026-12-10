#ifndef SIMPLE_DART_TOOLS_TYPES_HPP
#define SIMPLE_DART_TOOLS_TYPES_HPP

#include <chrono>
#include <cstdint>
#include <opencv2/core.hpp>
#include <vector>

namespace dart
{
using Clock = std::chrono::steady_clock;
struct Frame
{
  cv::Mat image;  // 帧自行持有的 BGR8 像素，包含翻转后的整幅图像。
  std::uint64_t id = 0;
  Clock::time_point captured_at{};
};

struct Detection
{
  cv::Rect2d box;
  double score = 0;
  int class_id = 8;
};

struct DetectionFrame
{
  std::vector<Detection> detections;
  cv::Size image_size;
  std::uint64_t id = 0;
  Clock::time_point captured_at{};
};

struct AimResult
{
  bool valid = false;
  int pixel_error = 0;
  cv::Point2d center{};
  cv::Point2d ideal{};
  std::uint64_t id = 0;
  Clock::time_point captured_at{};
};
}  // namespace dart

#endif  // SIMPLE_DART_TOOLS_TYPES_HPP
