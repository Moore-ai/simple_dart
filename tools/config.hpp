#ifndef SIMPLE_DART_TOOLS_CONFIG_HPP
#define SIMPLE_DART_TOOLS_CONFIG_HPP

#include <optional>
#include <string>

namespace dart
{
struct SerialConfig
{
  bool enabled = true;
  std::string device = "/dev/ttyACM0";
  int baud = 115200;
  int stale_timeout_ms = 200;
  int invalid_send_hz = 10;
  int reconnect_ms = 500;
};

struct CameraConfig
{
  std::string source = "mindvision";
  std::string sn;
  std::string path;
  double exposure_us = 3500;
  double offline_fps = 30;
  int analog_gain = 6;
  int width = 0;
  int height = 0;
  int frame_rate = 30;
  int frame_speed = 2;
  bool flip = true;
  bool loop = false;
  std::optional<int> red_gain;
  std::optional<int> green_gain;
  std::optional<int> blue_gain;
  std::optional<int> saturation;
  std::optional<int> gamma;
};

struct DetectorConfig
{
  std::string xml;
  std::string bin;
  std::string device = "CPU";
  std::string output_format = "legacy27";
  std::string roi = "full";
  int input_width = 640;
  int input_height = 384;
  int roi_width = 320;
  int roi_height = 240;
  double score_threshold = 0.5;
  double nms_threshold = 0.4;
};

struct AimerConfig
{
  std::string center_estimator = "bbox_center";
  std::optional<double> ideal_x;
  std::optional<double> ideal_y;
};

struct RuntimeConfig
{
  int max_frames = 0;
};

struct FoxgloveConfig
{
  bool enabled = true;
  std::string host = "127.0.0.1";
  int port = 8765;
  int image_fps = 30;
};

struct Config
{
  SerialConfig serial;
  CameraConfig camera;
  DetectorConfig detector;
  AimerConfig aimer;
  RuntimeConfig runtime;
  FoxgloveConfig foxglove;
};

Config load_config(const std::string & path);
}  // namespace dart

#endif  // SIMPLE_DART_TOOLS_CONFIG_HPP
