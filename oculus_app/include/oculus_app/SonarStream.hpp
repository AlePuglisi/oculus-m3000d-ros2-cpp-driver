// SPDX-License-Identifier: MIT
/**
 *  \file SonarStream.hpp
 *  \brief The whole application without its windows: reception, processing and recording.
 */
#pragma once

#include <array>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "oculus_app/AppConfig.hpp"
#include "oculus_app/EventLog.hpp"
#include "oculus_app/Frame.hpp"
#include "oculus_app/ImageProjector.hpp"
#include "oculus_app/ProcessingStep.hpp"
#include "oculus_app/Recorder.hpp"
#include "oculus_app/SonarSource.hpp"
#include "oculus_app/StreamStats.hpp"

namespace oculus_app {

/** \brief Numbers shown to the user. */
struct StreamInfo {
  SourceStatus source;        ///< Connection and sonar settings.
  double pingRateHz{0.0};     ///< Pings received per second (measured).
  double megabitsPerS{0.0};   ///< Data received [Mbit/s] (measured).
  double displayRateHz{0.0};  ///< Pictures produced per second (measured).
  uint64_t received{0};       ///< Pings received since the start.
  uint64_t skipped{0};        ///< Pings received but not displayed because the processing is too slow.
  double processingMs{0.0};   ///< Duration of the last processing [ms].
  RecordingStatus video;      ///< Video.
  RecordingStatus raw;        ///< Raw recording.
};

/**
 *  \class SonarStream
 *  \brief Connects the source, the processing steps and the recorder, each in its own thread.
 *
 *  \verbatim
 *  network thread --(latest ping)--> processing thread --(latest frame)--> user interface thread
 *        |                                  |
 *        '--(queue)--> raw data thread      '--(queue)--> picture and video thread
 *  \endverbatim
 *
 *  The network thread only copies the ping in a slot that holds the most recent one. If the
 *  processing or the display is slow, old pings are skipped in the display, and the reception and the
 *  raw recording continue at full rate. All the public methods can be called from any thread and
 *  return immediately, except start() and stop().
 */
class SonarStream {
public:
  /** \param[in] config Options. */
  explicit SonarStream(const AppConfig& config);
  ~SonarStream();

  /** \brief Start the threads. */
  void start();
  /** \brief Put the sonar in standby (if configured), complete the files and join the threads. */
  void stop();

  // Sonar
  void apply(const SonarSettings& settings) { source_->apply(settings); }  ///< \param[in] settings New sonar settings.
  void setRunning(bool running) { source_->setRunning(running); }          ///< \param[in] running True to ping.

  // Display and processing
  ViewOptions view() const;               ///< \return Display options.
  void setView(const ViewOptions& view);  ///< \param[in] view Display options.
  /** \brief Set the size of the picture. \param[in] width Width [pixels]. \param[in] height Height [pixels]. */
  void setPictureSize(int width, int height);
  /** \return Processing steps. The list never changes; their state can be changed at any time. */
  ProcessingSteps& steps() { return steps_; }
  /** \brief Process the last ping again, after a change in the steps. */
  void stepsChanged();

  /** \param[in] callback Called from the processing thread for each new frame. Set it before start(). */
  void setFrameCallback(std::function<void()> callback) { frameCallback_ = std::move(callback); }
  /** \return Last frame, or null before the first ping. */
  FramePtr latestFrame() const;

  // Recording
  void saveImage();                          ///< Save the displayed picture.
  void setSaveRawImage(bool enabled);        ///< \param[in] enabled Save the raw data next to each picture.
  Recorder& recorder() { return recorder_; } ///< \return Recorder.

  StreamInfo info() const;                   ///< \return Numbers for the user interface.
  EventLog& log() { return log_; }           ///< \return Messages for the user.
  AppConfig currentConfig() const;           ///< \return Configuration with all the current values.

private:
  void onMessage(const oculus::Message::ConstPtr& message);
  void processingLoop();
  void runPolarSteps();
  std::shared_ptr<Frame> render(const ViewOptions& view, const cv::Size& size, bool newPing);
  template <typename F>
  void runStep(ProcessingStep& step, F&& run);
  void updateLevel(const cv::Mat& image, const cv::Mat& mask);
  std::vector<std::string> infoLines() const;

  EventLog log_;                          ///< Messages for the user.
  const AppConfig config_;                ///< Initial configuration.
  ProcessingSteps steps_;                 ///< Processing steps.
  StreamStats received_;                  ///< Received pings.
  StreamStats displayed_;                 ///< Produced pictures.
  Recorder recorder_;                     ///< Files.
  std::unique_ptr<SonarSource> source_;   ///< Sonar or recording.
  std::function<void()> frameCallback_;   ///< Tells the user interface that a frame is ready.

  mutable std::mutex mutex_;              ///< Protects the members below; held only for copies.
  std::condition_variable wakeUp_;        ///< Wakes the processing thread.
  oculus::Message::ConstPtr nextMessage_; ///< Most recent message not processed yet.
  bool stepsChanged_{false};              ///< The last ping must be processed again.
  bool viewChanged_{false};               ///< The last ping must be drawn again.
  bool quit_{false};                      ///< The processing thread must end.
  ViewOptions view_;                      ///< Display options.
  cv::Size pictureSize_;                  ///< Size of the picture.
  FramePtr latest_;                       ///< Last frame.
  uint64_t skipped_{0};                   ///< Pings not displayed.
  bool saveRawImage_;                     ///< Save the raw data next to each picture.

  // Processing thread only
  PingPtr ping_;                          ///< Ping being displayed.
  cv::Mat polar_;                         ///< Its polar image after the steps.
  ImageProjector projector_;              ///< Polar image to view.
  std::array<double, 5> layout_{};        ///< Layout of the previous ping, to detect changes.
  double level_{0.0};                     ///< Value displayed as white.
  uint64_t frameIndex_{0};                ///< Index of the next frame.

  bool started_{false};                   ///< start() was called.
  std::thread processingThread_;          ///< Runs processingLoop().
};

}  // namespace oculus_app
