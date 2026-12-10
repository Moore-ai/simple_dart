#ifndef SIMPLE_DART_IO_CAMERA_CAMERA_STREAM_HPP
#define SIMPLE_DART_IO_CAMERA_CAMERA_STREAM_HPP

#include <chrono>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include "camera.hpp"
#include "tools/config.hpp"
#include "tools/types.hpp"

namespace dart
{
class CameraStream
{
public:
  explicit CameraStream(const CameraConfig & config);
  ~CameraStream();

  CaptureStatus read(Frame & frame, std::chrono::milliseconds timeout);
  void stop();
  void rethrow_capture_error();

private:
  void capture();

  std::unique_ptr<ICamera> camera_;
  std::optional<Clock::duration> offline_interval_;
  std::mutex mutex_;
  std::condition_variable cv_;
  std::optional<Frame> latest_;
  std::exception_ptr error_;
  bool stopping_ = false;
  bool done_ = false;
  std::thread thread_;
};
}  // namespace dart

#endif  // SIMPLE_DART_IO_CAMERA_CAMERA_STREAM_HPP
