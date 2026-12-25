// SPDX-License-Identifier: MIT
/**
 *  \file SonarSettings.hpp
 *  \brief User-facing sonar settings and their conversion to and from the Oculus fire message.
 */
#pragma once

#include <string>
#include <vector>

#include <oculus_driver/Oculus.h>

namespace oculus_app {

/**
 *  \brief Settings the user can change on the sonar.
 *
 *  Names and values are the same as the parameters of the ROS2 driver, so a configuration can be
 *  copied from one to the other.
 */
struct SonarSettings {
  int frequencyMode{2};      ///< 1: 1.2 MHz, wide aperture. 2: 3.0 MHz, narrow aperture.
  double range{5.0};         ///< Range [m].
  double gainPercent{50.0};  ///< Gain [%], 0.1 to 100.
  int gammaCorrection{127};  ///< Gamma applied by the sonar, 1 to 255 (255 = gamma 1.0, 127 = 0.5).
  int pingRate{0};           ///< Maximum ping rate code: 0: 10 Hz, 1: 15 Hz, 2: 40 Hz, 3: 5 Hz, 4: 2 Hz.
  int networkSpeed{10};      ///< Cap on the sonar output [Mbit/s]; 0 or 255 = no cap.
  int nbeams{1};             ///< 0: 256 beams, 1: 512 beams.
  int bitDepth{16};          ///< Bits per sample, 8 or 16.
  bool gainAssist{false};    ///< Gain assist, only possible at 1.2 MHz.
  bool useSalinity{true};    ///< The sonar computes the sound speed from the salinity.
  double salinity{0.0};      ///< Salinity [ppt], 0 to 100.
  double soundSpeed{1500.0}; ///< Sound speed [m/s], 1400 to 1600; used when useSalinity is false.
};

/** \brief Maximum range of the connected sonar in each frequency mode (M3000d by default). */
struct RangeLimits {
  double low{30.0};  ///< Maximum range in frequency mode 1 [m].
  double high{5.0};  ///< Maximum range in frequency mode 2 [m].

  /** \param[in] frequencyMode 1 or 2. \return Maximum range [m]. */
  double forMode(int frequencyMode) const { return frequencyMode == 1 ? low : high; }
};

constexpr double kMinRange = 0.3;  ///< Minimum range [m].

/**
 *  \brief Force every setting into its accepted range.
 *  \param[in] settings Settings to check.
 *  \param[in] limits Range limits of the sonar.
 *  \return Valid settings.
 */
SonarSettings sanitized(SonarSettings settings, const RangeLimits& limits);

/**
 *  \brief Build the fire message that applies the settings.
 *
 *  The flags the application relies on (range in metres, gains sent with each row, simple ping)
 *  are always set. Bit 7 (fire only on request) is always 0: it breaks the connection.
 *
 *  \param[in] settings Settings to send.
 *  \param[in] standby True to stop the pings.
 *  \return Fire message (the driver fills its header).
 */
OculusSimpleFireMessage toFireMessage(const SonarSettings& settings, bool standby);

/**
 *  \brief Settings reported by the sonar in a ping.
 *
 *  The sonar does not report the ping rate and the network speed: they are copied from the request.
 *  At 3.0 MHz the reported gain is 40 + 0.6 x requested: it is converted back.
 *
 *  \param[in] echo Fire message at the start of the ping.
 *  \param[in] requested Settings sent to the sonar.
 *  \return Settings in use.
 */
SonarSettings fromEcho(const OculusSimpleFireMessage& echo, const SonarSettings& requested);

/**
 *  \brief Compare the requested settings with the reported ones.
 *  \param[in] requested Settings sent to the sonar.
 *  \param[in] reported Settings reported by the sonar.
 *  \return One text per difference, for example "range 10.0 m (sonar: 5.0 m)". Empty if they match.
 */
std::vector<std::string> differences(const SonarSettings& requested, const SonarSettings& reported);

/** \param[in] code Ping rate code, 0 to 4. \return Maximum ping rate [Hz]. */
double pingRateHz(int code);

}  // namespace oculus_app
