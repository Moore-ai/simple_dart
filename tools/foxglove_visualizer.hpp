#ifndef SIMPLE_DART_TOOLS_FOXGLOVE_VISUALIZER_HPP
#define SIMPLE_DART_TOOLS_FOXGLOVE_VISUALIZER_HPP

#include <memory>

#include "io/serial/serial_struct.hpp"
#include "tools/config.hpp"
#include "tools/types.hpp"

namespace dart
{
class FoxgloveVisualizer
{
public:
  explicit FoxgloveVisualizer(const FoxgloveConfig & config);
  ~FoxgloveVisualizer();

  void publish_frame(const Frame & frame, const std::vector<Detection> & detections);
  void publish_serial_send(const SerialSendData & data, Clock::time_point sent_at);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace dart

#endif  // SIMPLE_DART_TOOLS_FOXGLOVE_VISUALIZER_HPP
