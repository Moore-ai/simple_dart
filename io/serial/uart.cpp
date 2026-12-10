#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "serial.hpp"

namespace dart
{
Uart::~Uart() { close(); }
void Uart::close()
{
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
}

bool Uart::open(const std::string & path, int baud)
{
  close();
  speed_t speed;
  switch (baud) {
    case 9600:
      speed = B9600;
      break;
    case 19200:
      speed = B19200;
      break;
    case 38400:
      speed = B38400;
      break;
    case 57600:
      speed = B57600;
      break;
    case 115200:
      speed = B115200;
      break;
    case 230400:
      speed = B230400;
      break;
    default:
      error_ = "unsupported baud rate";
      return false;
  }
  fd_ = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  auto fail = [this]() {
    error_ = std::strerror(errno);
    close();
    return false;
  };
  if (fd_ < 0) return fail();
  termios settings{};
  if (tcgetattr(fd_, &settings) < 0) return fail();
  cfmakeraw(&settings);
  settings.c_cflag =
    (settings.c_cflag & ~(CSIZE | PARENB | CSTOPB | CRTSCTS)) | CS8 | CLOCAL | CREAD;
  settings.c_iflag &= ~(IXON | IXOFF | IXANY);
  settings.c_cc[VMIN] = 0;
  settings.c_cc[VTIME] = 0;
  if (
    cfsetispeed(&settings, speed) < 0 || cfsetospeed(&settings, speed) < 0 ||
    tcsetattr(fd_, TCSANOW, &settings) < 0)
    return fail();
  tcflush(fd_, TCIOFLUSH);
  error_.clear();
  return true;
}

bool Uart::write(const Packet & packet, const std::atomic<bool> & stop)
{
  const auto deadline = Clock::now() + std::chrono::milliseconds(50);
  std::size_t offset = 0;
  while (offset < packet.size() && !stop) {
    if (Clock::now() >= deadline) {
      error_ = "write timeout";
      return false;
    }
    pollfd fd{fd_, POLLOUT, 0};
    const int ready = poll(&fd, 1, 5);
    if (ready < 0) {
      if (errno == EINTR) continue;
      error_ = std::strerror(errno);
      return false;
    }
    if (!ready) continue;
    if (fd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
      error_ = "device disconnected";
      return false;
    }
    const auto written = ::write(fd_, packet.data() + offset, packet.size() - offset);
    if (written > 0)
      offset += static_cast<std::size_t>(written);
    else if (written < 0 && errno != EINTR && errno != EAGAIN) {
      error_ = std::strerror(errno);
      return false;
    }
  }
  return offset == packet.size();
}
}  // namespace dart
