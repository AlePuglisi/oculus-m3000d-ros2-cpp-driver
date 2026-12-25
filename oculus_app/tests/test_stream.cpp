// SPDX-License-Identifier: MIT
/**
 *  \file test_stream.cpp
 *  \brief Tests of the whole chain with a simulated sonar: connection, settings, threads, files.
 */
#include <atomic>
#include <filesystem>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/videoio.hpp>

#include "SonarSimulator.hpp"
#include "check.hpp"
#include "oculus_app/SonarStream.hpp"

using namespace oculus_app;
namespace fs = std::filesystem;

namespace {

fs::path findFile(const fs::path& folder, const std::string& ending) {
  if (!fs::exists(folder)) return {};
  for (const auto& entry : fs::directory_iterator(folder)) {
    const std::string name = entry.path().filename().string();
    if (name.size() >= ending.size() && name.compare(name.size() - ending.size(), ending.size(), ending) == 0) {
      return entry.path();
    }
  }
  return {};
}

bool pinging(const SonarStream& stream) { return stream.info().source.link == LinkState::Pinging; }

bool settled(const SonarStream& stream) {
  const StreamInfo info = stream.info();
  return info.source.link == LinkState::Pinging && !info.source.settingsPending;
}

AppConfig testConfig(const fs::path& folder) {
  AppConfig config;
  config.outputFolder = folder.string();
  config.live.startRunning = false;
  config.sonar.networkSpeed = 0;
  config.sonar.pingRate = 2;
  config.width = 800;
  config.height = 600;
  return config;
}

void sleepFor(double seconds) { std::this_thread::sleep_for(std::chrono::duration<double>(seconds)); }

/** \brief Standby, start, settings, files and replay. */
void testStream(SonarSimulator& sonar, const AppConfig& config, const fs::path& folder) {
  {
    SonarStream stream(config);
    std::atomic<int> notified{0};
    stream.setFrameCallback([&] { ++notified; });
    stream.start();

    // Start in standby: connected, and no ping at all
    CHECK(waitFor([&] { return stream.info().source.link == LinkState::Standby && !stream.info().source.settingsPending; }, 6));
    sleepFor(0.5);
    CHECK(sonar.pingsSent == 0);
    CHECK(stream.latestFrame() == nullptr);

    // Start: the measured rate is the real one
    stream.setRunning(true);
    CHECK(waitFor([&] { return settled(stream); }, 4));
    sleepFor(3.5);
    StreamInfo info = stream.info();
    CHECK_NEAR(info.pingRateHz, 40.0, 3.0);
    CHECK_NEAR(info.megabitsPerS, info.pingRateHz * (2048 + 256 * 1028) * 8 / 1e6, 0.5);
    CHECK(info.displayRateHz > 30.0);
    CHECK(notified > 50);
    const FramePtr frame = stream.latestFrame();
    REQUIRE(frame != nullptr);
    CHECK(frame->picture.size() == cv::Size(800, 600));
    std::cout << "processing " << info.processingMs << " ms, " << info.pingRateHz << " Hz, " << info.megabitsPerS
              << " Mbit/s" << std::endl;

    // Settings reach the sonar, and the ping shows them
    SonarSettings settings = stream.info().source.settings;
    settings.frequencyMode = 1;
    settings.range = 12.0;
    settings.nbeams = 0;
    settings.bitDepth = 8;
    settings.gainPercent = 20.0;
    stream.apply(settings);
    CHECK(waitFor([&] { return settled(stream); }, 4));
    CHECK(waitFor([&] {
      const FramePtr f = stream.latestFrame();
      return f->ping->raw.cols == 256 && f->ping->raw.depth() == CV_8U && std::fabs(f->ping->range - 12.0) < 1e-6 &&
             f->ping->frequencyMode == 1;
    }, 2));

    // A setting refused by the sonar goes back to the value in use
    sonar.maxAcceptedRange = 15.0;
    settings.range = 25.0;
    stream.apply(settings);
    CHECK(waitFor([&] { return settled(stream) && std::fabs(stream.info().source.settings.range - 12.0) < 0.1; }, 9));
    sonar.maxAcceptedRange = 1e9;

    // Files
    settings = stream.info().source.settings;
    settings.bitDepth = 16;
    stream.apply(settings);
    CHECK(waitFor([&] { return settled(stream); }, 4));
    sleepFor(0.2);
    stream.recorder().startVideo();
    stream.recorder().startRaw();
    stream.saveImage();
    sleepFor(1.0);
    stream.setPictureSize(700, 650);  // the window is resized during the video
    sleepFor(1.0);
    stream.recorder().stopVideo();
    info = stream.info();
    CHECK(info.raw.active && info.raw.written > 60 && info.raw.dropped == 0);
    CHECK(!info.video.active);

    stream.recorder().stopRaw();
    sleepFor(0.3);
  }  // the destructor stops everything

  CHECK(sonar.standby);  // the sonar does not ping any more
  const uint64_t sent = sonar.pingsSent;
  sleepFor(0.5);
  CHECK(sonar.pingsSent == sent);

  const fs::path image = findFile(folder, "_raw.png");
  CHECK(!image.empty());
  if (!image.empty()) {
    const cv::Mat raw = cv::imread(image.string(), cv::IMREAD_UNCHANGED);
    CHECK(raw.type() == CV_16UC1 && raw.cols == 256 && raw.rows == 256);
  }
  const fs::path metadata = findFile(folder, "_raw.yaml");
  CHECK(!metadata.empty());
  if (!metadata.empty()) {
    const cv::FileStorage file(metadata.string(), cv::FileStorage::READ);
    CHECK_NEAR(static_cast<double>(file["range_m"]), 12.0, 1e-6);
    CHECK(file["bearings_deg"].size() == 256 && file["row_gains"].size() == 256);
  }
  const fs::path video = findFile(folder, ".mp4");
  CHECK(!video.empty());
  if (!video.empty()) {
    cv::VideoCapture capture(video.string());
    CHECK(capture.isOpened());
    int frames = 0;
    cv::Mat picture;
    while (capture.read(picture)) {
      ++frames;
      CHECK(picture.size() == cv::Size(800, 600));
    }
    CHECK_NEAR(frames, 50, 6);  // 2 s at 25 frames per second, whatever the ping rate
  }

  // Replay of the raw recording
  const fs::path rawFile = findFile(folder, ".oculus");
  CHECK(!rawFile.empty());
  if (!rawFile.empty()) {
    AppConfig replay = config;
    replay.replayFile = rawFile.string();
    replay.loop = false;
    SonarStream stream(replay);
    stream.start();
    CHECK(waitFor([&] { return pinging(stream); }, 2));
    sleepFor(1.2);
    CHECK_NEAR(stream.info().pingRateHz, 40.0, 4.0);
    stream.setRunning(false);
    sleepFor(0.1);
    const uint64_t received = stream.info().received;
    sleepFor(0.3);
    CHECK(stream.info().received == received);  // paused
    stream.setRunning(true);
    CHECK(waitFor([&] { return stream.info().source.link == LinkState::Finished; }, 5));
    CHECK(stream.info().received > 60);
  }
}

/** \brief Slow processing and user interface. */
void testSlow(SonarSimulator&, const AppConfig& config, const fs::path&) {
  // A slow processing step and a user interface that does not answer: the pictures become rare, the
  // reception and the raw recording must not change
  {
    struct Slow : ProcessingStep {
      Slow() : ProcessingStep("slow", "Slow", "", true) {}
      void processPolar(cv::Mat&, const Ping&) override { sleepFor(0.3); }
    };
    SonarStream stream(config);
    stream.steps().push_back(std::make_unique<Slow>());
    stream.setFrameCallback([] { sleepFor(0.2); });
    stream.start();
    stream.setRunning(true);
    CHECK(waitFor([&] { return settled(stream); }, 6));
    stream.recorder().startRaw();
    sleepFor(4.0);
    const StreamInfo info = stream.info();
    CHECK_NEAR(info.pingRateHz, 40.0, 3.0);
    CHECK(info.displayRateHz < 3.0 && info.displayRateHz > 1.0);
    CHECK(info.skipped > 100);
    CHECK(info.raw.dropped == 0 && info.raw.written > 140);
    CHECK(info.source.link == LinkState::Pinging);
  }
}

/** \brief Processing step that fails. */
void testBroken(SonarSimulator&, const AppConfig& config, const fs::path&) {
  // A step that fails is switched off and the stream goes on
  {
    struct Broken : ProcessingStep {
      Broken() : ProcessingStep("broken", "Broken", "", true) {}
      void processPolar(cv::Mat& polar, const Ping&) override { polar = polar.rowRange(0, 3); }
    };
    SonarStream stream(config);
    stream.steps().push_back(std::make_unique<Broken>());
    stream.start();
    stream.setRunning(true);
    REQUIRE(waitFor([&] { return stream.latestFrame() != nullptr; }, 10));
    CHECK(!stream.steps().back()->enabled());
    CHECK(stream.latestFrame()->polar.rows == 256);
  }
}

/** \brief Reconnection and overheating. */
void testLost(SonarSimulator& sonar, const AppConfig& config, const fs::path&) {
  // Connection lost, then too hot
  {
    SonarStream stream(config);
    stream.start();
    stream.setRunning(true);
    CHECK(waitFor([&] { return settled(stream); }, 6));
    const uint64_t commands = sonar.commands;
    sonar.dropClient();
    CHECK(waitFor([&] { return stream.info().source.link == LinkState::Searching; }, 3));
    CHECK(waitFor([&] { return settled(stream) && sonar.commands > commands; }, 6));
    REQUIRE(stream.latestFrame() != nullptr);
    CHECK_NEAR(stream.latestFrame()->ping->range, config.sonar.range, 1e-6);

    sonar.temperature = 41.0;
    CHECK(waitFor([&] { return stream.info().source.link == LinkState::Overheated && sonar.standby; }, 4));
    stream.setRunning(true);  // refused
    sleepFor(0.5);
    CHECK(sonar.standby);
    sonar.temperature = 20.0;
    CHECK(waitFor([&] { return stream.info().source.link == LinkState::Standby; }, 5));
    CHECK(sonar.standby);  // it does not start again by itself
    stream.setRunning(true);
    CHECK(waitFor([&] { return pinging(stream); }, 4));
  }
}

}  // namespace

// Usage: oculus_test_stream [stream|slow|broken|lost]; without argument, all of them
int main(int argc, char** argv) {
  setUpThreads();
  const std::string only = argc > 1 ? argv[1] : "";
  const std::pair<const char*, void (*)(SonarSimulator&, const AppConfig&, const fs::path&)> scenarios[] = {
      {"stream", testStream}, {"slow", testSlow}, {"broken", testBroken}, {"lost", testLost}};
  bool found = false;
  for (const auto& [name, test] : scenarios) {
    if (!only.empty() && only != name) continue;
    found = true;
    const fs::path folder = fs::temp_directory_path() / (std::string("oculus_app_test_") + name);
    fs::remove_all(folder);
    SonarSimulator sonar;
    sonar.start();
    test(sonar, testConfig(folder), folder);
    sonar.stop();
    fs::remove_all(folder);
  }
  CHECK(found);
  return report(only.empty() ? "stream" : only.c_str());
}
