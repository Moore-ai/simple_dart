#include <iostream>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <stdexcept>

#include "reference/reference_infer.hpp"
#include "tasks/detector/detector.hpp"

int main()
{
  try {
    dart::DetectorConfig c;
    const std::string root = DART_SOURCE_DIR;
    c.xml = root + "/assets/Katrin.xml";
    c.bin = root + "/assets/Katrin.bin";
    ReferenceInfer reference(
      {{"XML", c.xml}, {"BIN", c.bin}, {"DEVICE", "CPU"}}, c.output_format, c.score_threshold,
      c.nms_threshold);
    auto sample = cv::imread(root + "/tests/data/input.jpg");
    // [A] 要求填充量为偶数，使用满足此条件的图像进行数值对比。
    cv::resize(sample, sample, {1280, 768});
    for (const auto mode : {"full", "center"}) {
      c.roi = mode;
      dart::YoloDetector detector(c);
      dart::Frame frame{sample, 1, dart::Clock::now()};
      auto actual = detector.detect(frame).detections;
      auto roi = dart::roi_rect(sample.size(), c);
      cv::Mat input = sample(roi).clone();
      auto expected = reference.infer(input, {640, 384}, 0, false);
      if (expected.empty() || actual.size() != expected.size())
        throw std::runtime_error("detection count mismatch or no comparison targets");
      double max_box_error = 0, max_score_error = 0;
      for (std::size_t i = 0; i < actual.size(); ++i) {
        expected[i].box.x += roi.x;
        expected[i].box.y += roi.y;
        if (actual[i].class_id != expected[i].id) throw std::runtime_error("class mismatch");
        max_score_error = std::max(max_score_error, std::abs(actual[i].score - expected[i].score));
        for (auto delta :
             {actual[i].box.x - expected[i].box.x, actual[i].box.y - expected[i].box.y,
              actual[i].box.width - expected[i].box.width,
              actual[i].box.height - expected[i].box.height})
          max_box_error = std::max(max_box_error, std::abs(delta));
      }
      if (max_box_error > 0.002 || max_score_error > 0.0001)
        throw std::runtime_error("reference tolerance exceeded");
      std::cout << mode << ": count=" << actual.size() << " max_box_delta=" << max_box_error
                << " max_score_delta=" << max_score_error << '\n';
    }
    return 0;
  } catch (const std::exception & e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
