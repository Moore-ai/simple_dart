// MindVision SDK 调用流程改编自 ChenJun（2022），采用 MIT 许可证。
// 许可证见 thirdparty/MINDVISION_DRIVER_LICENSE。
#include "camera.hpp"

#include <CameraApi.h>

#include <cstring>
#include <iostream>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>
#include <stdexcept>
#include <utility>

namespace dart
{
namespace
{
void check(int status, const char * call)
{
  if (status != CAMERA_STATUS_SUCCESS)
    throw std::runtime_error(std::string(call) + ": SDK status " + std::to_string(status));
}

class MindVisionCamera final : public ICamera
{
public:
  explicit MindVisionCamera(const CameraConfig & config) : config_(config)
  {
    try {
      check(CameraSdkInit(1), "CameraSdkInit");
      tSdkCameraDevInfo devices[16]{};
      int count = 16;
      check(CameraEnumerateDevice(devices, &count), "CameraEnumerateDevice");
      if (count <= 0) throw std::runtime_error("no MindVision camera found");
      tSdkCameraDevInfo * selected = nullptr;
      for (int i = 0; i < count; ++i)
        if (config.sn.empty() || config.sn == devices[i].acSn) {
          selected = &devices[i];
          break;
        }
      if (!selected) throw std::runtime_error("camera SN not found: " + config.sn);
      check(CameraInit(selected, -1, -1, &handle_), "CameraInit");
      opened_ = true;
      std::cerr << "MindVision: " << selected->acFriendlyName << " SN=" << selected->acSn << '\n';
      tSdkCameraCapbility capability{};
      check(CameraGetCapability(handle_, &capability), "CameraGetCapability");
      rgb_.resize(
        static_cast<std::size_t>(capability.sResolutionRange.iWidthMax) *
        capability.sResolutionRange.iHeightMax * 3);
      check(CameraSetAeState(handle_, FALSE), "CameraSetAeState");
      check(CameraSetTriggerMode(handle_, 0), "CameraSetTriggerMode");
      check(CameraSetIspOutFormat(handle_, CAMERA_MEDIA_TYPE_RGB8), "CameraSetIspOutFormat");
      check(CameraSetExposureTime(handle_, config.exposure_us), "CameraSetExposureTime");
      check(CameraSetAnalogGain(handle_, config.analog_gain), "CameraSetAnalogGain");
      if (config.red_gain || config.green_gain || config.blue_gain) {
        int r, g, b;
        check(CameraGetGain(handle_, &r, &g, &b), "CameraGetGain");
        check(
          CameraSetGain(
            handle_, config.red_gain.value_or(r), config.green_gain.value_or(g),
            config.blue_gain.value_or(b)),
          "CameraSetGain");
      }
      if (config.saturation)
        check(CameraSetSaturation(handle_, *config.saturation), "CameraSetSaturation");
      if (config.gamma) check(CameraSetGamma(handle_, *config.gamma), "CameraSetGamma");
      const int rate_status = CameraSetFrameRate(handle_, config.frame_rate);
      if (rate_status == CAMERA_STATUS_NOT_SUPPORTED)
        check(CameraSetFrameSpeed(handle_, config.frame_speed), "CameraSetFrameSpeed");
      else
        check(rate_status, "CameraSetFrameRate");
      if (config.width > 0) {
        tSdkImageResolution resolution{};
        resolution.iIndex = 0xff;
        resolution.iWidth = resolution.iWidthFOV = config.width;
        resolution.iHeight = resolution.iHeightFOV = config.height;
        check(CameraSetImageResolution(handle_, &resolution), "CameraSetImageResolution");
      }
      check(CameraPlay(handle_), "CameraPlay");
    } catch (...) {
      close();
      throw;
    }
  }
  ~MindVisionCamera() override { close(); }
  CaptureStatus capture(Frame & frame) override
  {
    tSdkFrameHead info{};
    BYTE * raw = nullptr;
    const int status = CameraGetImageBuffer(handle_, &info, &raw, 100);
    if (status == CAMERA_STATUS_TIME_OUT) return CaptureStatus::timeout;
    check(status, "CameraGetImageBuffer");
    struct Guard
    {
      int handle;
      BYTE * raw;
      ~Guard() { CameraReleaseImageBuffer(handle, raw); }
    } guard{handle_, raw};
    const auto captured = Clock::now();
    if (
      info.iWidth <= 0 || info.iHeight <= 0 ||
      static_cast<std::size_t>(info.iWidth) * info.iHeight * 3 > rgb_.size())
      throw std::runtime_error("SDK returned invalid frame dimensions");
    check(CameraImageProcess(handle_, raw, rgb_.data(), &info), "CameraImageProcess");
    if (config_.flip) check(CameraFlipFrameBuffer(rgb_.data(), &info, 3), "CameraFlipFrameBuffer");
    cv::Mat rgb(info.iHeight, info.iWidth, CV_8UC3, rgb_.data());
    // 释放 SDK 缓冲区前，将像素写入帧自己的内存。
    cv::cvtColor(rgb, frame.image, cv::COLOR_RGB2BGR);
    frame.captured_at = captured;
    frame.id = ++id_;
    return CaptureStatus::frame;
  }

private:
  void close()
  {
    if (opened_) {
      CameraUnInit(handle_);
      opened_ = false;
    }
  }
  CameraConfig config_;
  int handle_ = 0;
  bool opened_ = false;
  std::vector<BYTE> rgb_;
  std::uint64_t id_ = 0;
};

class OfflineCamera final : public ICamera
{
public:
  explicit OfflineCamera(CameraConfig config) : config_(std::move(config))
  {
    if (config_.source == "image") {
      image_ = cv::imread(config_.path, cv::IMREAD_COLOR);
      if (image_.empty()) throw std::runtime_error("cannot read image: " + config_.path);
    } else if (!video_.open(config_.path))
      throw std::runtime_error("cannot open video: " + config_.path);
  }
  CaptureStatus capture(Frame & frame) override
  {
    if (config_.source == "image") {
      if (id_ && !config_.loop) return CaptureStatus::end;
      frame.image = image_.clone();
    } else if (!video_.read(frame.image) || frame.image.empty()) {
      if (!config_.loop) return CaptureStatus::end;
      video_.set(cv::CAP_PROP_POS_FRAMES, 0);
      if (!video_.read(frame.image) || frame.image.empty())
        throw std::runtime_error("cannot rewind video");
    }
    if (config_.flip) cv::flip(frame.image, frame.image, -1);
    frame.id = ++id_;
    frame.captured_at = Clock::now();
    return CaptureStatus::frame;
  }

private:
  CameraConfig config_;
  cv::Mat image_;
  cv::VideoCapture video_;
  std::uint64_t id_ = 0;
};
}  // namespace

std::unique_ptr<ICamera> make_camera(const CameraConfig & config)
{
  if (config.source == "mindvision") return std::make_unique<MindVisionCamera>(config);
  return std::make_unique<OfflineCamera>(config);
}
}  // namespace dart
