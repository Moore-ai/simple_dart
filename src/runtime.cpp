#include "runtime.hpp"

#include <chrono>
#include <exception>
#include <stdexcept>
#include <string>

#include "io/camera/camera.hpp"
#include "io/camera/camera_stream.hpp"
#include "io/serial/serial.hpp"
#include "io/serial/serial_struct.hpp"
#include "tasks/aimer/aimer.hpp"
#include "tasks/detector/detector.hpp"
#include "tools/exiter.hpp"
#include "tools/foxglove_visualizer.hpp"
#include "tools/frame_stats.hpp"
#include "tools/types.hpp"

namespace dart
{
int run(const Config & config)
{
  Exiter exiter;
  FoxgloveVisualizer foxglove(config.foxglove);
  // 模型和相机启动期间持续发送无效帧。
  SerialService serial(config.serial, [&](const SerialSendData & data, Clock::time_point sent_at) {
    foxglove.publish_serial_send(data, sent_at);
  });
  YoloDetector detector(config.detector);
  Aimer aimer(config.aimer);
  CameraStream camera(config.camera);
  FrameStats stats;

  while (!exiter.exit()) {
    Frame frame;
    const auto status = camera.read(frame, std::chrono::milliseconds(20));
    if (status == CaptureStatus::end) break;
    if (status == CaptureStatus::timeout) continue;

    const auto begin = Clock::now();
    DetectionFrame detections;
    try {
      detections = detector.detect(frame);
    } catch (const std::exception & e) {
      // 推理失败时立即提交无效结果并报错退出，便于排查。
      serial.submit({});
      throw std::runtime_error(std::string("inference failed: ") + e.what());
    }
    const auto result = aimer.aim(detections);
    const auto now = Clock::now();
    const auto data = serial.submit(result, now);
    foxglove.publish_frame(frame, detections.detections);
    stats.record(detections, data, begin, now);
    if (config.runtime.max_frames > 0 && stats.processed() >= config.runtime.max_frames) break;
  }

  camera.stop();
  serial.stop();
  camera.rethrow_capture_error();
  stats.print_summary();
  return 0;
}
}  // namespace dart
