// SPDX-License-Identifier: MIT
/**
 *  \file Recorder.hpp
 *  \brief Saves pictures, videos and raw sonar data without slowing down the stream.
 */
#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>

#include <oculus_driver/OculusMessage.h>

#include "oculus_app/EventLog.hpp"
#include "oculus_app/Frame.hpp"
#include "oculus_app/WorkerQueue.hpp"

namespace oculus_app {

/** \brief State of a recording, for the user interface. */
struct RecordingStatus {
  bool active{false};     ///< Recording in progress.
  double seconds{0.0};    ///< Duration so far [s].
  uint64_t written{0};    ///< Pings written.
  uint64_t dropped{0};    ///< Pings lost because the disk or the encoder is too slow.
  std::string path;       ///< File.
};

/**
 *  \class Recorder
 *  \brief Writes files from two worker threads: one for pictures and videos, one for raw data.
 *
 *  Every method returns immediately and can be called from any thread.
 */
class Recorder {
public:
  /** \param[in] folder Output folder, created when needed. \param[in] videoFps Frame rate of the videos.
   *  \param[in] log Messages for the user (must outlive this object). */
  Recorder(std::string folder, double videoFps, EventLog& log);
  /** \brief Complete the open files. */
  ~Recorder();

  /** \param[in] folder Output folder of the next files; "~" is accepted. */
  void setFolder(const std::string& folder);
  /** \return Output folder. */
  std::string folder() const;

  /**
   *  \brief Save the displayed picture (PNG).
   *  \param[in] frame Frame to save.
   *  \param[in] withRawData Also save the raw polar image (16-bit PNG) and its metadata (YAML).
   */
  void saveImage(const FramePtr& frame, bool withRawData);

  /** \brief Start a video of the displayed picture (MP4). */
  void startVideo();
  /** \brief Finish the video. */
  void stopVideo();
  /** \return State of the video. */
  RecordingStatus videoStatus() const;

  /** \brief Start recording the messages of the sonar (.oculus file). */
  void startRaw();
  /** \brief Finish the raw recording. */
  void stopRaw();
  /** \return State of the raw recording. */
  RecordingStatus rawStatus() const;

  /** \brief Give a new picture (processing thread). \param[in] frame Frame. */
  void onFrame(const FramePtr& frame);
  /** \brief Give a new message (network thread). \param[in] message Message. */
  void onMessage(const oculus::Message::ConstPtr& message);

private:
  struct Video;
  struct Raw;
  std::string newFilePath(const std::string& prefix, const std::string& extension);

  EventLog& log_;             ///< Messages for the user.
  const double videoFps_;     ///< Frame rate of the videos.
  mutable std::mutex mutex_;  ///< Protects the members below; never held while writing.
  std::string folder_;        ///< Output folder.
  std::shared_ptr<Video> video_;  ///< Current video, or null.
  std::shared_ptr<Raw> raw_;      ///< Current raw recording, or null.

  // Last members: destroyed first, which completes the waiting jobs
  WorkerQueue mediaWorker_;  ///< Pictures and videos.
  WorkerQueue rawWorker_;    ///< Raw data.
};

/** \param[in] path Path that may start with "~". \return Path with the home folder. */
std::string expandHome(const std::string& path);

}  // namespace oculus_app
