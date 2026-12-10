#ifndef SIMPLE_DART_IO_CAMERA_CAMERA_HPP
#define SIMPLE_DART_IO_CAMERA_CAMERA_HPP

#include <memory>

#include "tools/config.hpp"
#include "tools/types.hpp"

namespace dart
{
enum class CaptureStatus
{
  frame,
  timeout,
  end
};

class ICamera
{
public:
  virtual ~ICamera() = default;
  virtual CaptureStatus capture(Frame & frame) = 0;
};

std::unique_ptr<ICamera> make_camera(const CameraConfig & config);
}  // namespace dart

#endif  // SIMPLE_DART_IO_CAMERA_CAMERA_HPP
