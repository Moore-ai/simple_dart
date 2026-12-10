#include "config.hpp"

#include <yaml-cpp/yaml.h>

#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace dart
{
namespace
{
template <class T>
void read(const YAML::Node & yaml, const char * key, T & value)
{
  if (yaml && yaml[key]) value = yaml[key].as<T>();
}

template <class T>
void read_optional(const YAML::Node & yaml, const char * key, std::optional<T> & value)
{
  if (yaml && yaml[key] && !yaml[key].IsNull()) value = yaml[key].as<T>();
}

void require(bool ok, const char * message)
{
  if (!ok) throw std::runtime_error(message);
}
}  // namespace

Config load_config(const std::string & path)
{
  const auto base = std::filesystem::absolute(path).parent_path();
  const auto yaml = YAML::LoadFile(path);
  require(yaml.IsMap(), "configuration must be a YAML map");
  Config config;

  const auto serial_yaml = yaml["serial"];
  read(serial_yaml, "enabled", config.serial.enabled);
  read(serial_yaml, "device", config.serial.device);
  read(serial_yaml, "baud", config.serial.baud);
  read(serial_yaml, "stale_timeout_ms", config.serial.stale_timeout_ms);
  read(serial_yaml, "invalid_send_hz", config.serial.invalid_send_hz);
  read(serial_yaml, "reconnect_ms", config.serial.reconnect_ms);

  const auto camera_yaml = yaml["camera"];
  read(camera_yaml, "source", config.camera.source);
  read(camera_yaml, "sn", config.camera.sn);
  read(camera_yaml, "path", config.camera.path);
  read(camera_yaml, "exposure_us", config.camera.exposure_us);
  read(camera_yaml, "analog_gain", config.camera.analog_gain);
  read(camera_yaml, "width", config.camera.width);
  read(camera_yaml, "height", config.camera.height);
  read(camera_yaml, "frame_rate", config.camera.frame_rate);
  read(camera_yaml, "frame_speed", config.camera.frame_speed);
  read(camera_yaml, "flip", config.camera.flip);
  read(camera_yaml, "loop", config.camera.loop);
  read(camera_yaml, "offline_fps", config.camera.offline_fps);
  read_optional(camera_yaml, "red_gain", config.camera.red_gain);
  read_optional(camera_yaml, "green_gain", config.camera.green_gain);
  read_optional(camera_yaml, "blue_gain", config.camera.blue_gain);
  read_optional(camera_yaml, "saturation", config.camera.saturation);
  read_optional(camera_yaml, "gamma", config.camera.gamma);

  const auto detector_yaml = yaml["detector"];
  read(detector_yaml, "xml", config.detector.xml);
  read(detector_yaml, "bin", config.detector.bin);
  read(detector_yaml, "device", config.detector.device);
  read(detector_yaml, "output_format", config.detector.output_format);
  read(detector_yaml, "roi", config.detector.roi);
  read(detector_yaml, "input_width", config.detector.input_width);
  read(detector_yaml, "input_height", config.detector.input_height);
  read(detector_yaml, "roi_width", config.detector.roi_width);
  read(detector_yaml, "roi_height", config.detector.roi_height);
  read(detector_yaml, "score_threshold", config.detector.score_threshold);
  read(detector_yaml, "nms_threshold", config.detector.nms_threshold);

  const auto aimer_yaml = yaml["aimer"];
  read(aimer_yaml, "center_estimator", config.aimer.center_estimator);
  read_optional(aimer_yaml, "ideal_x", config.aimer.ideal_x);
  read_optional(aimer_yaml, "ideal_y", config.aimer.ideal_y);

  const auto runtime_yaml = yaml["runtime"];
  read(runtime_yaml, "max_frames", config.runtime.max_frames);

  const auto foxglove_yaml = yaml["foxglove"];
  read(foxglove_yaml, "enabled", config.foxglove.enabled);
  read(foxglove_yaml, "host", config.foxglove.host);
  read(foxglove_yaml, "port", config.foxglove.port);
  read(foxglove_yaml, "image_fps", config.foxglove.image_fps);

  require(!config.serial.device.empty(), "serial.device cannot be empty");
  require(
    config.serial.baud == 9600 || config.serial.baud == 19200 || config.serial.baud == 38400 ||
      config.serial.baud == 57600 || config.serial.baud == 115200 || config.serial.baud == 230400,
    "unsupported serial.baud");
  require(
    config.serial.stale_timeout_ms > 0 && config.serial.reconnect_ms > 0 &&
      config.serial.invalid_send_hz > 0 && config.serial.invalid_send_hz <= 1000,
    "invalid serial timing");
  require(
    config.camera.source == "mindvision" || config.camera.source == "image" ||
      config.camera.source == "video",
    "unknown camera.source");
  require(
    std::isfinite(config.camera.exposure_us) && config.camera.exposure_us > 0 &&
      config.camera.analog_gain >= 0,
    "invalid camera exposure/gain");
  require(
    config.camera.width >= 0 && config.camera.height >= 0 &&
      ((config.camera.width == 0) == (config.camera.height == 0)),
    "camera width/height must both be zero or positive");
  require(
    config.camera.frame_rate >= 0 && config.camera.frame_speed >= 0 &&
      std::isfinite(config.camera.offline_fps) && config.camera.offline_fps > 0 &&
      config.camera.offline_fps <= 1000,
    "invalid camera rate");
  require(
    config.camera.source == "mindvision" || !config.camera.path.empty(),
    "offline camera.path is required");
  require(
    config.detector.input_width > 0 && config.detector.input_height > 0,
    "invalid detector input size");
  require(
    config.detector.output_format == "legacy27" || config.detector.output_format == "xywh_conf_5xn",
    "unknown detector.output_format");
  require(config.detector.roi == "full" || config.detector.roi == "center", "unknown detector.roi");
  require(config.detector.roi_width > 0 && config.detector.roi_height > 0, "invalid ROI size");
  require(
    std::isfinite(config.detector.score_threshold) && config.detector.score_threshold >= 0 &&
      config.detector.score_threshold <= 1 && std::isfinite(config.detector.nms_threshold) &&
      config.detector.nms_threshold >= 0 && config.detector.nms_threshold <= 1,
    "invalid detector thresholds");
  require(config.aimer.center_estimator == "bbox_center", "unknown aimer.center_estimator");
  for (const auto v : {config.aimer.ideal_x, config.aimer.ideal_y})
    require(
      !v || (std::isfinite(*v) && *v >= 0), "ideal coordinates must be finite and nonnegative");
  require(config.runtime.max_frames >= 0, "runtime.max_frames cannot be negative");
  require(!config.foxglove.host.empty(), "foxglove.host cannot be empty");
  require(config.foxglove.port > 0 && config.foxglove.port <= 65535, "invalid foxglove.port");
  require(
    config.foxglove.image_fps > 0 && config.foxglove.image_fps <= 1000,
    "invalid foxglove.image_fps");
  auto resolve = [&base](std::string & v) {
    if (!v.empty()) v = (base / v).lexically_normal().string();
  };
  resolve(config.camera.path);
  resolve(config.detector.xml);
  resolve(config.detector.bin);
  require(
    std::filesystem::is_regular_file(config.detector.xml) &&
      std::filesystem::is_regular_file(config.detector.bin),
    "model XML/BIN missing");
  return config;
}
}  // namespace dart
