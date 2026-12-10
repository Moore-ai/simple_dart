#include <iostream>
#include <utility>

#include "serial.hpp"

namespace dart
{
SerialService::SerialService(SerialConfig config, SendObserver on_sent)
: config_(std::move(config)), on_sent_(std::move(on_sent))
{
  if (config_.enabled) thread_ = std::thread(&SerialService::run, this);
}

SerialService::~SerialService() { stop(); }
void SerialService::submit(const AimResult & result)
{
  {
    std::lock_guard<std::mutex> lock(mutex_);
    latest_ = result;
    ++generation_;
  }
  cv_.notify_all();
}

SerialSendData SerialService::submit(AimResult result, Clock::time_point evaluated_at)
{
  const auto data = command(result, evaluated_at, config_.stale_timeout_ms);
  if (data.Distance < 0) {
    result.valid = false;
    result.pixel_error = 0;
  }
  submit(result);
  return data;
}

void SerialService::stop()
{
  stopping_ = true;
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void SerialService::run()
{
  Uart uart;
  const auto send = [&](const SerialSendData & data, const std::atomic<bool> & stop) {
    if (!uart.write(encode(data), stop)) return false;
    if (on_sent_) {
      try {
        on_sent_(data, Clock::now());
      } catch (...) {
        std::cerr << "serial send observer failed\n";
        on_sent_ = {};
      }
    }
    return true;
  };
  bool connected = false;
  std::uint64_t consumed_generation = 0;
  AimResult active;
  auto retry = Clock::now(), next_invalid = Clock::now();
  const auto interval = std::chrono::milliseconds(1000 / config_.invalid_send_hz);
  while (!stopping_) {
    if (!connected) {
      if (Clock::now() < retry) {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait_until(lock, retry, [this] { return stopping_.load(); });
        continue;
      }
      connected = uart.open(config_.device, config_.baud);
      if (!connected) {
        std::cerr << "serial open: " << uart.error() << '\n';
        retry = Clock::now() + std::chrono::milliseconds(config_.reconnect_ms);
        continue;
      }
      // 丢弃本次连接建立前提交的所有结果。
      {
        std::lock_guard<std::mutex> lock(mutex_);
        consumed_generation = generation_;
      }
      active = {};
      connected = send(command(active, Clock::now(), config_.stale_timeout_ms), stopping_);
      next_invalid = Clock::now() + interval;
      if (!connected) {
        uart.close();
        retry = Clock::now() + std::chrono::milliseconds(config_.reconnect_ms);
      }
      continue;
    }
    bool changed = false;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      // 即使没有新的视觉结果，也在当前结果过期时唤醒。
      auto deadline = next_invalid;
      if (active.valid)
        deadline = std::min(
          deadline, active.captured_at + std::chrono::milliseconds(config_.stale_timeout_ms));
      cv_.wait_until(
        lock, deadline, [&] { return stopping_ || generation_ != consumed_generation; });
      if (stopping_) break;
      if (generation_ != consumed_generation) {
        active = latest_;
        consumed_generation = generation_;
        changed = true;
      }
    }
    const auto now = Clock::now();
    const auto data = command(active, now, config_.stale_timeout_ms);
    const bool expired = active.valid && data.Distance < 0;
    if (changed || expired || (data.Distance < 0 && now >= next_invalid)) {
      connected = send(data, stopping_);
      if (!connected) {
        std::cerr << "serial write: " << uart.error() << '\n';
        uart.close();
        active = {};
        retry = Clock::now() + std::chrono::milliseconds(config_.reconnect_ms);
      }
      next_invalid = Clock::now() + interval;
      if (expired) active.valid = false;
    } else if (now >= next_invalid) {
      // 每个有效视觉结果只发送一次，定时器不重发。
      next_invalid = now + interval;
    }
  }
  // 退出前尝试发送一帧无效数据，Uart::write 最多等待 50 毫秒。
  if (connected) {
    const std::atomic<bool> final_stop{false};
    send({-1, 0, false, 0}, final_stop);
  }
}
}  // namespace dart
