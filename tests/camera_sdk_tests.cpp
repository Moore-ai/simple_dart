#include <CameraApi.h>

#include <cstring>
#include <iostream>
#include <stdexcept>

#include "io/camera/camera.hpp"

// 链接时替换 SDK，在不接触硬件的情况下验证缓冲区所有权和颜色转换。
namespace
{
int releases = 0, closes = 0, mode = 0, speed_calls = 0;
BYTE pixels[] = {200, 50, 10, 20, 100, 240};
void check(bool ok, const char * message)
{
  if (!ok) throw std::runtime_error(message);
}
}  // namespace
extern "C" {
CameraSdkStatus CameraSdkInit(int) { return 0; }
CameraSdkStatus CameraEnumerateDevice(tSdkCameraDevInfo * p, int * n)
{
  *n = 1;
  std::strcpy(p->acSn, "test-sn");
  std::strcpy(p->acFriendlyName, "test");
  return 0;
}
CameraSdkStatus CameraInit(tSdkCameraDevInfo *, int, int, CameraHandle * h)
{
  *h = 1;
  return 0;
}
CameraSdkStatus CameraUnInit(CameraHandle)
{
  ++closes;
  return 0;
}
CameraSdkStatus CameraGetCapability(CameraHandle, tSdkCameraCapbility * c)
{
  c->sResolutionRange.iWidthMax = 2;
  c->sResolutionRange.iHeightMax = 1;
  return 0;
}
CameraSdkStatus CameraSetAeState(CameraHandle, BOOL) { return 0; }
CameraSdkStatus CameraSetTriggerMode(CameraHandle, int) { return 0; }
CameraSdkStatus CameraSetIspOutFormat(CameraHandle, UINT format)
{
  check(format == CAMERA_MEDIA_TYPE_RGB8, "expected RGB8 SDK output");
  return 0;
}
CameraSdkStatus CameraSetExposureTime(CameraHandle, double) { return mode == 3 ? -1 : 0; }
CameraSdkStatus CameraSetAnalogGain(CameraHandle, int) { return 0; }
CameraSdkStatus CameraGetGain(CameraHandle, int * r, int * g, int * b)
{
  *r = *g = *b = 100;
  return 0;
}
CameraSdkStatus CameraSetGain(CameraHandle, int, int, int) { return 0; }
CameraSdkStatus CameraSetSaturation(CameraHandle, int) { return 0; }
CameraSdkStatus CameraSetGamma(CameraHandle, int) { return 0; }
CameraSdkStatus CameraSetFrameRate(CameraHandle, int) { return CAMERA_STATUS_NOT_SUPPORTED; }
CameraSdkStatus CameraSetFrameSpeed(CameraHandle, int)
{
  ++speed_calls;
  return 0;
}
CameraSdkStatus CameraSetImageResolution(CameraHandle, tSdkImageResolution *) { return 0; }
CameraSdkStatus CameraPlay(CameraHandle) { return 0; }
CameraSdkStatus CameraGetImageBuffer(CameraHandle, tSdkFrameHead * info, BYTE ** raw, UINT timeout)
{
  check(timeout <= 100, "capture timeout should permit shutdown");
  if (mode == 2) return CAMERA_STATUS_TIME_OUT;
  info->iWidth = 2;
  info->iHeight = 1;
  *raw = pixels;
  return 0;
}
CameraSdkStatus CameraReleaseImageBuffer(CameraHandle, BYTE *)
{
  ++releases;
  return 0;
}
CameraSdkStatus CameraImageProcess(CameraHandle, BYTE * raw, BYTE * output, tSdkFrameHead *)
{
  if (mode == 1) return -1;
  std::memcpy(output, raw, 6);
  return 0;
}
CameraSdkStatus CameraFlipFrameBuffer(BYTE * p, tSdkFrameHead *, int flags)
{
  check(flags == 3, "flip mode");
  for (int i = 0; i < 3; ++i) std::swap(p[i], p[i + 3]);
  return 0;
}
}
int main()
{
  try {
    dart::CameraConfig c;
    c.sn = "test-sn";
    c.flip = false;
    {
      auto camera = dart::make_camera(c);
      dart::Frame f;
      check(camera->capture(f) == dart::CaptureStatus::frame, "capture success");
      check(
        releases == 1 && f.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(10, 50, 200),
        "owned BGR conversion and release");
      mode = 1;
      bool failed = false;
      try {
        camera->capture(f);
      } catch (...) {
        failed = true;
      }
      check(failed && releases == 2, "release on processing exception");
      mode = 2;
      check(
        camera->capture(f) == dart::CaptureStatus::timeout && releases == 2,
        "timeout has no buffer to release");
    }
    check(closes == 1 && speed_calls == 1, "close and USB frame speed fallback");
    mode = 3;
    bool failed = false;
    try {
      dart::make_camera(c);
    } catch (...) {
      failed = true;
    }
    check(failed && closes == 2, "constructor failure closes camera");
    mode = 0;
    c.flip = true;
    {
      auto camera = dart::make_camera(c);
      dart::Frame f;
      camera->capture(f);
      check(f.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(240, 100, 20), "flip before BGR conversion");
    }
    std::cout << "SDK ownership, failure, timeout, flip and BGR tests passed\n";
    return 0;
  } catch (const std::exception & e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
