// Copyright (C) 2021 RoboMaster-OSS
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// Additional modifications and features by Chengfu Zou, 2023.
//
// Copyright (C) FYT Vision Group. All rights reserved.

#ifndef SERIAL_DRIVER_FIXED_PACKET_HPP_
#define SERIAL_DRIVER_FIXED_PACKET_HPP_

// 标准库头文件
#include <cstring>
#include <cstdint>

// 定长数据包封装
// [帧头（0x05）、有效载荷、CRC8 校验值]
template <int capacity = 16>
class FixedPacket {
 public:
  FixedPacket() {
    memset(buffer_, 0, capacity);
    buffer_[0] = 0x05;             // 帧头
  }

 public:
  // 清除缓存，将数据字节和校验字节置零
  void clear() { memset(buffer_ + 1, 0, capacity - 2); }
  // 设置校验字节
  void setCheckByte(uint8_t check_byte) {
    buffer_[capacity - 1] = check_byte;
  }
  // 将数据复制到缓冲区
  void copyFrom(const void* src) { memcpy(buffer_, src, capacity); }
  // 获取缓冲区
  const uint8_t* buffer() const { return buffer_; }

  // 自定义装载数据
  template <typename T, int data_len = sizeof(T)>
  bool loadData(T const &data, int index) {
    // 越界检测
    if (index > 0 && ((index + data_len) < (capacity))) {
      memcpy(buffer_ + index, &data, data_len);
      return true;
    }
    return false;
  }

  // 自定义解析数据
  template <typename T, int data_len = sizeof(T)>
  bool unloadData(T &data, int index) {
    // 越界检测
    if (index > 0 && ((index + data_len) < (capacity))) {
      memcpy(&data, buffer_ + index, data_len);
      return true;
    }
    return false;
  }

 private:
  // 数据包缓冲区
  uint8_t buffer_[capacity];  // NOLINT
};


#endif  // SERIAL_DRIVER_FIXED_PACKET_HPP_
