// SPDX-License-Identifier: MIT
/**
 *  \file FileReplay.hpp
 *  \brief Replay of a .oculus recording at its original speed.
 */
#pragma once

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "oculus_app/EventLog.hpp"
#include "oculus_app/SonarSource.hpp"

namespace oculus_app {

/**
 *  \class FileReplay
 *  \brief Reads a .oculus file and delivers the pings as a sonar would.
 *
 *  Useful to develop a processing step without the sonar. setRunning() pauses and resumes, and
 *  starts again from the beginning once the file is finished. The sonar settings have no effect.
 */
class FileReplay : public SonarSource {
public:
  /**
   *  \param[in] path File to replay.
   *  \param[in] loop Start again at the end of the file.
   *  \param[in] log Receiver of the messages for the user (must outlive this object).
   */
  FileReplay(std::string path, bool loop, EventLog& log);
  ~FileReplay() override;

  void start(MessageCallback onMessage) override;
  void stop() override;
  void apply(const SonarSettings&) override {}
  void setRunning(bool running) override;
  SourceStatus status() const override;

private:
  void readLoop();
  /** \brief Read the file once. \return False if the thread must end. */
  bool playOnce();

  const std::string path_;     ///< File to replay.
  const bool loop_;            ///< Start again at the end of the file.
  EventLog& log_;              ///< Messages for the user.
  MessageCallback onMessage_;  ///< Receiver of the pings.

  mutable std::mutex mutex_;        ///< Protects the members below.
  std::condition_variable wakeUp_;  ///< Wakes the thread on pause, resume and stop.
  bool quit_{false};                ///< The thread must end.
  bool running_{true};              ///< False when paused.
  LinkState link_{LinkState::Connected};  ///< State shown to the user.
  std::thread thread_;              ///< Runs readLoop().
};

}  // namespace oculus_app
