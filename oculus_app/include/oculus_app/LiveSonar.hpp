// SPDX-License-Identifier: MIT
/**
 *  \file LiveSonar.hpp
 *  \brief Connection to a real sonar through oculus_driver.
 */
#pragma once

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <oculus_driver/AsyncService.h>

#include "oculus_app/EventLog.hpp"
#include "oculus_app/SonarSource.hpp"

namespace oculus_app {

/** \brief Options of LiveSonar. */
struct LiveSonarOptions {
  bool startRunning{true};       ///< Ping as soon as the sonar is connected.
  bool standbyOnExit{true};      ///< Put the sonar in standby when the application closes.
  double temperatureWarn{35.0};  ///< Warning above this temperature [deg C].
  double temperatureStop{40.0};  ///< Standby above this temperature [deg C].
};

/**
 *  \class LiveSonar
 *  \brief Receives the pings and keeps the sonar in the state asked by the user.
 *
 *  Two threads:
 *  - the network thread of oculus_driver (AsyncService) receives the data. The callbacks only copy
 *    the message and store what the sonar reports;
 *  - the command thread is the only one that sends. It compares the state asked by the user with the
 *    state reported by the sonar, and sends the configuration again until they match, or accepts the
 *    values of the sonar after a few seconds. The same loop restores the settings after a
 *    reconnection.
 *
 *  apply() and setRunning() only store the request, so the user interface never waits for the sonar.
 */
class LiveSonar : public SonarSource {
public:
  /**
   *  \param[in] settings Settings sent on the first connection.
   *  \param[in] options Options.
   *  \param[in] log Receiver of the messages for the user (must outlive this object).
   */
  LiveSonar(const SonarSettings& settings, const LiveSonarOptions& options, EventLog& log);
  ~LiveSonar() override;

  void start(MessageCallback onMessage) override;
  void stop() override;
  void apply(const SonarSettings& settings) override;
  void setRunning(bool running) override;
  SourceStatus status() const override;

private:
  using Clock = std::chrono::steady_clock;
  class Driver;

  void commandLoop();
  bool openDriver();
  void closeDriver();
  /** \brief One pass of the command thread. \param[in,out] lock Lock on mutex_, released while sending. */
  void synchronize(std::unique_lock<std::mutex>& lock);
  /** \brief Send the wanted state. \param[in,out] lock Lock on mutex_, released while sending. */
  void send(std::unique_lock<std::mutex>& lock);
  /** \brief Last standby command before closing. \param[in,out] lock Lock on mutex_. */
  void standbyBeforeExit(std::unique_lock<std::mutex>& lock);

  void onPing(const oculus::Message& message);
  void onDummy();
  void onStatus(const OculusStatusMsg& status);
  /** \brief Overheating protection (mutex_ held). \param[in] temperature Temperature [deg C]. */
  void checkTemperature(double temperature);
  /** \return Time without pings after which the sonar is considered silent (mutex_ held). */
  Clock::duration pingTimeout() const;

  const LiveSonarOptions options_;  ///< Options.
  EventLog& log_;                   ///< Messages for the user.
  MessageCallback onMessage_;       ///< Receiver of the pings; set before the threads start.

  mutable std::mutex mutex_;        ///< Protects everything below. Never held while sending.
  std::condition_variable wakeUp_;  ///< Wakes the command thread.
  bool quit_{false};                ///< The command thread must end.
  bool running_;                    ///< The user wants pings.
  bool overheated_{false};          ///< Stopped by the temperature.
  bool warned_{false};              ///< Temperature warning already given.
  bool portError_{false};           ///< The driver could not be opened.
  bool linkUp_{false};              ///< The TCP connection is open.
  SonarSettings requested_;         ///< Settings asked by the user.
  SonarSettings reported_;          ///< Settings of the last ping.
  bool dirty_{true};                ///< The wanted state changed and must be sent.
  bool pending_{false};             ///< Sent, not confirmed yet.
  RangeLimits limits_;              ///< Limits of the connected model.
  std::string description_;         ///< Model and address of the sonar.
  double temperature_{0.0};         ///< Last temperature [deg C].
  bool hasTemperature_{false};      ///< A temperature was received.
  Clock::time_point requestTime_{}; ///< Time of the first send of the pending request.
  Clock::time_point sendTime_{};    ///< Time of the last send.
  Clock::time_point pingTime_{};    ///< Time of the last ping.
  Clock::time_point dummyTime_{};   ///< Time of the last standby message.
  Clock::duration pingInterval_{};  ///< Time between the last two pings (seconds with a low network speed).

  // Command thread only
  std::unique_ptr<oculus::AsyncService> service_;  ///< Network thread.
  std::unique_ptr<Driver> driver_;                 ///< Connection to the sonar.
  std::thread commandThread_;                      ///< Runs commandLoop().
};

}  // namespace oculus_app
