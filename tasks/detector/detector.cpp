// 预处理、后处理和旧版类别筛选移植自 [A]/object_detection_openvino。
#include "detector.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <opencv2/dnn.hpp>
#include <opencv2/imgproc.hpp>
#include <openvino/core/preprocess/pre_post_process.hpp>
#include <stdexcept>
#include <utility>

namespace dart
{
Letterbox letterbox(const cv::Mat & image, cv::Size target)
{
  if (image.empty() || image.type() != CV_8UC3 || target.width <= 0 || target.height <= 0)
    throw std::invalid_argument("letterbox requires BGR8 image and positive target");
  Letterbox transform;
  // 沿用 [A] 的浮点缩放和截断方式，填充为奇数时将多出的一像素放在右侧或下侧。
  const float scale = std::min(
    static_cast<float>(target.width) / image.cols, static_cast<float>(target.height) / image.rows);
  transform.scale = scale;
  const int width = std::clamp(static_cast<int>(image.cols * scale), 1, target.width);
  const int height = std::clamp(static_cast<int>(image.rows * scale), 1, target.height);
  transform.left = (target.width - width) / 2;
  transform.top = (target.height - height) / 2;
  cv::Mat resized;
  cv::resize(image, resized, {width, height});
  cv::copyMakeBorder(
    resized, transform.image, transform.top, target.height - height - transform.top, transform.left,
    target.width - width - transform.left, cv::BORDER_CONSTANT, {114, 114, 114});
  return transform;
}

cv::Rect roi_rect(cv::Size size, const DetectorConfig & config)
{
  if (config.roi == "full") return {0, 0, size.width, size.height};
  const int w = std::min(config.roi_width, size.width),
            h = std::min(config.roi_height, size.height);
  return {(size.width - w) / 2, (size.height - h) / 2, w, h};
}

std::vector<Detection> parse_output(
  const float * output_data, const ov::Shape & shape, const DetectorConfig & config,
  const Letterbox & transform, cv::Point offset)
{
  if (shape.size() != 3 || shape[0] != 1)
    throw std::runtime_error("output must be rank 3 with batch 1");
  if (
    (config.output_format == "legacy27" && shape[2] < 14) ||
    (config.output_format == "xywh_conf_5xn" && shape[1] != 5))
    throw std::runtime_error("output shape does not match configured format");
  if (config.output_format != "legacy27" && config.output_format != "xywh_conf_5xn")
    throw std::runtime_error("unknown output format");
  std::vector<Detection> candidates;
  std::vector<cv::Rect> boxes;
  std::vector<float> scores;
  auto add = [&](float x, float y, float w, float h, float score) {
    if (
      !std::isfinite(score) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
      !std::isfinite(h) || w <= 0 || h <= 0)
      return;
    // 原版 NMS 使用整数框，跳过无法安全转换为整数的值。
    const double left = static_cast<double>(x) - w / 2.0, top = static_cast<double>(y) - h / 2.0;
    constexpr double bound = std::numeric_limits<int>::max() / 4.0;
    if (std::abs(left) > bound || std::abs(top) > bound || w > bound || h > bound) return;
    candidates.push_back({{left, top, w, h}, score, 8});
    boxes.emplace_back(
      static_cast<int>(left), static_cast<int>(top), static_cast<int>(w), static_cast<int>(h));
    scores.push_back(score);
  };
  if (config.output_format == "legacy27") {
    for (std::size_t i = 0; i < shape[1]; ++i) {
      const float * row = output_data + i * shape[2];
      if (!(row[4] >= config.score_threshold)) continue;
      int id = 0;
      float best = row[5];
      for (int k = 1; k < 9; ++k)
        if (row[5 + k] > best) {
          best = row[5 + k];
          id = k;
        }
      if (id != 8 || !(best >= config.score_threshold)) continue;
      add(row[0], row[1], row[2], row[3], row[4]);
    }
  } else {
    const std::size_t n = shape[2];
    for (std::size_t i = 0; i < n; ++i)
      if (output_data[4 * n + i] >= config.score_threshold)
        add(
          output_data[i], output_data[n + i], output_data[2 * n + i], output_data[3 * n + i],
          output_data[4 * n + i]);
  }
  std::vector<int> kept;
  cv::dnn::NMSBoxes(
    boxes, scores, static_cast<float>(config.score_threshold),
    static_cast<float>(config.nms_threshold), kept);
  std::vector<Detection> result;
  for (int i : kept) {
    auto d = candidates[i];
    d.box.x = (d.box.x - transform.left) / transform.scale + offset.x;
    d.box.y = (d.box.y - transform.top) / transform.scale + offset.y;
    d.box.width /= transform.scale;
    d.box.height /= transform.scale;
    result.push_back(d);
  }
  return result;
}

YoloDetector::YoloDetector(DetectorConfig config) : config_(std::move(config))
{
  auto model = core_.read_model(config_.xml, config_.bin);
  const auto shape = model->input().get_shape();
  if (
    shape != ov::Shape{
               1, 3, static_cast<std::size_t>(config_.input_height),
               static_cast<std::size_t>(config_.input_width)})
    throw std::runtime_error(
      "model input must be NCHW batch 1 and match configured input_width/input_height");
  ov::preprocess::PrePostProcessor preprocessing(model);
  preprocessing.input()
    .tensor()
    .set_element_type(ov::element::u8)
    .set_layout("NHWC")
    .set_color_format(ov::preprocess::ColorFormat::BGR);
  preprocessing.input()
    .preprocess()
    .convert_element_type(ov::element::f32)
    .convert_color(ov::preprocess::ColorFormat::RGB)
    .scale({255.f, 255.f, 255.f});
  preprocessing.input().model().set_layout("NCHW");
  for (std::size_t i = 0; i < model->outputs().size(); ++i)
    preprocessing.output(i).tensor().set_element_type(ov::element::f32);
  model_ = core_.compile_model(preprocessing.build(), config_.device);
  request_ = model_.create_infer_request();
  // 预热阶段不产生瞄准指令。
  cv::Mat warm(config_.input_height, config_.input_width, CV_8UC3, cv::Scalar(114, 114, 114));
  ov::Tensor input(ov::element::u8, model_.input().get_shape(), warm.data);
  request_.set_input_tensor(input);
  request_.infer();
  const auto output = request_.get_output_tensor(0);
  Letterbox identity;
  (void)parse_output(output.data<const float>(), output.get_shape(), config_, identity);
}

DetectionFrame YoloDetector::detect(const Frame & frame)
{
  const auto roi = roi_rect(frame.image.size(), config_);
  auto transform = letterbox(frame.image(roi), {config_.input_width, config_.input_height});
  ov::Tensor input(ov::element::u8, model_.input().get_shape(), transform.image.data);
  request_.set_input_tensor(input);
  request_.infer();
  const auto output = request_.get_output_tensor(0);
  return {
    parse_output(output.data<const float>(), output.get_shape(), config_, transform, roi.tl()),
    frame.image.size(), frame.id, frame.captured_at};
}
}  // namespace dart
