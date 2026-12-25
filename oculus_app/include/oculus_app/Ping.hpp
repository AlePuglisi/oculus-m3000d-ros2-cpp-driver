// SPDX-License-Identifier: MIT
/**
 *  \file Ping.hpp
 *  \brief One sonar ping, decoded and independent from the network buffers.
 */
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include <oculus_driver/OculusMessage.h>

namespace oculus_app {

/**
 *  \brief Raw image of one ping and everything needed to interpret it.
 *
 *  A ping never changes once decoded: it is shared between threads without copies or locks.
 */
struct Ping {
  uint32_t id{0};                                   ///< Ping number given by the sonar.
  std::chrono::system_clock::time_point stamp{};    ///< Time at which the computer received the ping.
  double sonarTime{0.0};                            ///< Ping start on the sonar clock [s].

  /// Echoes exactly as sent by the sonar: one row per range (row 0 is the closest), one column per
  /// beam, CV_8UC1 or CV_16UC1.
  cv::Mat raw;
  std::vector<uint32_t> rowGains;  ///< Gain of each row; empty if the sonar did not send it.
  std::vector<float> bearings;     ///< Angle of each beam [rad], positive to the right. Not evenly spaced.

  double range{0.0};            ///< Configured range [m].
  double rangeResolution{0.0};  ///< Range covered by one row [m].

  int frequencyMode{0};      ///< 1 = 1.2 MHz, 2 = 3.0 MHz.
  double frequency{0.0};     ///< Acoustic frequency [Hz].
  double gainPercent{0.0};   ///< Gain reported by the sonar [%] (40 to 100 at 3.0 MHz).
  double soundSpeed{0.0};    ///< Sound speed used by the sonar [m/s].
  double temperature{0.0};   ///< Temperature [deg C].
  double pressure{0.0};      ///< Pressure [bar].
  double heading{0.0};       ///< Heading [deg].
  double pitch{0.0};         ///< Pitch [deg].
  double roll{0.0};          ///< Roll [deg].

  std::size_t messageBytes{0};  ///< Size of the network message [bytes].

  /** \return Distance covered by the image [m]. */
  double imageRange() const { return rangeResolution * raw.rows; }
};

using PingPtr = std::shared_ptr<const Ping>;  ///< Shared, read-only ping.

/**
 *  \brief Decode a ping message (versions 1 and 2).
 *
 *  All the sizes are checked against the length of the message, so a damaged message or file is
 *  refused instead of being read out of bounds.
 *
 *  \param[in] message Message from the sonar or from a recording.
 *  \param[out] error Reason of the failure.
 *  \return The ping, or null if the message cannot be decoded.
 */
PingPtr decodePing(const oculus::Message& message, std::string& error);

}  // namespace oculus_app
