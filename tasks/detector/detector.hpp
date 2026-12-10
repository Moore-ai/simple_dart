#ifndef SIMPLE_DART_TASKS_DETECTOR_DETECTOR_HPP
#define SIMPLE_DART_TASKS_DETECTOR_DETECTOR_HPP

#include <openvino/openvino.hpp>

#include "tools/config.hpp"
#include "tools/types.hpp"

namespace dart
{
struct Letterbox
{
  cv::Mat image;
  double scale = 1;
  int left = 0, top = 0;
};

Letterbox letterbox(const cv::Mat & image, cv::Size target);
cv::Rect roi_rect(cv::Size image, const DetectorConfig & config);
// 单独实现输出解析，便于用合成张量做回归测试。
std::vector<Detection> parse_output(
  const float * data, const ov::Shape & shape, const DetectorConfig & config,
  const Letterbox & transform, cv::Point roi_offset = {});
class YoloDetector
{
public:
  explicit YoloDetector(DetectorConfig config);
  DetectionFrame detect(const Frame & frame);

private:
  DetectorConfig config_;
  ov::Core core_;
  ov::CompiledModel model_;
  ov::InferRequest request_;
};
}  // namespace dart

#endif  // SIMPLE_DART_TASKS_DETECTOR_DETECTOR_HPP
