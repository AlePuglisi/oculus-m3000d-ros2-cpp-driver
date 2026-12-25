// SPDX-License-Identifier: MIT
/**
 *  \file test_core.cpp
 *  \brief Tests of the parts that need no connection.
 */
#include <atomic>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include <opencv2/imgproc.hpp>

#include "check.hpp"
#include "oculus_app/AppConfig.hpp"
#include "oculus_app/ImageProjector.hpp"
#include "oculus_app/Overlay.hpp"
#include "oculus_app/StreamStats.hpp"
#include "oculus_app/WorkerQueue.hpp"

using namespace oculus_app;

namespace {

/** \brief Ping message with a known image: sample = row * 10 + beam. */
std::vector<uint8_t> makeMessage(int rows, int beams, int sampleSize, bool gains, int version) {
  const std::size_t head = version == 2 ? sizeof(OculusSimplePingResult2) : sizeof(OculusSimplePingResult);
  const std::size_t step = beams * sampleSize + (gains ? 4 : 0);
  const std::size_t offset = head + 2 * beams + 7;  // any offset must work
  std::vector<uint8_t> data(offset + rows * step, 0);
  const auto fill = [&](auto ping) {
    ping.fireMessage.head.oculusId = OCULUS_CHECK_ID;
    ping.fireMessage.head.msgId = messageSimplePingResult;
    ping.fireMessage.head.msgVersion = static_cast<uint16_t>(version);
    ping.fireMessage.head.payloadSize = static_cast<uint32_t>(data.size() - sizeof(OculusMessageHeader));
    ping.fireMessage.masterMode = 2;
    ping.fireMessage.range = 4.0;
    ping.pingId = 42;
    ping.rangeResolution = 4.0 / rows;
    ping.nRanges = static_cast<uint16_t>(rows);
    ping.nBeams = static_cast<uint16_t>(beams);
    ping.imageOffset = static_cast<uint32_t>(offset);
    ping.imageSize = static_cast<uint32_t>(rows * step);
    std::memcpy(data.data(), &ping, sizeof(ping));
  };
  if (version == 2) fill(OculusSimplePingResult2{}); else fill(OculusSimplePingResult{});
  for (int b = 0; b < beams; ++b) {
    const auto bearing = static_cast<int16_t>(-2000 + 4000 * b / (beams - 1));
    std::memcpy(data.data() + head + 2 * b, &bearing, 2);
  }
  for (int r = 0; r < rows; ++r) {
    uint8_t* out = data.data() + offset + r * step;
    const uint32_t gain = 100 + r;
    if (gains) std::memcpy(out, &gain, 4), out += 4;
    for (int b = 0; b < beams; ++b) {
      const auto sample = static_cast<uint16_t>(r * 10 + b);
      std::memcpy(out + b * sampleSize, &sample, sampleSize);
    }
  }
  return data;
}

PingPtr decode(const std::vector<uint8_t>& data, std::string& error) {
  const auto message = oculus::Message::Create(static_cast<unsigned int>(data.size()), data.data());
  return message ? decodePing(*message, error) : nullptr;
}

void testDecode() {
  for (const int version : {1, 2}) {
    for (const int sampleSize : {1, 2}) {
      for (const bool gains : {false, true}) {
        std::string error;
        const PingPtr ping = decode(makeMessage(20, 32, sampleSize, gains, version), error);
        CHECK(ping != nullptr);
        if (!ping) continue;
        CHECK(ping->id == 42);
        CHECK(ping->raw.rows == 20 && ping->raw.cols == 32);
        CHECK(ping->raw.type() == (sampleSize == 2 ? CV_16UC1 : CV_8UC1));
        CHECK((sampleSize == 2 ? ping->raw.at<uint16_t>(7, 5) : ping->raw.at<uint8_t>(7, 5)) == 75);
        CHECK(ping->rowGains.size() == (gains ? 20u : 0u));
        if (gains) CHECK(ping->rowGains[7] == 107);
        CHECK_NEAR(ping->bearings.front(), -20.0 * CV_PI / 180.0, 1e-6);
        CHECK_NEAR(ping->bearings.back(), 20.0 * CV_PI / 180.0, 1e-6);
        CHECK_NEAR(ping->imageRange(), 4.0, 1e-9);
      }
    }
  }

  // Damaged messages are refused, whatever is wrong
  const std::vector<uint8_t> good = makeMessage(20, 32, 2, true, 2);
  std::string error;
  for (const std::size_t size : {std::size_t{20}, std::size_t{150}, good.size() / 2, good.size() - 1}) {
    std::vector<uint8_t> cut(good.begin(), good.begin() + size);
    const auto payload = static_cast<uint32_t>(size - sizeof(OculusMessageHeader));
    std::memcpy(cut.data() + offsetof(OculusMessageHeader, payloadSize), &payload, 4);
    CHECK(decode(cut, error) == nullptr);
  }
  const auto damaged = [&](std::size_t field, uint32_t value, std::size_t size) {
    std::vector<uint8_t> bad = good;
    std::memcpy(bad.data() + field, &value, size);
    return decode(bad, error);
  };
  CHECK(!damaged(offsetof(OculusSimplePingResult2, imageOffset), 0xffffffff, 4));
  CHECK(!damaged(offsetof(OculusSimplePingResult2, imageSize), 0xffffffff, 4));
  CHECK(!damaged(offsetof(OculusSimplePingResult2, nBeams), 0xffff, 2));
  CHECK(!damaged(offsetof(OculusSimplePingResult2, nRanges), 0, 2));
  CHECK(!damaged(offsetof(OculusSimplePingResult2, nRanges), 7, 2));
}

void testSettings() {
  SonarSettings s;
  s.frequencyMode = 2;
  s.range = 30.0;
  s.gainAssist = true;
  s.pingRate = 9;
  const SonarSettings fixed = sanitized(s, RangeLimits{});
  CHECK_NEAR(fixed.range, 5.0, 1e-9);
  CHECK(!fixed.gainAssist);
  CHECK(fixed.pingRate == 0);
  s.frequencyMode = 1;
  CHECK_NEAR(sanitized(s, RangeLimits{}).range, 30.0, 1e-9);
  s.range = std::nan("");
  CHECK_NEAR(sanitized(s, RangeLimits{}).range, 5.0, 1e-9);

  SonarSettings a;
  a.gainPercent = 30.0;
  a.networkSpeed = 80;
  a.pingRate = 2;
  OculusSimpleFireMessage fire = toFireMessage(a, false);
  CHECK((fire.flags & 0x80) == 0);  // this bit breaks the connection
  CHECK((fire.flags & 0x0d) == 0x0d);
  CHECK((fire.flags & 0x42) == 0x42);
  CHECK(fire.pingRate == pingRateHighest && fire.networkSpeed == 80);
  CHECK(toFireMessage(a, true).pingRate == pingRateStandby);
  fire.gainPercent = 40.0 + 0.6 * fire.gainPercent;  // answer of the sonar at 3.0 MHz
  fire.pingRate = 0;
  fire.networkSpeed = 0;
  CHECK(differences(a, fromEcho(fire, a)).empty());
  fire.range = 3.0;
  CHECK(differences(a, fromEcho(fire, a)).size() == 1);
}

void testStats() {
  using namespace std::chrono_literals;
  StreamStats stats;
  const auto start = StreamStats::Clock::now();
  CHECK_NEAR(stats.snapshot(start).rateHz, 0.0, 1e-9);
  for (int i = 0; i < 100; ++i) stats.add(125000, start + i * 100ms);  // 10 Hz, 1 Mbit each
  const auto last = start + 9900ms;
  CHECK_NEAR(stats.snapshot(last).rateHz, 10.0, 0.01);
  CHECK_NEAR(stats.snapshot(last).megabitsPerS, 10.0, 0.01);
  CHECK(stats.snapshot(last).total == 100);
  CHECK(stats.snapshot(last + 1s).rateHz < 9.0);          // the pings are late: the rate falls
  CHECK_NEAR(stats.snapshot(last + 5s).rateHz, 0.0, 1e-9);  // and then it is zero
}

void testProjection() {
  std::string error;
  const PingPtr decoded = decode(makeMessage(200, 256, 2, true, 2), error);
  CHECK(decoded != nullptr);
  if (!decoded) return;
  Ping ping = *decoded;
  // Beams evenly spaced in sine: a projection that ignores the angles would fail
  for (int b = 0; b < 256; ++b) ping.bearings[b] = static_cast<float>(std::asin(0.9 * (2.0 * b / 255 - 1.0)));

  // One bright echo; its position in the picture must be the one given by the geometry
  const int row = 120, beam = 190;
  cv::Mat polar(200, 256, CV_32FC1, cv::Scalar(0));
  polar.at<float>(row, beam) = 1000.0f;
  const PolarPoint truth{(row + 0.5) * ping.rangeResolution, ping.bearings[beam]};

  for (const bool polarView : {false, true}) {
    for (const bool mirror : {false, true}) {
      for (const bool down : {false, true}) {
        ImageProjector projector;
        projector.update(ping, {cv::Size(1000, 800), polarView, mirror, down});
        cv::Mat view;
        projector.project(polar, view);
        const ViewGeometry& g = projector.geometry();
        CHECK(view.size() == g.roi.size() && projector.mask().size() == view.size());
        CHECK((g.roi & cv::Rect(0, 0, 1000, 800)) == g.roi);
        cv::Point brightest;
        cv::minMaxLoc(view, nullptr, nullptr, nullptr, &brightest);
        const cv::Point2d expected = g.toPixel(truth);
        CHECK(std::hypot(brightest.x + g.roi.x + 0.5 - expected.x, brightest.y + g.roi.y + 0.5 - expected.y) < 3.0);
        const auto back = g.toPolar(expected);
        CHECK(back.has_value());
        if (back) {
          CHECK_NEAR(back->range, truth.range, 1e-6);
          CHECK_NEAR(back->bearing, truth.bearing, 1e-6);
        }
      }
    }
  }

  // Many rows per pixel: a single bright row must stay visible
  Ping fine = ping;
  fine.raw = cv::Mat(4000, 256, CV_16UC1, cv::Scalar(0));
  fine.rangeResolution = 4.0 / 4000;
  cv::Mat line(4000, 256, CV_32FC1, cv::Scalar(0));
  line.row(2001).setTo(1000.0f);
  ImageProjector projector;
  projector.update(fine, {cv::Size(500, 400), false, false, false});
  cv::Mat view;
  projector.project(line, view);
  double maximum = 0.0;
  cv::minMaxLoc(view, nullptr, &maximum);
  CHECK(maximum > 50.0);

  // Drawing on any size must not fail
  for (const cv::Size size : {cv::Size(160, 120), cv::Size(641, 479), cv::Size(2560, 1440)}) {
    for (const bool polarView : {false, true}) {
      ImageProjector any;
      any.update(ping, {size, polarView, false, false});
      cv::Mat picture(size, CV_8UC3, backgroundColor());
      drawGrid(picture, any.geometry());
      drawInfo(picture, {"one", "two"}, any.geometry());
      CHECK(cv::norm(picture, cv::Mat(size, CV_8UC3, backgroundColor())) > 0.0);
    }
  }
}

void testSteps() {
  std::string error;
  const PingPtr ping = decode(makeMessage(64, 128, 2, true, 2), error);
  CHECK(ping != nullptr);
  if (!ping) return;
  ViewGeometry geometry;
  for (const auto& step : makeProcessingSteps()) {
    // Every step must work with the initial and with the extreme values of its parameters
    for (const int choice : {0, 1, 2}) {
      for (StepParameter& p : step->parameters()) {
        if (choice) p.value = choice == 1 ? p.min : p.max;
      }
      cv::Mat polar, fan(90, 160, CV_32FC1, cv::Scalar(5));
      ping->raw.convertTo(polar, CV_32F);
      step->processPolar(polar, *ping);
      step->processPolar(polar, *ping);
      step->processFan(fan, *ping, geometry);
      CHECK(polar.size() == ping->raw.size() && polar.type() == CV_32FC1);
      CHECK(fan.size() == cv::Size(160, 90) && fan.type() == CV_32FC1);
      CHECK(cv::checkRange(polar) && cv::checkRange(fan));
      step->reset();
    }
  }
}

void testConfig() {
  std::vector<std::string> warnings;
  AppConfig defaults;
  storeStepConfig(makeProcessingSteps(), defaults);

  // The file shipped with the application holds the default values, and all the keys
  const std::string path = (std::filesystem::temp_directory_path() / "oculus_app_test_config.yaml").string();
  AppConfig shipped;
  loadConfig(DEFAULT_CONFIG, shipped, warnings);
  CHECK(warnings.empty());
  const auto text = [&](const AppConfig& config) {
    saveConfig(path, config);
    std::ifstream file(path);
    return std::string(std::istreambuf_iterator<char>(file), {});
  };
  CHECK(text(shipped) == text(defaults));

  AppConfig changed = defaults;
  changed.sonar.range = 12.5;
  changed.sonar.frequencyMode = 1;
  changed.view.palette = 3;
  changed.view.grid = false;
  changed.outputFolder = "/tmp/a folder: with # signs";
  changed.steps["step.median.enabled"] = "true";
  changed.steps["step.median.size"] = "5";
  const std::string written = text(changed);
  AppConfig read;
  loadConfig(path, read, warnings);
  CHECK(warnings.empty());
  CHECK(text(read) == written);
  ProcessingSteps steps = makeProcessingSteps();
  applyStepConfig(read, steps, warnings);
  CHECK(warnings.empty());
  for (const auto& step : steps) {
    if (step->key() != "median") continue;
    CHECK(step->enabled());
    CHECK(step->parameters().front().getInt() == 5);
  }

  {
    std::ofstream file(path);
    file << "range: abc\nunknown: 1\nno colon\ngrid: no   # comment\nstep.none.enabled: true\ngain_percent: 900\n";
  }
  AppConfig wrong;
  loadConfig(path, wrong, warnings);
  CHECK(warnings.size() == 3);
  CHECK(!wrong.view.grid);
  CHECK_NEAR(wrong.sonar.range, 5.0, 1e-9);
  CHECK_NEAR(wrong.sonar.gainPercent, 100.0, 1e-9);
  applyStepConfig(wrong, steps, warnings);
  CHECK(warnings.size() == 4);
  std::filesystem::remove(path);
}

void testWorker() {
  std::atomic<int> done{0};
  {
    WorkerQueue queue(10);
    queue.post([&] { std::this_thread::sleep_for(std::chrono::milliseconds(100)); ++done; }, 8);
    CHECK(!queue.post([&] { ++done; }, 8));  // over the limit: refused, without waiting
    CHECK(queue.post([&] { ++done; }, 2));
    CHECK(queue.post([&] { ++done; }));  // no cost: always accepted
  }
  CHECK(done == 3);  // the destructor completes the waiting jobs
}

}  // namespace

int main() {
  setUpThreads();
  testDecode();
  testSettings();
  testStats();
  testProjection();
  testSteps();
  testConfig();
  testWorker();
  return report("core");
}
