// 协议布局和 CRC 多项式来自 [A] 的 rm_serial_driver。
// Copyright (C) 2021 RoboMaster-OSS; Chengfu Zou, 2023; FYT Vision Group.
// 采用 Apache-2.0 许可证，见 thirdparty/SERIAL_LICENSE。
#include <cstring>
#include <limits>
#include <stdexcept>

#include "serial.hpp"

namespace dart
{
static_assert(sizeof(float) == 4 && sizeof(int) == 4 && sizeof(bool) == 1);
static_assert(sizeof(SerialSendData) == 13 && sizeof(SerialReceiveData) == 12);
static_assert(std::numeric_limits<float>::is_iec559);
std::uint8_t crc8(const std::uint8_t * data, std::size_t size)
{
  std::uint8_t crc = 0;
  for (std::size_t i = 0; i < size; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
  }
  return crc;
}

Packet encode(const SerialSendData & data)
{
  const std::uint16_t endian = 1;
  if (*reinterpret_cast<const std::uint8_t *>(&endian) != 1)
    throw std::runtime_error("protocol requires little-endian host");
  Packet packet{};
  packet[0] = 0x05;
  std::memcpy(packet.data() + 1, &data.Distance, 4);
  std::memcpy(packet.data() + 5, &data.Pixel_Error, 4);
  packet[9] = data.Debug_Mode ? 1 : 0;
  std::memcpy(packet.data() + 10, &data.Shoot_Force_Set, 4);
  packet[14] = crc8(packet.data() + 1, 13);
  return packet;
}

SerialSendData command(const AimResult & result, Clock::time_point now, int stale_timeout_ms)
{
  const bool valid = result.valid && result.captured_at <= now &&
                     now - result.captured_at < std::chrono::milliseconds(stale_timeout_ms);
  return {valid ? 25.0f : -1.0f, valid ? result.pixel_error : 0, false, 0};
}

std::vector<SerialReceiveData> PacketDecoder::feed(const std::uint8_t * bytes, std::size_t size)
{
  std::vector<SerialReceiveData> result;
  // 逐字节扫描，即使输入块很大，缓冲区也最多保留一个未收全的数据包。
  for (std::size_t i = 0; i < size; ++i) {
    buffer_.push_back(bytes[i]);
    while (!buffer_.empty() && buffer_.front() != 0x05) buffer_.erase(buffer_.begin());
    if (buffer_.size() < 15) continue;
    if (crc8(buffer_.data() + 1, 13) == buffer_[14]) {
      SerialReceiveData data{};
      std::memcpy(&data.Shoot_Force_Init, buffer_.data() + 1, 4);
      std::memcpy(&data.Shoot_Force_Cur, buffer_.data() + 5, 4);
      std::memcpy(&data.Shoot_Vel, buffer_.data() + 9, 4);
      result.push_back(data);
      buffer_.clear();
    } else {
      buffer_.erase(buffer_.begin());
      while (!buffer_.empty() && buffer_.front() != 0x05) buffer_.erase(buffer_.begin());
    }
  }
  return result;
}
}  // namespace dart
