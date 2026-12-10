#include "command_line.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace dart
{
namespace
{
struct Options
{
  std::string config_path;
  std::string source;
  std::string input_path;
  std::string serial_device;
  std::optional<int> frames;
  std::optional<bool> serial_enabled;
  bool loop = false;
  bool check_config = false;
};

void print_help()
{
  std::cout << "simple_dart [--config FILE] [--image FILE | --video FILE] [--loop]\n"
               "            [--frames N] [--serial DEVICE | --no-serial] [--check-config]\n";
}

Options parse_options(int argc, char * argv[])
{
  Options options;
  const auto installed =
    std::filesystem::canonical("/proc/self/exe").parent_path() / "../configs/default.yaml";
  options.config_path =
    std::filesystem::exists(installed) ? installed.string() : DART_DEFAULT_CONFIG;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    const auto value = [&]() -> std::string {
      if (++i >= argc) {
        throw std::runtime_error("missing value for " + arg);
      }
      return argv[i];
    };
    if (arg == "--config") {
      options.config_path = value();
    } else if (arg == "--image" || arg == "--video") {
      options.source = arg.substr(2);
      options.input_path = std::filesystem::absolute(value()).string();
    } else if (arg == "--serial") {
      options.serial_enabled = true;
      options.serial_device = value();
    } else if (arg == "--no-serial") {
      options.serial_enabled = false;
    } else if (arg == "--frames") {
      const auto count = value();
      std::size_t used = 0;
      options.frames = std::stoi(count, &used);
      if (used != count.size() || *options.frames < 0) {
        throw std::runtime_error("invalid --frames");
      }
    } else if (arg == "--loop") {
      options.loop = true;
    } else if (arg == "--check-config") {
      options.check_config = true;
    } else {
      throw std::runtime_error("unknown argument: " + arg);
    }
  }
  return options;
}
}  // namespace

std::optional<Config> load_command_line_config(int argc, char * argv[])
{
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      print_help();
      return std::nullopt;
    }
  }
  const auto options = parse_options(argc, argv);
  auto config = load_config(options.config_path);
  if (!options.source.empty()) {
    config.camera.source = options.source;
    config.camera.path = options.input_path;
    config.camera.flip = false;
  }
  if (!options.serial_device.empty()) {
    config.serial.device = options.serial_device;
  }
  if (options.serial_enabled) {
    config.serial.enabled = *options.serial_enabled;
  }
  if (options.frames) {
    config.runtime.max_frames = *options.frames;
  }
  if (options.loop) {
    config.camera.loop = true;
  }
  if (options.check_config) {
    std::cout << "configuration valid; model=" << config.detector.xml << '\n';
    return std::nullopt;
  }
  return config;
}
}  // namespace dart
