// SPDX-License-Identifier: MIT
/**
 *  \file SonarSource.hpp
 *  \brief Where the pings come from: a connected sonar (LiveSonar) or a recording (FileReplay).
 */
#pragma once

#include <functional>
#include <string>

#include <oculus_driver/OculusMessage.h>

#include "oculus_app/SonarSettings.hpp"

namespace oculus_app {

/** \brief What the source is doing. */
enum class LinkState {
  Error,       ///< Cannot start (for example network port already used).
  Searching,   ///< Waiting for a sonar on the network.
  Connected,   ///< Connected, no ping received yet.
  Pinging,     ///< Receiving pings.
  Standby,     ///< Connected, the sonar does not ping.
  Overheated,  ///< In standby because the sonar is too hot.
  Finished     ///< End of the recording.
};

/** \brief State of a source, copied for the user interface. */
struct SourceStatus {
  LinkState link{LinkState::Searching};  ///< What the source is doing.
  std::string description;               ///< Sonar model and address, or file name.
  bool live{true};                       ///< False for a recording: the sonar settings have no effect.
  bool running{false};                   ///< True if the user wants pings.
  double temperature{0.0};               ///< Last temperature [deg C].
  bool hasTemperature{false};            ///< A temperature was received.
  RangeLimits limits;                    ///< Range limits of the connected model.
  SonarSettings settings;                ///< Settings requested, corrected with what the sonar accepted.
  bool settingsPending{false};           ///< Waiting for the sonar to confirm the settings.
};

/** \brief Text for a state. \param[in] state State. \return Short description. */
std::string toString(LinkState state);

/**
 *  \class SonarSource
 *  \brief Produces ping messages from its own thread.
 */
class SonarSource {
public:
  /// Called for each ping with a message that belongs to the receiver. It runs in the network (or
  /// file) thread: it must only store the message and return.
  using MessageCallback = std::function<void(const oculus::Message::ConstPtr&)>;

  virtual ~SonarSource() = default;

  /** \brief Start producing pings. \param[in] onMessage Receiver of the pings. */
  virtual void start(MessageCallback onMessage) = 0;
  /** \brief Stop and join the threads. No callback runs after this returns. */
  virtual void stop() = 0;
  /** \brief Ask for new sonar settings; returns immediately. \param[in] settings Settings. */
  virtual void apply(const SonarSettings& settings) = 0;
  /** \brief Start or stop the pings; returns immediately. \param[in] running True to ping. */
  virtual void setRunning(bool running) = 0;
  /** \return Copy of the current state. */
  virtual SourceStatus status() const = 0;
};

}  // namespace oculus_app
