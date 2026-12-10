#include "camera_stream.hpp"

#include <utility>

namespace dart
{
CameraStream::CameraStream(const CameraConfig & config) : camera_(make_camera(config))
{
  if (config.source != "mindvision") {
    offline_interval_ = std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(1 / config.offline_fps));
  }
  thread_ = std::thread(&CameraStream::capture, this);
}

CameraStream::~CameraStream() { stop(); }

CaptureStatus CameraStream::read(Frame & frame, std::chrono::milliseconds timeout)
{
  std::unique_lock lock(mutex_);
  if (!cv_.wait_for(lock, timeout, [this] { return latest_ || done_; })) {
    return CaptureStatus::timeout;
  }
  if (!latest_) return CaptureStatus::end;
  frame = std::move(*latest_);
  latest_.reset();
  return CaptureStatus::frame;
}

void CameraStream::stop()
{
  {
    std::lock_guard lock(mutex_);
    stopping_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void CameraStream::rethrow_capture_error()
{
  std::lock_guard lock(mutex_);
  if (error_) std::rethrow_exception(error_);
}

void CameraStream::capture()
{
  std::exception_ptr error;
  try {
    auto next = Clock::now();
    std::unique_lock lock(mutex_);
    while (!stopping_) {
      Frame frame;
      lock.unlock();
      const auto status = camera_->capture(frame);
      lock.lock();
      if (status == CaptureStatus::end) break;
      if (status == CaptureStatus::timeout) continue;

      // 只保留最新帧，避免处理较慢时积压。
      latest_ = std::move(frame);
      cv_.notify_all();
      if (offline_interval_) {
        next += *offline_interval_;
        cv_.wait_until(lock, next, [this] { return stopping_; });
      }
    }
  } catch (...) {
    error = std::current_exception();
  }
  {
    std::lock_guard lock(mutex_);
    error_ = error;
    done_ = true;
  }
  cv_.notify_all();
}
}  // namespace dart
