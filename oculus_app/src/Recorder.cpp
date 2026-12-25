// SPDX-License-Identifier: MIT
/**
 *  \file Recorder.cpp
 *  \brief Implementation of oculus_app::Recorder.
 */
#include "oculus_app/Recorder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <oculus_driver/Recorder.h>

#include "oculus_app/Overlay.hpp"

namespace oculus_app {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr std::size_t kMaxMediaBytes = 400u << 20;  ///< Pictures waiting to be encoded.
constexpr std::size_t kMaxRawBytes = 500u << 20;    ///< Raw data waiting to be written.
constexpr double kMaxStillSeconds = 10.0;           ///< Longer pauses without pings are shortened in the video.

/** \brief Local date and time with milliseconds, for file names. */
std::string timeTag(std::chrono::system_clock::time_point time) {
  const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count() % 1000;
  std::tm local{};
  localtime_r(&seconds, &local);
  char date[32], tag[48];
  std::strftime(date, sizeof(date), "%Y%m%d_%H%M%S", &local);
  std::snprintf(tag, sizeof(tag), "%s_%03d", date, static_cast<int>(ms));
  return tag;
}

/** \brief Metadata needed to use the raw image later. */
void writeMetadata(const std::string& path, const Ping& ping) {
  cv::FileStorage file(path, cv::FileStorage::WRITE);
  if (!file.isOpened()) throw std::runtime_error("cannot write " + path);
  std::vector<double> bearings(ping.bearings.begin(), ping.bearings.end());
  for (double& bearing : bearings) bearing *= 180.0 / CV_PI;
  std::vector<double> gains(ping.rowGains.begin(), ping.rowGains.end());
  file << "ping_id" << static_cast<int>(ping.id);
  file << "unix_time" << std::chrono::duration<double>(ping.stamp.time_since_epoch()).count();
  file << "sonar_time" << ping.sonarTime;
  file << "frequency_mode" << ping.frequencyMode << "frequency_hz" << ping.frequency;
  file << "range_m" << ping.range << "range_resolution_m" << ping.rangeResolution;
  file << "gain_percent" << ping.gainPercent << "sound_speed" << ping.soundSpeed;
  file << "temperature" << ping.temperature << "pressure_bar" << ping.pressure;
  file << "heading_deg" << ping.heading << "pitch_deg" << ping.pitch << "roll_deg" << ping.roll;
  file << "bearings_deg" << bearings << "row_gains" << gains;
}

/** \brief oculus::Recorder that tells when the disk is full. */
class CheckedRecorder : public oculus::Recorder {
public:
  bool good() const { return file_.good(); }
};

}  // namespace

std::string expandHome(const std::string& path) {
  if (path.empty() || path[0] != '~' || (path.size() > 1 && path[1] != '/')) return path;
  const char* home = std::getenv("HOME");
  return home ? home + path.substr(1) : path;
}

/** \brief Video being written. The counters are read by the user interface; the rest belongs to the worker. */
struct Recorder::Video {
  std::string path;
  double fps{25.0};
  Clock::time_point start{Clock::now()};
  std::atomic<bool> failed{false};
  std::atomic<uint64_t> written{0}, dropped{0};

  cv::VideoWriter writer;
  cv::Size size;
  cv::Mat last;               ///< Last picture, repeated to keep the real speed.
  Clock::time_point lastTime; ///< Its time.
  double position{0.0};       ///< Time in the video [s].
  int64_t frames{0};          ///< Frames written.
};

/** \brief Raw recording. The counters are read by the user interface; the file belongs to the worker. */
struct Recorder::Raw {
  std::string path;
  Clock::time_point start{Clock::now()};
  std::atomic<bool> failed{false};
  std::atomic<uint64_t> written{0}, dropped{0};
  CheckedRecorder file;
};

Recorder::Recorder(std::string folder, double videoFps, EventLog& log)
    : log_(log), videoFps_(std::clamp(videoFps, 1.0, 60.0)), folder_(expandHome(folder)), mediaWorker_(kMaxMediaBytes),
      rawWorker_(kMaxRawBytes) {}

Recorder::~Recorder() {
  stopVideo();
  stopRaw();
}

void Recorder::setFolder(const std::string& folder) {
  const std::lock_guard<std::mutex> lock(mutex_);
  folder_ = expandHome(folder);
}

std::string Recorder::folder() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return folder_;
}

std::string Recorder::newFilePath(const std::string& prefix, const std::string& extension) {
  return (fs::path(folder()) / (prefix + timeTag(std::chrono::system_clock::now()) + extension)).string();
}

void Recorder::saveImage(const FramePtr& frame, bool withRawData) {
  if (!frame || !frame->ping) {
    log_.warning("No image to save yet.");
    return;
  }
  const std::string path = newFilePath("sonar_", ".png");
  const bool accepted = mediaWorker_.post(
      [this, frame, withRawData, path] {
        try {
          fs::create_directories(fs::path(path).parent_path());
          bool ok = cv::imwrite(path, frame->picture);
          if (ok && withRawData) {
            const std::string base = path.substr(0, path.size() - 4);
            ok = cv::imwrite(base + "_raw.png", frame->ping->raw);
            writeMetadata(base + "_raw.yaml", *frame->ping);
          }
          if (!ok) throw std::runtime_error("cannot write " + path);
          log_.info("Image saved: " + path);
        } catch (const std::exception& e) {
          log_.error(std::string("Image not saved: ") + e.what());
        }
      },
      frame->picture.total() * frame->picture.elemSize());
  if (!accepted) log_.warning("Image not saved: the disk is too slow.");
}

// ---------------------------------------------------------------------------------------------
// Video
// ---------------------------------------------------------------------------------------------

void Recorder::startVideo() {
  auto video = std::make_shared<Video>();
  video->path = newFilePath("sonar_", ".mp4");
  video->fps = videoFps_;
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!video_ || video_->failed) video_ = std::move(video);
}

void Recorder::stopVideo() {
  std::shared_ptr<Video> video;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    video.swap(video_);
  }
  if (!video) return;
  mediaWorker_.post([this, video] {
    if (video->failed) return;
    if (!video->writer.isOpened()) {
      log_.warning("Video empty: no ping was received.");
      return;
    }
    video->writer.release();
    log_.info("Video saved: " + video->path);
  });
}

void Recorder::onFrame(const FramePtr& frame) {
  std::shared_ptr<Video> video;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    video = video_;
  }
  if (!video || video->failed) return;

  const bool accepted = mediaWorker_.post(
      [this, video, frame] {
        if (video->failed) return;
        try {
          if (!video->writer.isOpened()) {
            // The size of a video cannot change: it is the one of the first picture (even numbers)
            video->size = cv::Size(frame->picture.cols & ~1, frame->picture.rows & ~1);
            fs::create_directories(fs::path(video->path).parent_path());
            if (!video->writer.open(video->path, cv::VideoWriter::fourcc('m', 'p', '4', 'v'), video->fps, video->size)) {
              throw std::runtime_error("cannot create " + video->path);
            }
          } else {
            const double elapsed = std::chrono::duration<double>(frame->time - video->lastTime).count();
            video->position += std::clamp(elapsed, 0.0, kMaxStillSeconds);
            // Repeat the previous picture until the time of this one: the video plays at the real
            // speed whatever the ping rate is
            const auto due = static_cast<int64_t>(std::floor(video->position * video->fps));
            for (; video->frames < due; ++video->frames) video->writer.write(video->last);
          }
          video->lastTime = frame->time;
          if (frame->picture.size() == video->size) {
            video->last = frame->picture;
          } else {  // the window was resized: fit the picture in the video
            const double scale = std::min(static_cast<double>(video->size.width) / frame->picture.cols,
                                          static_cast<double>(video->size.height) / frame->picture.rows);
            const cv::Size fitted(std::clamp(cvRound(frame->picture.cols * scale), 1, video->size.width),
                                  std::clamp(cvRound(frame->picture.rows * scale), 1, video->size.height));
            cv::Mat page(video->size, CV_8UC3, backgroundColor());
            const cv::Rect place((video->size.width - fitted.width) / 2, (video->size.height - fitted.height) / 2,
                                 fitted.width, fitted.height);
            cv::resize(frame->picture, page(place), fitted, 0, 0, cv::INTER_AREA);
            video->last = page;
          }
          if (video->frames == 0) {
            video->writer.write(video->last);
            ++video->frames;
          }
          ++video->written;
        } catch (const std::exception& e) {
          video->failed = true;
          log_.error(std::string("Video stopped: ") + e.what());
        }
      },
      frame->picture.total() * frame->picture.elemSize());
  if (!accepted) ++video->dropped;
}

RecordingStatus Recorder::videoStatus() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  RecordingStatus out;
  if (!video_) return out;
  out.active = !video_->failed;
  out.seconds = std::chrono::duration<double>(Clock::now() - video_->start).count();
  out.written = video_->written;
  out.dropped = video_->dropped;
  out.path = video_->path;
  return out;
}

// ---------------------------------------------------------------------------------------------
// Raw data
// ---------------------------------------------------------------------------------------------

void Recorder::startRaw() {
  auto raw = std::make_shared<Raw>();
  raw->path = newFilePath("sonar_", ".oculus");
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (raw_ && !raw_->failed) return;
    raw_ = raw;
  }
  rawWorker_.post([this, raw] {
    try {
      fs::create_directories(fs::path(raw->path).parent_path());
      raw->file.open(raw->path);
    } catch (const std::exception& e) {
      raw->failed = true;
      log_.error(std::string("Raw recording not started: ") + e.what());
    }
  });
}

void Recorder::stopRaw() {
  std::shared_ptr<Raw> raw;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    raw.swap(raw_);
  }
  if (!raw) return;
  rawWorker_.post([this, raw] {
    if (raw->failed) return;
    raw->file.close();
    if (!raw->file.good()) {
      log_.error("Raw recording incomplete (disk full?): " + raw->path);
    } else {
      log_.info("Raw data saved: " + raw->path + " (" + std::to_string(raw->written) + " pings)");
    }
  });
}

void Recorder::onMessage(const oculus::Message::ConstPtr& message) {
  std::shared_ptr<Raw> raw;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    raw = raw_;
  }
  if (!raw || raw->failed) return;
  const bool accepted = rawWorker_.post(
      [this, raw, message] {
        if (raw->failed) return;
        raw->file.write(*message);
        if (raw->file.good()) {
          ++raw->written;
        } else {
          raw->failed = true;
          log_.error("Raw recording stopped, cannot write (disk full?): " + raw->path);
        }
      },
      message->data().size());
  if (!accepted) ++raw->dropped;
}

RecordingStatus Recorder::rawStatus() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  RecordingStatus out;
  if (!raw_) return out;
  out.active = !raw_->failed;
  out.seconds = std::chrono::duration<double>(Clock::now() - raw_->start).count();
  out.written = raw_->written;
  out.dropped = raw_->dropped;
  out.path = raw_->path;
  return out;
}

}  // namespace oculus_app
