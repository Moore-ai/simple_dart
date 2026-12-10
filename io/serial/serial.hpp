#ifndef SIMPLE_DART_IO_SERIAL_SERIAL_HPP
#define SIMPLE_DART_IO_SERIAL_SERIAL_HPP

#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

#include "serial_struct.hpp"
#include "tools/config.hpp"
#include "tools/types.hpp"

namespace dart
{
using Packet = std::array<std::uint8_t, 15>;
std::uint8_t crc8(const std::uint8_t * data, std::size_t size);
Packet encode(const SerialSendData & data);
SerialSendData command(const AimResult & result, Clock::time_point now, int stale_timeout_ms);
class PacketDecoder
{
public:
  std::vector<SerialReceiveData> feed(const std::uint8_t * bytes, std::size_t size);

private:
  std::vector<std::uint8_t> buffer_;
};

class Uart
{
public:
  Uart() = default;
  ~Uart();
  Uart(const Uart &) = delete;
  Uart & operator=(const Uart &) = delete;
  bool open(const std::string & device, int baud);
  void close();
  bool write(const Packet & packet, const std::atomic<bool> & stop);
  const std::string & error() const { return error_; }

private:
  int fd_ = -1;
  std::string error_;
};

class SerialService
{
public:
  using SendObserver = std::function<void(const SerialSendData &, Clock::time_point)>;

  explicit SerialService(SerialConfig config, SendObserver on_sent = {});
  ~SerialService();
  void submit(const AimResult & result);
  SerialSendData submit(AimResult result, Clock::time_point evaluated_at);
  void stop();

private:
  void run();
  SerialConfig config_;
  SendObserver on_sent_;
  std::atomic<bool> stopping_{false};
  std::mutex mutex_;
  std::condition_variable cv_;
  AimResult latest_;
  std::uint64_t generation_ = 0;
  std::thread thread_;
};
}  // namespace dart

#endif  // SIMPLE_DART_IO_SERIAL_SERIAL_HPP
