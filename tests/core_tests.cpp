#include <poll.h>
#include <pty.h>
#include <unistd.h>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <opencv2/videoio.hpp>
#include <stdexcept>

#include "io/camera/camera.hpp"
#include "io/serial/serial.hpp"
#include "reference/crc_table.hpp"
#include "reference/fixed_packet.hpp"
#include "tasks/aimer/aimer.hpp"
#include "tasks/aimer/center_estimator_factory.hpp"
#include "tasks/detector/detector.hpp"
#include "tools/config.hpp"

// 在实际 UART 写入路径中模拟部分写入和暂时性的系统调用失败。
std::atomic<int> write_faults{0};
extern "C" ssize_t __real_write(int, const void *, size_t);
extern "C" ssize_t __wrap_write(int fd, const void * data, size_t size)
{
  int mode = write_faults.load();
  if (mode == 1 || mode == 2) {
    write_faults = mode + 1;
    errno = (mode == 1 ? EINTR : EAGAIN);
    return -1;
  }
  if (mode == 3) size = std::min(size, size_t{2});
  if (mode == 4) {
    errno = EIO;
    return -1;
  }
  return __real_write(fd, data, size);
}
using namespace dart;
void check(bool ok, const char * what)
{
  if (!ok) throw std::runtime_error(what);
}
void near(double actual, double expected, double tolerance = 1e-5)
{
  check(std::abs(actual - expected) < tolerance, "numeric mismatch");
}
void throws(const std::function<void()> & f)
{
  bool threw = false;
  try {
    f();
  } catch (const std::exception &) {
    threw = true;
  }
  check(threw, "expected exception");
}
Packet reference(const SerialSendData & d)
{
  FixedPacket<15> p;
  p.loadData(d.Distance, 1);
  p.loadData(d.Pixel_Error, 5);
  p.loadData(d.Debug_Mode, 9);
  p.loadData(d.Shoot_Force_Set, 10);
  std::uint8_t crc = 0;
  for (int i = 1; i <= 13; ++i) crc = reference_crc_table[p.buffer()[i] ^ crc];
  p.setCheckByte(crc);
  Packet result;
  std::memcpy(result.data(), p.buffer(), 15);
  return result;
}
void protocol()
{
  for (int i = 0; i < 256; ++i) {
    const auto byte = static_cast<std::uint8_t>(i);
    check(crc8(&byte, 1) == reference_crc_table[i], "CRC table mismatch");
  }
  for (const auto d :
       {SerialSendData{25, -100, false, 0},
        {25, 0, false, 0},
        {25, 100, false, 0},
        {-1, 0, false, 0},
        {25, -1, false, 0}})
    check(encode(d) == reference(d), "wire mismatch with [A]");
  auto now = Clock::now();
  AimResult r;
  r.valid = true;
  r.captured_at = now;
  r.pixel_error = -1;
  check(
    command(r, now, 200).Distance == 25 && command(r, now, 200).Pixel_Error == -1,
    "valid negative one");
  r.pixel_error = 0;
  check(command(r, now, 200).Distance == 25, "valid zero");
  check(command(r, now + std::chrono::milliseconds(200), 200).Distance == -1, "expiry boundary");
  check(command(r, now - std::chrono::milliseconds(1), 200).Distance == -1, "future time");
  r.valid = false;
  check(command(r, now, 200).Pixel_Error == 0, "invalid placeholder");
  Packet rx{};
  rx[0] = 5;
  int init = 123, cur = -20;
  float velocity = 3.5f;
  std::memcpy(rx.data() + 1, &init, 4);
  std::memcpy(rx.data() + 5, &cur, 4);
  std::memcpy(rx.data() + 9, &velocity, 4);
  rx[14] = crc8(rx.data() + 1, 13);
  auto bad = rx;
  bad[4] ^= 1;
  PacketDecoder decoder;
  std::vector<std::uint8_t> input{0xff, 5, 0, 0};
  input.insert(input.end(), bad.begin(), bad.end());
  input.insert(input.end(), rx.begin(), rx.end());
  input.insert(input.end(), rx.begin(), rx.end());
  std::vector<SerialReceiveData> all;
  for (auto b : input) {
    auto d = decoder.feed(&b, 1);
    all.insert(all.end(), d.begin(), d.end());
  }
  check(
    all.size() == 2 && all[0].Shoot_Force_Init == init && all[0].Shoot_Force_Cur == cur,
    "stream resynchronization");
  near(all[1].Shoot_Vel, 3.5);
}
void aiming()
{
  Aimer a({});
  DetectionFrame f;
  f.image_size = {640, 480};
  f.captured_at = Clock::now();
  auto box = [&](double x) {
    f.detections = {{{x - 10, 230, 20, 20}, 0.9, 8}};
    return a.aim(f);
  };
  auto r = box(320);
  check(r.valid && r.pixel_error == 0, "center should be valid");
  check(box(310).pixel_error == -10 && box(330).pixel_error == 10, "error direction");
  check(box(319).valid && box(319).pixel_error == -1, "minus one should be valid");
  check(box(319.5).pixel_error == 0 && box(320.5).pixel_error == 0, "truncate toward zero");
  f.image_size = {641, 481};
  r = box(320);
  near(r.ideal.x, 320.5);
  near(r.ideal.y, 240.5);
  AimerConfig c;
  c.ideal_x = 300;
  Aimer x(c);
  r = x.aim(f);
  near(r.ideal.x, 300);
  near(r.ideal.y, 240.5);
  check(r.pixel_error == 20, "x override");
  c.ideal_x.reset();
  c.ideal_y = 200;
  r = Aimer(c).aim(f);
  near(r.ideal.x, 320.5);
  near(r.ideal.y, 200);
  f.image_size = {640, 480};
  f.detections = {
    {{300, 230, -1, 20}, 1, 8}, {{300, 230, 20, 20}, 0.8, 8}, {{330, 230, 20, 20}, 0.9, 8}};
  check(a.aim(f).pixel_error == 20, "highest valid confidence");
  f.detections[1].score = 0.9;
  check(a.aim(f).pixel_error == -10, "ties choose first");
  f.detections = {{{-50, 0, 10, 10}, 1, 8}};
  check(!a.aim(f).valid, "off-image center");
  f.detections = {{{0, 0, std::numeric_limits<double>::infinity(), 1}, 1, 8}};
  check(!a.aim(f).valid, "infinite box");
  f.detections.clear();
  check(!a.aim(f).valid, "empty detections");
  throws([] { make_center_estimator("unknown"); });
  c.ideal_x = 640;
  check(!Aimer(c).aim(f).valid, "outside ideal point");
}
void detection()
{
  DetectorConfig c;
  cv::Mat image(915, 1015, CV_8UC3, cv::Scalar(20, 40, 80));
  auto t = letterbox(image, {640, 384});
  check(t.image.size() == cv::Size(640, 384), "odd padding output size");
  check(t.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(114, 114, 114), "padding color");
  cv::Mat identity(384, 640, CV_8UC3, cv::Scalar(1, 2, 3));
  auto same = letterbox(identity, {640, 384});
  check(same.image.at<cv::Vec3b>(0, 0) == cv::Vec3b(1, 2, 3), "BGR order preserved");
  c.roi = "center";
  auto roi = roi_rect({1015, 915}, c);
  check(roi == cv::Rect(347, 337, 320, 240), "center ROI");
  check(roi_rect({100, 80}, c) == cv::Rect(0, 0, 100, 80), "clamp ROI");
  std::vector<float> p(4 * 14, 0);
  auto row = [&](int i, float x, float score, int cls) {
    auto * r = p.data() + i * 14;
    r[0] = x;
    r[1] = 100;
    r[2] = 20;
    r[3] = 30;
    r[4] = score;
    r[5 + cls] = 0.99f;
  };
  row(0, 200, 0.9f, 8);
  row(1, 201, 0.8f, 8);
  row(2, 400, 0.9f, 3);
  row(3, 500, 0.1f, 8);
  Letterbox transform;
  transform.scale = 2;
  transform.left = 10;
  transform.top = 20;
  auto result = parse_output(p.data(), {1, 4, 14}, c, transform, {30, 40});
  check(result.size() == 1 && result[0].class_id == 8, "class threshold and NMS");
  near(result[0].box.x, 120);
  near(result[0].box.y, 72.5);
  near(result[0].box.width, 10);
  c.output_format = "xywh_conf_5xn";
  const float five[] = {200, 201, 100, 100, 20, 20, 30, 30, 0.9f, 0.8f};
  result = parse_output(five, {1, 5, 2}, c, transform, {30, 40});
  check(result.size() == 1, "5xn NMS");
  near(result[0].box.x, 120);
  throws([&] { parse_output(five, {1, 4, 2}, c, transform); });
}
void configuration()
{
  const auto base = std::filesystem::path(DART_SOURCE_DIR);
  auto c = load_config((base / "configs/default.yaml").string());
  check(std::filesystem::exists(c.detector.xml), "relative model path");
  const auto path =
    std::filesystem::temp_directory_path() / ("dart-bad-" + std::to_string(getpid()) + ".yaml");
  {
    std::ofstream out(path);
    out << "serial: {stale_timeout_ms: 0}\n";
  }
  throws([&] { load_config(path.string()); });
  std::filesystem::remove(path);
  c.camera.source = "image";
  c.camera.path = (base / "tests/data/input.jpg").string();
  c.camera.flip = false;
  auto camera = make_camera(c.camera);
  Frame f;
  check(
    camera->capture(f) == CaptureStatus::frame && f.image.type() == CV_8UC3 &&
      f.image.size() == cv::Size(1015, 915),
    "offline image");
  check(camera->capture(f) == CaptureStatus::end, "offline EOF");
  const auto video_path =
    std::filesystem::temp_directory_path() / ("dart-video-" + std::to_string(getpid()) + ".avi");
  {
    cv::VideoWriter writer(
      video_path.string(), cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), 10, {64, 48});
    check(writer.isOpened(), "video fixture writer");
    writer.write(cv::Mat(48, 64, CV_8UC3, cv::Scalar(10, 80, 200)));
    writer.write(cv::Mat(48, 64, CV_8UC3, cv::Scalar(200, 80, 10)));
  }
  c.camera.source = "video";
  c.camera.path = video_path.string();
  c.camera.loop = false;
  camera = make_camera(c.camera);
  check(camera->capture(f) == CaptureStatus::frame && f.id == 1, "video first frame");
  check(camera->capture(f) == CaptureStatus::frame && f.id == 2, "video second frame");
  check(camera->capture(f) == CaptureStatus::end, "video EOF");
  c.camera.loop = true;
  camera = make_camera(c.camera);
  for (int i = 0; i < 3; ++i) check(camera->capture(f) == CaptureStatus::frame, "video rewind");
  camera.reset();
  std::filesystem::remove(video_path);
}
Packet read_packet(int master, int timeout_ms = 1500)
{
  Packet p{};
  std::size_t offset = 0;
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
  while (offset < 15 && Clock::now() < deadline) {
    pollfd fd{master, POLLIN, 0};
    if (poll(&fd, 1, 20) <= 0) continue;
    auto n = ::read(master, p.data() + offset, 15 - offset);
    if (n > 0) offset += n;
  }
  check(offset == 15, "PTY receive timeout");
  check(p[0] == 5 && p[14] == crc8(p.data() + 1, 13), "PTY packet integrity");
  return p;
}
float distance(const Packet & p)
{
  float d;
  std::memcpy(&d, p.data() + 1, 4);
  return d;
}
void serial_service()
{
  int master, slave;
  char name[128];
  check(openpty(&master, &slave, name, nullptr, nullptr) == 0, "openpty");
  SerialConfig c;
  c.device = name;
  c.stale_timeout_ms = 70;
  c.invalid_send_hz = 10;
  {
    SerialService service(c);
    check(distance(read_packet(master)) == -1, "connect invalid first");
    AimResult r;
    r.valid = true;
    r.pixel_error = 0;
    r.captured_at = Clock::now();
    service.submit(r);
    check(distance(read_packet(master)) == 25, "valid zero on wire");
    check(distance(read_packet(master)) == -1, "stale frame invalidated without new result");
    service.stop();
    check(distance(read_packet(master)) == -1, "shutdown invalid");
  }
  close(master);
  close(slave);
  check(openpty(&master, &slave, name, nullptr, nullptr) == 0, "openpty for UART");
  {
    Uart uart;
    check(uart.open(name, 115200), "UART open");
    std::atomic<bool> stop{false};
    const auto p = encode({25, -123, false, 0});
    check(uart.write(p, stop), "UART write");
    check(read_packet(master) == p, "UART payload");
    write_faults = 1;
    check(uart.write(p, stop), "UART recovers from EINTR/EAGAIN and short writes");
    write_faults = 0;
    check(read_packet(master) == p, "short write packet assembled");
    write_faults = 4;
    check(!uart.write(p, stop), "UART permanent error reported");
    write_faults = 0;
    stop = true;
    check(!uart.write(p, stop), "cancelled UART");
  }
  close(master);
  close(slave);
}
void reconnect()
{
  int master, slave;
  char name[128];
  check(openpty(&master, &slave, name, nullptr, nullptr) == 0, "reconnect PTY");
  const auto path =
    std::filesystem::temp_directory_path() / ("dart-uart-" + std::to_string(getpid()));
  std::filesystem::create_symlink(name, path);
  SerialConfig c;
  c.device = path.string();
  c.reconnect_ms = 50;
  c.stale_timeout_ms = 1000;
  {
    SerialService service(c);
    check(distance(read_packet(master)) == -1, "initial invalid");
    AimResult r;
    r.valid = true;
    r.captured_at = Clock::now();
    r.pixel_error = 42;
    service.submit(r);
    check(distance(read_packet(master)) == 25, "initial valid");
    close(master);
    close(slave);
    // 先向已断开的伪终端发起一次真实写入，再提供新的设备。
    r.captured_at = Clock::now();
    service.submit(r);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    check(openpty(&master, &slave, name, nullptr, nullptr) == 0, "replacement PTY");
    std::filesystem::remove(path);
    std::filesystem::create_symlink(name, path);
    check(distance(read_packet(master)) == -1, "reconnect invalid first");
    check(distance(read_packet(master)) == -1, "cached valid result discarded");
    r.captured_at = Clock::now();
    service.submit(r);
    check(distance(read_packet(master)) == 25, "fresh result after reconnect");
    service.stop();
    check(distance(read_packet(master)) == -1, "reconnect shutdown invalid");
  }
  close(master);
  close(slave);
  std::filesystem::remove(path);
}
int main()
{
  try {
    protocol();
    aiming();
    detection();
    configuration();
    serial_service();
    reconnect();
    std::cout << "core: all checks passed\n";
    return 0;
  } catch (const std::exception & e) {
    std::cerr << "core: " << e.what() << '\n';
    return 1;
  }
}
