// SPDX-License-Identifier: MIT
/**
 *  \file SonarStream.cpp
 *  \brief Implementation of oculus_app::SonarStream.
 */
#include "oculus_app/SonarStream.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <exception>

#include <opencv2/imgproc.hpp>

#include "oculus_app/FileReplay.hpp"
#include "oculus_app/Overlay.hpp"

namespace oculus_app {
namespace {

std::unique_ptr<SonarSource> makeSource(const AppConfig& config, EventLog& log) {
  if (!config.replayFile.empty()) return std::make_unique<FileReplay>(expandHome(config.replayFile), config.loop, log);
  return std::make_unique<LiveSonar>(config.sonar, config.live, log);
}

template <typename... Args>
std::string format(const char* pattern, Args... args) {
  char text[160];
  std::snprintf(text, sizeof(text), pattern, args...);
  return text;
}

}  // namespace

SonarStream::SonarStream(const AppConfig& config)
    : config_(config), steps_(makeProcessingSteps()), recorder_(config.outputFolder, config.videoFps, log_),
      source_(makeSource(config, log_)), view_(config.view), pictureSize_(config.width, config.height),
      saveRawImage_(config.saveRawImage) {
  std::vector<std::string> warnings;
  applyStepConfig(config, steps_, warnings);
  for (const std::string& warning : warnings) log_.warning(warning);
}

SonarStream::~SonarStream() { stop(); }

void SonarStream::start() {
  if (started_) return;
  started_ = true;
  quit_ = false;
  processingThread_ = std::thread(&SonarStream::processingLoop, this);
  source_->start([this](const oculus::Message::ConstPtr& message) { onMessage(message); });
}

void SonarStream::stop() {
  if (!started_) return;
  source_->stop();
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    quit_ = true;
  }
  wakeUp_.notify_all();
  processingThread_.join();
  recorder_.stopVideo();
  recorder_.stopRaw();
  started_ = false;
}

ViewOptions SonarStream::view() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return view_;
}

void SonarStream::setView(const ViewOptions& view) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    view_ = view;
    viewChanged_ = true;
  }
  wakeUp_.notify_one();
}

void SonarStream::setPictureSize(int width, int height) {
  const cv::Size size(std::clamp(width, 160, 7680), std::clamp(height, 120, 4320));
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (size == pictureSize_) return;
    pictureSize_ = size;
    viewChanged_ = true;
  }
  wakeUp_.notify_one();
}

void SonarStream::stepsChanged() {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    stepsChanged_ = true;
  }
  wakeUp_.notify_one();
}

FramePtr SonarStream::latestFrame() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return latest_;
}

void SonarStream::saveImage() {
  FramePtr frame;
  bool withRawData;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    frame = latest_;
    withRawData = saveRawImage_;
  }
  recorder_.saveImage(frame, withRawData);
}

void SonarStream::setSaveRawImage(bool enabled) {
  const std::lock_guard<std::mutex> lock(mutex_);
  saveRawImage_ = enabled;
}

StreamInfo SonarStream::info() const {
  StreamInfo out;
  out.source = source_->status();
  const StreamStats::Snapshot received = received_.snapshot();
  out.pingRateHz = received.rateHz;
  out.megabitsPerS = received.megabitsPerS;
  out.received = received.total;
  out.displayRateHz = displayed_.snapshot().rateHz;
  out.video = recorder_.videoStatus();
  out.raw = recorder_.rawStatus();
  const std::lock_guard<std::mutex> lock(mutex_);
  out.skipped = skipped_;
  if (latest_) out.processingMs = latest_->processingMs;
  return out;
}

AppConfig SonarStream::currentConfig() const {
  AppConfig out = config_;
  const SourceStatus status = source_->status();
  if (status.live) out.sonar = status.settings;
  storeStepConfig(steps_, out);
  out.outputFolder = recorder_.folder();
  const std::lock_guard<std::mutex> lock(mutex_);
  out.view = view_;
  out.width = pictureSize_.width;
  out.height = pictureSize_.height;
  out.saveRawImage = saveRawImage_;
  return out;
}

// ---------------------------------------------------------------------------------------------
// Network (or file) thread
// ---------------------------------------------------------------------------------------------

void SonarStream::onMessage(const oculus::Message::ConstPtr& message) {
  received_.add(message->data().size());
  recorder_.onMessage(message);
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (nextMessage_) ++skipped_;  // not processed yet: the new ping takes its place
    nextMessage_ = message;
  }
  wakeUp_.notify_one();
}

// ---------------------------------------------------------------------------------------------
// Processing thread
// ---------------------------------------------------------------------------------------------

void SonarStream::processingLoop() {
  std::string lastError;
  while (true) {
    oculus::Message::ConstPtr message;
    bool redoSteps;
    ViewOptions view;
    cv::Size size;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      wakeUp_.wait(lock, [this] { return quit_ || nextMessage_ || stepsChanged_ || viewChanged_; });
      if (quit_) return;
      message.swap(nextMessage_);
      redoSteps = stepsChanged_;
      stepsChanged_ = viewChanged_ = false;
      view = view_;
      size = pictureSize_;
    }

    try {
      const auto begin = std::chrono::steady_clock::now();
      if (message) {
        std::string error;
        PingPtr ping = decodePing(*message, error);
        if (!ping) {
          if (error != lastError) log_.warning("Ping not displayed: " + error + ".");
          lastError = error;
          continue;
        }
        ping_ = std::move(ping);
      }
      if (!ping_) continue;  // option changed before the first ping
      if (message || redoSteps) runPolarSteps();

      const std::shared_ptr<Frame> frame = render(view, size, message != nullptr);
      frame->time = std::chrono::steady_clock::now();
      frame->processingMs = std::chrono::duration<double, std::milli>(frame->time - begin).count();
      if (frame->newPing) {
        displayed_.add(0, frame->time);
        recorder_.onFrame(frame);
      }
      {
        const std::lock_guard<std::mutex> lock(mutex_);
        latest_ = frame;
      }
      if (frameCallback_) frameCallback_();
      lastError.clear();
    } catch (const std::exception& e) {
      if (e.what() != lastError) log_.error(std::string("Processing failed: ") + e.what());
      lastError = e.what();
    }
  }
}

template <typename F>
void SonarStream::runStep(ProcessingStep& step, F&& run) {
  if (!step.enabled()) return;
  std::string error;
  try {
    run();
    return;
  } catch (const std::exception& e) {
    error = e.what();
  } catch (...) {
    error = "unknown exception";
  }
  step.setEnabled(false);
  log_.error("Step \"" + step.label() + "\" disabled: " + error);
}

void SonarStream::runPolarSteps() {
  const Ping& ping = *ping_;
  const std::array<double, 5> layout{static_cast<double>(ping.raw.rows), static_cast<double>(ping.raw.cols),
                                     ping.rangeResolution, static_cast<double>(ping.frequencyMode),
                                     static_cast<double>(ping.raw.depth())};
  if (layout != layout_) {
    layout_ = layout;
    level_ = 0.0;
    for (const auto& step : steps_) step->reset();
  }

  // 8-bit samples are scaled so that both sample sizes have the same range
  ping.raw.convertTo(polar_, CV_32F, ping.raw.depth() == CV_8U ? 256.0 : 1.0);
  cv::Mat before;
  for (const auto& step : steps_) {
    if (!step->enabled()) continue;
    polar_.copyTo(before);
    runStep(*step, [&] {
      step->processPolar(polar_, ping);
      if (polar_.size() != before.size() || polar_.type() != CV_32FC1) {
        throw std::runtime_error("processPolar() must keep the size and the type of the image");
      }
    });
    if (!step->enabled()) cv::swap(polar_, before);  // it failed: go on with the image it received
  }
}

void SonarStream::updateLevel(const cv::Mat& image, const cv::Mat& mask) {
  // White level: value exceeded by 0.5 % of the pixels, on a sample of the image
  std::vector<float> values;
  const int stride = std::max(1, cvRound(std::sqrt(static_cast<double>(image.total()) / 40000.0)));
  values.reserve(image.total() / (stride * stride) + image.cols);
  for (int row = 0; row < image.rows; row += stride) {
    const float* v = image.ptr<float>(row);
    const uint8_t* m = mask.ptr<uint8_t>(row);
    for (int col = 0; col < image.cols; col += stride) {
      if (m[col] && std::isfinite(v[col])) values.push_back(v[col]);
    }
  }
  if (values.empty()) return;
  const auto nth = values.begin() + static_cast<std::ptrdiff_t>(0.995 * static_cast<double>(values.size() - 1));
  std::nth_element(values.begin(), nth, values.end());
  const double level = *nth;
  if (!(level > 0.0)) return;
  level_ = level_ > 0.0 ? level_ + 0.15 * (level - level_) : level;  // smooth, to avoid flicker
}

std::shared_ptr<Frame> SonarStream::render(const ViewOptions& view, const cv::Size& size, bool newPing) {
  projector_.update(*ping_, {size, view.polar, view.mirror, view.rangeDown});
  const ViewGeometry& geometry = projector_.geometry();
  cv::Mat image;
  projector_.project(polar_, image);

  if (!view.polar) {
    for (const auto& step : steps_) {
      runStep(*step, [&] {
        cv::Mat fan = image;
        step->processFan(fan, *ping_, geometry);
        if (fan.size() != geometry.roi.size() || fan.type() != CV_32FC1) {
          throw std::runtime_error("processFan() must keep the size and the type of the image");
        }
        image = fan;
      });
    }
  }

  if ((view.autoLevel && newPing) || !(level_ > 0.0)) updateLevel(image, projector_.mask());
  const double scale = level_ > 0.0 ? view.brightness / level_ : 0.0;
  cv::Mat gray, color;
  if (std::fabs(view.gamma - 1.0) > 0.01) {
    image.convertTo(image, CV_32F, scale);
    cv::max(image, 0.0, image);
    cv::pow(image, view.gamma, image);
    image.convertTo(gray, CV_8U, 255.0);
  } else {
    image.convertTo(gray, CV_8U, 255.0 * scale);
  }
  applyPalette(gray, color, view.palette);

  auto frame = std::make_shared<Frame>();
  frame->index = ++frameIndex_;
  frame->newPing = newPing;
  frame->ping = ping_;
  frame->polar = polar_.clone();
  frame->geometry = geometry;
  frame->picture = cv::Mat(size, CV_8UC3, backgroundColor());
  color.copyTo(frame->picture(geometry.roi), projector_.mask());
  if (view.grid) drawGrid(frame->picture, geometry);
  if (view.info) drawInfo(frame->picture, infoLines(), geometry);
  return frame;
}

std::vector<std::string> SonarStream::infoLines() const {
  const StreamStats::Snapshot received = received_.snapshot();
  const std::time_t seconds = std::chrono::system_clock::to_time_t(ping_->stamp);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(ping_->stamp.time_since_epoch()).count() % 1000;
  std::tm local{};
  localtime_r(&seconds, &local);
  char date[32];
  std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local);
  return {
      format("Ping rate  %.1f Hz", received.rateHz),
      format("Bandwidth  %.1f Mbit/s", received.megabitsPerS),
      format("Max range  %.1f m", ping_->range),
      format("%.1f MHz  %d beams  %d bit",
             ping_->frequency > 1e5 ? ping_->frequency / 1e6 : (ping_->frequencyMode == 1 ? 1.2 : 3.0), ping_->raw.cols,
             ping_->raw.depth() == CV_8U ? 8 : 16),
      format("Temp.  %.1f C", ping_->temperature),
      format("%s.%03d", date, static_cast<int>(ms)),
  };
}

}  // namespace oculus_app
