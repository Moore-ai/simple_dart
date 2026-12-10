#include "foxglove_visualizer.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <foxglove/channel.hpp>
#include <foxglove/schemas.hpp>
#include <foxglove/server.hpp>
#include <iostream>
#include <mutex>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace dart
{
namespace
{
using ImageChannel = foxglove::schemas::CompressedImageChannel;
constexpr char kSerialSchema[] = R"({
  "type":"object",
  "properties":{"Distance":{"type":"number"},"Pixel_Error":{"type":"integer"}},
  "required":["Distance","Pixel_Error"]
})";
constexpr std::size_t kSerialQueueLimit = 256;
constexpr std::uint64_t kNanosecondsPerSecond = 1'000'000'000;

template <typename T>
T take_result(foxglove::FoxgloveResult<T> result)
{
  if (!result) throw std::runtime_error(foxglove::strerror(result.error()));
  return std::move(result.value());
}

foxglove::WebSocketServer make_server(
  const FoxgloveConfig & config, const foxglove::Context & context)
{
  foxglove::WebSocketServerOptions options;
  options.context = context;
  options.name = "simple_dart";
  options.host = config.host;
  options.port = static_cast<std::uint16_t>(config.port);
  return take_result(foxglove::WebSocketServer::create(std::move(options)));
}

void log_image(ImageChannel & channel, const cv::Mat & image, std::uint64_t log_time)
{
  std::vector<std::uint8_t> jpeg;
  if (!cv::imencode(".jpg", image, jpeg)) return;
  foxglove::schemas::CompressedImage message;
  message.timestamp = foxglove::schemas::Timestamp{
    static_cast<std::uint32_t>(log_time / kNanosecondsPerSecond),
    static_cast<std::uint32_t>(log_time % kNanosecondsPerSecond)};
  message.frame_id = "camera";
  message.format = "jpeg";
  const auto * bytes = reinterpret_cast<const std::byte *>(jpeg.data());
  message.data.assign(bytes, bytes + jpeg.size());
  channel.log(message, log_time);
}
void draw_detection_boxes(cv::Mat & image, const std::vector<Detection> & detections)
{
  for (const auto & detection : detections) cv::rectangle(image, detection.box, {0, 255, 0}, 2);
}
}  // namespace

struct FoxgloveVisualizer::Impl
{
  struct FrameSample
  {
    Frame frame;
    std::vector<Detection> detections;
  };

  struct SerialSample
  {
    float distance;
    int pixel_error;
    Clock::time_point sent_at;
  };

  explicit Impl(const FoxgloveConfig & config)
  : image_interval(1.0 / config.image_fps),
    server(make_server(config, context)),
    raw_image(take_result(ImageChannel::create("/raw_image", context))),
    image(take_result(ImageChannel::create("/image", context))),
    serial_send(take_result(
      foxglove::RawChannel::create(
        "/serial/send", "json",
        foxglove::Schema{
          "simple_dart.SerialSend", "jsonschema",
          reinterpret_cast<const std::byte *>(kSerialSchema), sizeof(kSerialSchema) - 1},
        context))),
    worker(&Impl::run, this)
  {
  }

  ~Impl()
  {
    {
      std::lock_guard lock(mutex);
      stopping = true;
      latest_frame.reset();
    }
    cv.notify_one();
    worker.join();
  }

  std::uint64_t log_time(Clock::time_point time) const
  {
    const auto wall_time = system_origin + (time - steady_origin);
    return std::chrono::duration_cast<std::chrono::nanoseconds>(wall_time.time_since_epoch())
      .count();
  }

  void log_serial(const SerialSample & sample)
  {
    const auto json = "{\"Distance\":" + std::to_string(sample.distance) +
                      ",\"Pixel_Error\":" + std::to_string(sample.pixel_error) + "}";
    serial_send.log(
      reinterpret_cast<const std::byte *>(json.data()), json.size(), log_time(sample.sent_at));
  }

  void run()
  {
    std::deque<SerialSample> packets;
    for (;;) {
      std::optional<FrameSample> sample;
      {
        std::unique_lock lock(mutex);
        cv.wait(lock, [&] { return stopping || latest_frame || !serial_queue.empty(); });
        if (stopping && serial_queue.empty()) return;
        sample.swap(latest_frame);
        packets.swap(serial_queue);
      }
      for (const auto & packet : packets) log_serial(packet);
      packets.clear();

      if (!sample) continue;
      try {
        const auto time = log_time(sample->frame.captured_at);
        if (raw_image.has_sinks()) log_image(raw_image, sample->frame.image, time);
        if (image.has_sinks()) {
          auto annotated = sample->frame.image.clone();
          draw_detection_boxes(annotated, sample->detections);
          log_image(image, annotated, time);
        }
      } catch (const std::exception & error) {
        std::cerr << "Foxglove image: " << error.what() << '\n';
      }
    }
  }

  const std::chrono::duration<double> image_interval;
  const Clock::time_point steady_origin = Clock::now();
  const std::chrono::system_clock::time_point system_origin = std::chrono::system_clock::now();
  foxglove::Context context = foxglove::Context::create();
  foxglove::WebSocketServer server;
  ImageChannel raw_image;
  ImageChannel image;
  foxglove::RawChannel serial_send;

  std::mutex mutex;
  std::condition_variable cv;
  Clock::time_point next_image{};
  std::optional<FrameSample> latest_frame;
  std::deque<SerialSample> serial_queue;
  bool stopping = false;
  std::thread worker;
};

FoxgloveVisualizer::FoxgloveVisualizer(const FoxgloveConfig & config)
{
  if (!config.enabled) return;
  try {
    impl_ = std::make_unique<Impl>(config);
    std::cerr << "Foxglove: ws://" << config.host << ':' << config.port << '\n';
  } catch (const std::exception & error) {
    std::cerr << "Foxglove: " << error.what() << '\n';
  }
}

FoxgloveVisualizer::~FoxgloveVisualizer() = default;

void FoxgloveVisualizer::publish_frame(
  const Frame & frame, const std::vector<Detection> & detections)
{
  if (!impl_ || (!impl_->raw_image.has_sinks() && !impl_->image.has_sinks())) return;
  const auto now = Clock::now();
  {
    std::lock_guard lock(impl_->mutex);
    if (now < impl_->next_image) return;
    impl_->next_image = now + std::chrono::duration_cast<Clock::duration>(impl_->image_interval);
    // 图像只保留最新一帧，JPEG 编码在发布线程中完成。
    impl_->latest_frame = Impl::FrameSample{frame, detections};
  }
  impl_->cv.notify_one();
}

void FoxgloveVisualizer::publish_serial_send(const SerialSendData & data, Clock::time_point sent_at)
{
  if (!impl_ || !impl_->serial_send.has_sinks()) return;
  {
    std::lock_guard lock(impl_->mutex);
    // 调试队列满时丢弃最旧的样本，避免影响串口写入。
    if (impl_->serial_queue.size() == kSerialQueueLimit) impl_->serial_queue.pop_front();
    impl_->serial_queue.push_back({data.Distance, data.Pixel_Error, sent_at});
  }
  impl_->cv.notify_one();
}
}  // namespace dart
