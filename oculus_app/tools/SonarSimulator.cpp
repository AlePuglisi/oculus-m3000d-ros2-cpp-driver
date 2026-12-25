// SPDX-License-Identifier: MIT
/**
 *  \file SonarSimulator.cpp
 *  \brief Implementation of oculus_app::SonarSimulator.
 */
#include "SonarSimulator.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace oculus_app {
namespace {

using Clock = std::chrono::steady_clock;
constexpr uint16_t kDeviceId = 77;
constexpr uint16_t kStatusPort = 52102;
constexpr uint16_t kCommandPort = 52100;
constexpr double kPi = 3.14159265358979323846;

sockaddr_in localAddress(uint16_t port) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return address;
}

OculusMessageHeader header(uint16_t id, std::size_t payload) {
  OculusMessageHeader h{};
  h.oculusId = OCULUS_CHECK_ID;
  h.srcDeviceId = kDeviceId;
  h.msgId = id;
  h.msgVersion = 2;
  h.payloadSize = static_cast<uint32_t>(payload);
  h.partNumber = partNumberM3000d;
  return h;
}

double maximumRate(uint8_t code) {
  switch (code) {
    case pingRateHigh: return 15.0;
    case pingRateHighest: return 40.0;
    case pingRateLow: return 5.0;
    case pingRateLowest: return 2.0;
    default: return 10.0;
  }
}

}  // namespace

SonarSimulator::SonarSimulator(const SimulatorOptions& options) : temperature(options.temperature), options_(options) {}

SonarSimulator::~SonarSimulator() { stop(); }

void SonarSimulator::start() {
  if (serverThread_.joinable()) return;
  server_ = ::socket(AF_INET, SOCK_STREAM, 0);
  const int yes = 1;
  ::setsockopt(server_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  const sockaddr_in address = localAddress(kCommandPort);
  if (server_ < 0 || ::bind(server_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
      ::listen(server_, 1) != 0) {
    const std::string reason = std::strerror(errno);
    if (server_ >= 0) ::close(server_);
    server_ = -1;
    throw std::runtime_error("Simulator: cannot open port " + std::to_string(kCommandPort) + ": " + reason);
  }
  quit_ = false;
  statusThread_ = std::thread(&SonarSimulator::statusLoop, this);
  serverThread_ = std::thread(&SonarSimulator::serverLoop, this);
}

void SonarSimulator::stop() {
  quit_ = true;
  if (statusThread_.joinable()) statusThread_.join();
  if (serverThread_.joinable()) serverThread_.join();
  if (server_ >= 0) ::close(server_);
  server_ = -1;
}

void SonarSimulator::statusLoop() {
  const int udp = ::socket(AF_INET, SOCK_DGRAM, 0);
  const sockaddr_in address = localAddress(kStatusPort);
  for (int tick = 0; !quit_; ++tick) {
    if (tick % 10 == 0) {  // once per second
      OculusStatusMsg status{};
      status.hdr = header(0, sizeof(status) - sizeof(OculusMessageHeader));
      status.deviceId = kDeviceId;
      status.partNumber = partNumberM3000d;
      status.ipAddr = htonl(INADDR_LOOPBACK);
      status.ipMask = htonl(0xff000000);
      status.temperature6 = temperature;
      ::sendto(udp, &status, sizeof(status), 0, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  ::close(udp);
}

void SonarSimulator::serverLoop() {
  while (!quit_) {
    pollfd waiting{server_, POLLIN, 0};
    if (::poll(&waiting, 1, 100) <= 0) continue;
    const int client = ::accept(server_, nullptr, nullptr);
    if (client < 0) continue;
    const int yes = 1;
    ::setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
    if (options_.verbose) std::cout << "Client connected" << std::endl;
    drop_ = false;
    serveClient(client);
    ::close(client);
    if (options_.verbose) std::cout << "Client disconnected" << std::endl;
  }
}

void SonarSimulator::serveClient(int client) {
  const auto start = Clock::now();
  auto next = start;
  OculusSimpleFireMessage fire{};
  bool configured = false;
  std::vector<uint8_t> input;

  const auto sendAll = [&](const std::vector<uint8_t>& data) {
    std::size_t sent = 0;
    while (sent < data.size() && !quit_ && !drop_) {
      pollfd ready{client, POLLOUT, 0};
      if (::poll(&ready, 1, 100) <= 0) continue;
      const ssize_t n = ::send(client, data.data() + sent, data.size() - sent, MSG_NOSIGNAL | MSG_DONTWAIT);
      if (n < 0 && errno != EAGAIN) return false;
      if (n > 0) sent += static_cast<std::size_t>(n);
    }
    return sent == data.size();
  };

  while (!quit_ && !drop_) {
    const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(next - Clock::now()).count();
    pollfd readable{client, POLLIN, 0};
    if (::poll(&readable, 1, static_cast<int>(std::clamp<long>(wait, 0, 100))) > 0) {
      uint8_t buffer[4096];
      const ssize_t n = ::recv(client, buffer, sizeof(buffer), 0);
      if (n <= 0) return;
      input.insert(input.end(), buffer, buffer + n);
      while (input.size() >= sizeof(fire)) {
        OculusSimpleFireMessage request;
        std::memcpy(&request, input.data(), sizeof(request));
        input.erase(input.begin(), input.begin() + sizeof(request));
        if (request.head.oculusId != OCULUS_CHECK_ID || request.head.msgId != messageSimpleFire) return;
        if (request.range > maxAcceptedRange) request.range = configured ? fire.range : maxAcceptedRange.load();
        const bool wakesUp = standby && request.pingRate != pingRateStandby;
        fire = request;
        configured = true;
        standby = fire.pingRate == pingRateStandby;
        if (wakesUp) next = Clock::now();
        ++commands;
        if (options_.verbose) {
          std::cout << "Command: " << (standby ? "standby" : "ping") << ", mode " << int(fire.masterMode) << ", range "
                    << fire.range << " m, gain " << fire.gainPercent << " %, rate code " << int(fire.pingRate)
                    << ", network speed " << int(fire.networkSpeed) << ", flags 0x" << std::hex << int(fire.flags)
                    << std::dec << std::endl;
        }
      }
    }
    if (!configured || Clock::now() < next) continue;

    if (standby) {
      const OculusMessageHeader dummy = header(messageDummy, 0);
      const auto* bytes = reinterpret_cast<const uint8_t*>(&dummy);
      if (!sendAll({bytes, bytes + sizeof(dummy)})) return;
      next = Clock::now() + std::chrono::milliseconds(200);
      continue;
    }
    const double time = std::chrono::duration<double>(Clock::now() - start).count();
    const std::vector<uint8_t> ping = makePing(fire, time);
    double period = 1.0 / maximumRate(fire.pingRate);
    if (fire.networkSpeed != 0 && fire.networkSpeed != 255) {
      period = std::max(period, ping.size() * 8.0 / (fire.networkSpeed * 1e6));
    }
    if (!sendAll(ping)) return;
    ++pingsSent;
    next += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(period));
    next = std::max(next, Clock::now());
  }
}

std::vector<uint8_t> SonarSimulator::makePing(const OculusSimpleFireMessage& fire, double time) {
  const int rows = options_.rows;
  const int beams = (fire.flags & 0x40) ? 512 : 256;
  const int sampleSize = (fire.flags & 0x02) ? 2 : 1;
  const bool gains = (fire.flags & 0x04) != 0;
  const std::size_t step = beams * sampleSize + (gains ? 4 : 0);
  const std::size_t imageOffset = 2048;
  const std::size_t imageSize = step * rows;
  std::vector<uint8_t> message(imageOffset + imageSize, 0);

  OculusSimplePingResult2 ping{};
  std::memcpy(&ping.fireMessage, &fire, sizeof(fire));
  ping.fireMessage.head = header(messageSimplePingResult, message.size() - sizeof(OculusMessageHeader));
  ping.fireMessage.pingRate = 0;      // not reported, as with the real sonar
  ping.fireMessage.networkSpeed = 0;
  if (fire.masterMode == 2) ping.fireMessage.gainPercent = 40.0 + 0.6 * fire.gainPercent;
  ping.pingId = pingId_++;
  ping.frequency = fire.masterMode == 2 ? 3.0e6 : 1.2e6;
  ping.temperature = temperature;
  ping.pressure = 1.2;
  ping.heading = std::fmod(90.0 + 5.0 * std::sin(0.2 * time), 360.0);
  ping.speedOfSoundUsed = fire.speedOfSound != 0.0 ? fire.speedOfSound : 1480.0 + 1.3 * fire.salinity;
  ping.pingStartTime = time;
  ping.dataSize = sampleSize == 2 ? dataSize16Bit : dataSize8Bit;
  ping.rangeResolution = fire.range / rows;
  ping.nRanges = static_cast<uint16_t>(rows);
  ping.nBeams = static_cast<uint16_t>(beams);
  ping.imageOffset = static_cast<uint32_t>(imageOffset);
  ping.imageSize = static_cast<uint32_t>(imageSize);
  ping.messageSize = static_cast<uint32_t>(message.size());
  std::memcpy(message.data(), &ping, sizeof(ping));

  // Beams evenly spaced in sine, as in a real multibeam sonar (not in angle)
  const double aperture = (fire.masterMode == 2 ? 20.0 : 65.0) * kPi / 180.0;
  std::vector<float> sines(beams), cosines(beams);
  for (int b = 0; b < beams; ++b) {
    const double angle = std::asin(std::sin(aperture) * (2.0 * b / (beams - 1) - 1.0));
    const auto hundredths = static_cast<int16_t>(std::lround(angle * 18000.0 / kPi));
    std::memcpy(message.data() + sizeof(ping) + 2 * b, &hundredths, 2);
    sines[b] = static_cast<float>(std::sin(angle));
    cosines[b] = static_cast<float>(std::cos(angle));
  }

  // Objects in metres: x to the right, y forward
  struct Blob { double x, y, radius, strength; };
  const double r = fire.range;
  const std::vector<Blob> blobs{
      {0.25 * r * std::sin(0.5 * time), 0.55 * r + 0.1 * r * std::cos(0.5 * time), 0.018 * r, 1.0},  // moving
      {-0.12 * r, 0.40 * r, 0.012 * r, 0.8}, {0.10 * r, 0.30 * r, 0.012 * r, 0.8}, {0.18 * r, 0.72 * r, 0.02 * r, 0.9}};
  const double level = 0.25 + fire.gainPercent / 100.0;

  for (int row = 0; row < rows; ++row) {
    uint8_t* out = message.data() + imageOffset + row * step;
    const double range = (row + 0.5) * r / rows;
    // Gain growing with the range, sent with the row and applied to the samples
    const auto gain = static_cast<uint32_t>(100.0 + 900.0 * range / r);
    if (gains) std::memcpy(out, &gain, 4);
    out += gains ? 4 : 0;
    const double amplitude = level * std::sqrt(static_cast<double>(gain)) * 900.0 / (1.0 + 0.4 * range);
    for (int b = 0; b < beams; ++b) {
      const double x = range * sines[b], y = range * cosines[b];
      double echo = 0.03;                                                                   // water
      const double wall = y - (0.86 * r + 0.05 * x);                                        // flat wall
      if (wall > 0.0) echo += 0.9 * std::exp(-wall / (0.02 * r)) + 0.06;
      for (const Blob& blob : blobs) {
        const double d2 = ((x - blob.x) * (x - blob.x) + (y - blob.y) * (y - blob.y)) / (blob.radius * blob.radius);
        if (d2 < 12.0) echo += blob.strength * std::exp(-0.5 * d2);
      }
      random_ ^= random_ << 13, random_ ^= random_ >> 17, random_ ^= random_ << 5;          // speckle
      const double noise = 0.35 + 1.3 * (random_ & 0xffff) / 65536.0;
      const double value = std::min(65535.0, amplitude * echo * noise);
      if (sampleSize == 2) {
        const auto sample = static_cast<uint16_t>(value);
        std::memcpy(out + 2 * b, &sample, 2);
      } else {
        out[b] = static_cast<uint8_t>(value / 256.0);
      }
    }
  }
  return message;
}

}  // namespace oculus_app
