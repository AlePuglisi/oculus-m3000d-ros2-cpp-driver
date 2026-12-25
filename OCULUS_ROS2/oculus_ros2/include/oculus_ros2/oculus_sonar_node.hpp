/*
 * BSD 3-Clause License
 *
 * Copyright (c) 2022, ENSTA-Bretagne
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this
 *    list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/**
 *  \file oculus_sonar_node.hpp
 *  \brief ROS 2 node \c oculus_sonar: driver of the Oculus M3000d multibeam sonar.
 *
 *  Wraps oculus::SonarDriver (oculus_driver_lib): connects to the sonar, sends the ping
 *  configuration built from the ROS parameters and publishes every ping. Launched as
 *  \c /sonar/oculus_sonar by multi_sensors.launch.py.
 *
 *  Topics (relative to the namespace, best effort, depth 1):
 *  - \c ping (oculus_interfaces/Ping): ping image and settings;
 *  - \c oculus_ping (oculus_interfaces/OculusPing2): the fields of OculusSimplePingResult2, with
 *    \c ping_start_time on the sonar clock;
 *  - \c status (oculus_interfaces/OculusStatus): sonar status messages;
 *  - \c temperature (sensor_msgs/Temperature), \c pressure (sensor_msgs/FluidPressure): from each
 *    ping, and from the status messages while the sonar is in standby.
 *
 *  This header also holds the parameter tables (namespace params), the bit masks of the fire
 *  message flags and the comparison helper used to check the sonar feedback.
 *
 *  \author ENSTA Bretagne Robotics (original Oculus M1200d ROS 2 driver,
 *          https://github.com/godardma/oculus_ros2); adapted for the M3000d and the Barreleye
 *          payload by Alessandro Puglisi (2026)
 *
 *  \copyright BSD 3-Clause License, Copyright (c) 2022, ENSTA-Bretagne (full notice above).
 */

#ifndef OCULUS_ROS2__OCULUS_SONAR_NODE_HPP_
#define OCULUS_ROS2__OCULUS_SONAR_NODE_HPP_

#include <oculus_driver/AsyncService.h>
#include <oculus_driver/SonarDriver.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include <oculus_interfaces/msg/oculus_status.hpp>
#include <oculus_interfaces/msg/ping.hpp>
#include <oculus_interfaces/msg/oculus_ping2.hpp>
#include <oculus_ros2/conversions.hpp>
#include <oculus_ros2/ping_stamper.hpp>
#include <rcl_interfaces/msg/parameter_descriptor.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/fluid_pressure.hpp>
#include <sensor_msgs/msg/temperature.hpp>


/**
 *  \brief Snapshot of the user-facing sonar settings.
 *
 *  Value-initialised on purpose: every field has a defined value before the first feedback from
 *  the sonar arrives. The node keeps two copies: what the sonar really uses and what the ROS
 *  parameter server holds (see OculusSonarNode).
 */
struct SonarParameters {
  int frequency_mode{0};         ///< 1 = low frequency (1.2 MHz, wide), 2 = high frequency (3.0 MHz, narrow).
  int ping_rate{0};              ///< Oculus PingRateType value (pingRateNormal ... pingRateStandby).
  int nbeams{0};                 ///< 0 = 256 beams, 1 = 512 beams.
  int bit_depth{0};              ///< Bits per sample, 8 or 16 (flags bit 1); 0 = not known yet.
  bool gain_assist{false};       ///< Gain assist flag.
  double range{0.0};             ///< Range [m].
  int gamma_correction{0};       ///< Gamma correction, 1 to 255 (255 = gamma 1.0).
  double gain_percent{0.0};      ///< Gain [%].
  double sound_speed{0.0};       ///< Sound speed [m/s]; 0 = computed by the sonar from salinity.
  bool use_salinity{false};      ///< Let the sonar compute the sound speed from salinity.
  double salinity{0.0};          ///< Salinity [ppt].
  bool scientific_mode{false};   ///< Scientific data mode (not implemented).
  bool gain_boost{false};        ///< Gain boost (not implemented).
  bool transmit_boost{false};    ///< Transmit boost (not implemented).
  int network_speed{0};          ///< Requested output cap [Mbit/s]; the sonar does not echo it reliably (SON-05).
};

/**
 *  \brief Bit masks of PingConfig::flags (the "flags" byte of the fire message).
 */
namespace flagByte {
const int RANGE_AS_METERS = 0x01; ///< bit 0: 0 = interpret range as percent, 1 = interpret range as meters
/// bit 1: 0 = 8-bit samples, 1 = 16-bit samples. Set from the \c bit_depth parameter with every
/// request; the M3000d echoes it in the ping's fire message (0x4f in the 2026-12-07 bags).
const int SIXTEEN_BIT_IMG = 0x02;
const int SEND_GAINS = 0x04;      ///< bit 2: 0 = won't send gain, 1 = send gain
const int SIMPLE_PING = 0x08;     ///< bit 3: 0 = send full return message, 1 = send simple return message
const int GAIN_ASSIST = 0x10;     ///< bit 4: gain assist
// const int LOW_POWER = 0x20;    // bit 5: low power mode (vendor NT-148-D00527); not used
const int NBEAMS = 0x40;          ///< bit 6: enable 512 beams
// const int NETWORK_TRIGGER = 0x80; // bit 7: fire only when instructed. MUST stay 0: this driver relies on
//                                 // automatic pings (the connection breaks otherwise)
}  // namespace flagByte

/**
 *  \brief Bit masks of the extended flags word (OculusSimpleFireMessage2).
 *
 *  Not used yet: the PingConfig of the driver version in use has no extFlags field.
 */
namespace extFlagsWord {
// in OculusSimpleFireMessage2 structure 
const int GAIN_REDUCE_6DB = 0x00000001;		    ///< bit 0: gain reduce 6 dB. Not tested
const int GAIN_REDUCE_12DB = 0x00000002;	    ///< bit 1: gain reduce 12 dB. Not tested
const int GAIN_BOOST = 0x00000004;			      ///< bit 2: gain boost. Not tested
const int CHIRP_ENABLE = 0x00000008;		      ///< bit 3: chirp enable. Not tested
const int TRANSMIT_BOOST = 0x00000010;		    ///< bit 4: transmit boost. Not tested
const int ADVANCED_COMPRESSION = 0x00000020;  ///< bit 5: advanced compression. Not tested
const int _4BIT_BMG = 0x00000040;             ///< bit 6: 4-bit image; overrides flags16BitBmg in flags field. Not tested
const int UDP_DATA_OUTPUT = 0x00000080;		    ///< bit 7: UDP data output. Not tested
const int EXTENDED_TEMPERATURE = 0x00000100;  ///< bit 8: extended temperature. Not tested
const int SCIENTIFIC_DATA_MODE = 0x00000200;  ///< bit 9: image pixels are 32 bits when this bit is set.
} // namespace extFlagWord

/**
 *  \brief Declarative description of every dynamic ROS parameter (name, range, default, doc).
 *
 *  The constructor loops over these tables to declare the parameters, so adding a parameter
 *  starts here (then add it to dynamic_parameters_names_ and handle it in updateLocalParameters /
 *  sendParamToSonar).
 */
namespace params {

const double TEMPERATURE_WARN_DEFAULT_VALUE = 30.;  ///< Default \c temperature_warn [deg C].
const double TEMPERATURE_STOP_DEFAULT_VALUE = 35.;  ///< Default \c temperature_stop [deg C] (standby above).
const bool RUN_MODE_DEFAULT_VALUE = true;           ///< Default \c run (ping when somebody listens).

/** \brief Description of a boolean parameter. */
struct BoolParam {
  const std::string name;   ///< ROS parameter name.
  const bool default_val;   ///< Default value.
  const std::string desc;   ///< Description shown by <tt>ros2 param describe</tt>.
};

// NOTE: the identifier keeps its historical spelling (GAIN_ASSIT) so other files still compile.
// Default is false: gain assist is forced off at frequency_mode 2 (the default mode) anyway.
/// \c gain_assist (historical identifier spelling, see the note above).
const BoolParam GAIN_ASSIT = {"gain_assist", false, "Gain assist (only usable in frequency_mode 1, currently unreliable)."};
/// \c use_salinity.
const BoolParam USE_SALINITY = {"use_salinity", true, "Let the sonar compute the sound speed from salinity (sound_speed is then ignored)."};

// Not implemented yet in this driver: setting them to true is rejected.
/// \c switch_scientific_data_mode (not implemented: true is rejected).
const BoolParam SWITCH_SCIENTIFIC_DATA_MODE = {"switch_scientific_data_mode",false,"NOT IMPLEMENTED. Image pixels are 32 bits when set"};
/// \c set_gain_boost (not implemented: true is rejected).
const BoolParam SET_GAIN_BOOST = {"set_gain_boost",false,"NOT IMPLEMENTED. Might be rx gain boost."};
/// \c set_transmit_boost (not implemented: true is rejected).
const BoolParam SET_TRANSMIT_BOOST = {"set_transmit_boost",false,"NOT IMPLEMENTED. Boost transmit signal."};

/// All boolean parameters, declared in this order.
const std::vector<BoolParam> BOOL = {GAIN_ASSIT, USE_SALINITY,SWITCH_SCIENTIFIC_DATA_MODE,SET_GAIN_BOOST,SET_TRANSMIT_BOOST};

/** \brief Description of an integer parameter with its range. */
struct IntParam {
  const std::string name;   ///< ROS parameter name.
  const int min;            ///< Minimum value.
  const int max;            ///< Maximum value.
  const int default_val;    ///< Default value.
  const std::string desc;   ///< Description shown by <tt>ros2 param describe</tt>.
  /// Step of the declared range: the valid values are min + k * step, and max (8..16 step 8
  /// allows 8 and 16 only). ROS rejects any other value, in the YAML too.
  const int step{1};
};

/// \c frequency_mode: 1 low frequency, 2 high frequency.
const IntParam FREQUENCY_MODE = {
    "frequency_mode", 1, 2, 2,
    "Sonar beam frequency mode.\n"
    "\t1: Low frequency  (1.2MHz, wide aperture).\n"
    "\t2: High frequency (3.0Mhz, narrow aperture)."
};

/// \c ping_rate: Oculus PingRateType value.
const IntParam PING_RATE = {
    "ping_rate", 0, 5, 0,
    "Frequency of ping fires.\n\t" + std::to_string(pingRateNormal) + ": 10Hz max ping rate.\n\t" + std::to_string(pingRateHigh) +
        ": 15Hz max ping rate.\n\t" + std::to_string(pingRateHighest) + ": 40Hz max ping rate.\n\t" +
        std::to_string(pingRateLow) + ": 5Hz max ping rate.\n\t" + std::to_string(pingRateLowest) + ": 2Hz max ping rate.\n\t" +
        std::to_string(pingRateStandby) + ": Standby mode (no ping fire)"
};

/// \c nbeams: 0 = 256 beams, 1 = 512 beams.
const IntParam NBEAMS = {
    "nbeams", 0, 1, 1,
    "Number of ping beams.\n"
    "\t0: Oculus outputs 256 beams.\n"
    "\t1: Oculus outputs 512 beams."
};

/// \c bit_depth: bits per image sample, 8 or 16 (flags bit 1). Live.
const IntParam BIT_DEPTH = {
    "bit_depth", 8, 16, 16,
    "Bits per image sample (8 or 16).\n"
    "\t16: full dynamic range of the echoes (default).\n"
    "\t8: half the ping size, so twice the ping rate under the same network_speed cap; the sonar\n"
    "\t   compresses the echoes into 256 levels (weak returns lose detail, strong ones may clip).",
    8
};

/// \c gamma_correction, 1 to 255.
const IntParam GAMMA_CORRECTION = {"gamma_correction", 1, 255, 153, "Gamma correction, min=1, max=255."};

/// \c network_speed: Oculus networkSpeed [Mbit/s]. The sonar throttles its own output (not the
/// Ethernet link). Sent with every configuration request, so it is applied at connection and on
/// every change (SON-05).
const IntParam NETWORK_SPEED = {
    "network_speed", 0, 255, 10,
    "Maximum sonar output in Mbit/s (Oculus networkSpeed). 0 or 255 = link speed (no cap).\n"
    "\tA ping takes about size / network_speed to arrive (264 kB at 10 Mbit/s: ~0.21 s), so a low\n"
    "\tvalue lowers the ping rate and delays each ping's publication (not its host_receive stamp,\n"
    "\ttaken when the header arrives)."
};

/// All integer parameters, declared in this order.
const std::vector<IntParam> INT = {FREQUENCY_MODE, PING_RATE, NBEAMS, BIT_DEPTH, GAMMA_CORRECTION,
    NETWORK_SPEED};

/** \brief Description of a floating-point parameter with its range. */
struct DoubleParam {
  const std::string name;     ///< ROS parameter name.
  const double min;           ///< Minimum value.
  const double max;           ///< Maximum value.
  const double step; ///< informational only: the ROS range is declared continuous (step 0)
  const double default_val;   ///< Default value.
  const std::string desc;     ///< Description shown by <tt>ros2 param describe</tt>.
};

/// \c range [m], 0.3 to 30.
const DoubleParam RANGE = {"range", .3, 30., .1, 5., "Sonar range (in meters), min=0.3, max=30.0."};
/// \c gain_percent [%], 0.1 to 100.
const DoubleParam GAIN_PERCENT = {"gain_percent", .1, 100., .1, 50., "Gain percentage (%), min=0.1, max=100.0."};
/// \c sound_speed [m/s]: 0 = computed by the sonar, otherwise 1400 to 1600.
const DoubleParam SOUND_SPEED = {"sound_speed", 0., 1600., .1, 0.,
    "Sound speed (in m/s). 0 = computed by the sonar from salinity, otherwise 1400.0 to 1600.0. "
    "Values other than 0 are ignored while use_salinity is true."};
/// \c salinity [ppt], 0 to 100.
const DoubleParam SALINITY = {"salinity", 0., 100., .1, 0.,
    "Salinity (in parts per thousand (ppt,ppm,g/kg), "
     "used to calculate sound speed when use_salinity is true), min=0.0, max=100"};

/// All floating-point parameters, declared in this order.
const std::vector<DoubleParam> DOUBLE = {RANGE, GAIN_PERCENT, SOUND_SPEED, SALINITY};

}  // namespace params

/** \brief Helpers of OculusSonarNode. */
namespace detail {

/**
 *  \brief Two doubles closer than this are considered equal when comparing what we asked the
 *         sonar for with what it reports back (half of the 0.1 resolution of the tables above).
 *
 *  Tune it to the real resolution of the sonar if you see spurious mismatch warnings.
 */
constexpr double FLOAT_TOLERANCE = 0.05;

/**
 *  \brief "Different" test that is safe for doubles (tolerance) and exact for int / bool.
 *  \tparam T Value type.
 *  \param[in] a First value.
 *  \param[in] b Second value.
 *  \return True if the values differ (by more than FLOAT_TOLERANCE for floating-point types).
 */
template <class T>
bool differs(const T& a, const T& b) {
  if constexpr (std::is_floating_point_v<T>) {
    return std::fabs(a - b) > FLOAT_TOLERANCE;
  } else {
    return a != b;
  }
}

/**
 *  \brief Gain echoed in a ping, brought back to the 0-100 scale of the requests (SON-16).
 *
 *  At 3 MHz (master mode 2) the sonar works between 40 and 100 % and echoes the gain it applies,
 *  40 + 0.6 * requested (50 requested -> 70 echoed). SonarDriver::handle_message rescales its
 *  feedback the same way, so the node compares and shows the gain on one scale in both modes.
 *  The published and recorded messages keep the sonar's own value.
 *
 *  \param[in] echoed_gain \c gainPercent of the ping's fire message [%].
 *  \param[in] master_mode Frequency mode of that ping (1 = 1.2 MHz, 2 = 3 MHz).
 *  \return Gain on the request scale [%]; \p echoed_gain unchanged at 1.2 MHz.
 */
inline double requestScaleGain(double echoed_gain, int master_mode) {
  return master_mode == 2 ? (echoed_gain - 40.0) * 100.0 / 60.0 : echoed_gain;
}

}  // namespace detail

/**
 *  \class OculusSonarNode
 *  \brief ROS 2 wrapper around the oculus_driver SonarDriver (M3000d).
 *
 *  <b>Threads</b>
 *  - ROS executor thread (single-threaded spin): constructor, parameter callbacks
 *    (setConfigCallback) and the sync timer (syncRosParameters).
 *  - Driver io thread: status / ping / dummy callbacks (publishStatus, publishPing, handleDummy).
 *
 *  The io thread NEVER touches ROS parameters. It only updates atomics and
 *  currentSonarParameters_ (under state_mutex_). All ROS parameter writes coming from the sonar
 *  happen on the executor thread through the sync timer. This avoids both data races and a
 *  possible deadlock (the executor blocks in request_ping_config() waiting for the io thread, so
 *  the io thread must never wait for something the executor holds).
 *
 *  <b>State</b> (three views of the configuration, kept consistent on purpose)
 *  - currentConfig_: last PingConfig confirmed by the sonar. Base of every new request.
 *  - currentSonarParameters_: what the sonar really uses (feedback + pings). Guarded by
 *    state_mutex_.
 *  - currentRosParameters_: last values accepted by / written to the ROS parameter server. Only
 *    touched on the executor thread (no lock needed).
 *
 *  <b>Data flow</b>
 *  - ROS -> sonar: setConfigCallback validates ONE parameter, sendParamToSonar sends
 *    currentConfig_ + that change (forced flags via setMinimalFlags), compares the sonar feedback
 *    with the request and rejects the parameter if it was not honoured.
 *  - Sonar -> ROS: pings refresh currentSonarParameters_; syncRosParameters (10 Hz timer)
 *    overwrites any ROS parameter that differs (the sonar is the source of truth).
 *  - Run / standby: "run" = user intent (is_running_). Standby is forced by overheating or
 *    ping_rate == standby; handleDummy resumes the sonar when there are subscribers.
 *
 *  <b>Read-only parameters</b>: \c frame_id, \c temperature_warn, \c temperature_stop,
 *  \c stamp_source (\c host_receive or \c sonar_clock, see oculus::PingStamper),
 *  \c stamp_window, \c time_offset_s. The dynamic parameters are listed in namespace params,
 *  plus \c run.
 */

class OculusSonarNode : public rclcpp::Node {
public:
  /**
   *  \brief Declare the parameters, connect to the sonar (blocking until connected or Ctrl-C),
   *         send the initial configuration and register the callbacks.
   *
   *  The dynamic parameters from the YAML are replayed through setConfigCallback in the order of
   *  dynamic_parameters_names_, so the sonar starts with the requested settings.
   *
   *  \throws std::invalid_argument on an invalid \c stamp_source or \c stamp_window.
   *  \throws std::runtime_error if the connection fails.
   */
  OculusSonarNode();
  /** \brief Stop the driver io service. */
  ~OculusSonarNode();

protected:
  /// Parameters replayed through setConfigCallback at startup, in this order.
  /// gain_assist comes first so that frequency_mode is not blocked by the gain-assist guard.
  const std::vector<std::string> dynamic_parameters_names_{params::GAIN_ASSIT.name, params::FREQUENCY_MODE.name,
      params::PING_RATE.name, params::NETWORK_SPEED.name, params::NBEAMS.name,
      params::BIT_DEPTH.name, params::RANGE.name,
      params::GAMMA_CORRECTION.name,
      params::GAIN_PERCENT.name, params::SOUND_SPEED.name, params::USE_SALINITY.name, params::SALINITY.name,
      params::SWITCH_SCIENTIFIC_DATA_MODE.name, params::SET_GAIN_BOOST.name, params::SET_TRANSMIT_BOOST.name, "run"};

  SonarParameters currentSonarParameters_{};        ///< What the sonar really uses; guarded by state_mutex_.
  SonarParameters currentRosParameters_{};          ///< What the ROS parameter server holds; executor thread only.
  bool old_driver_lib_warned_{false};               ///< Old-library warning already logged; executor thread only (see sendParamToSonar).
  oculus::SonarDriver::PingConfig currentConfig_;   ///< Last configuration confirmed by the sonar; executor thread only.

  std::atomic<bool> is_running_;  ///< User intent. Mirrors the ROS parameter "run" (see syncRosParameters)
  std::atomic<bool> is_overheating_{false};  ///< Temperature above temperature_stop (see checkOverheating).

  /// Protects currentSonarParameters_ ONLY. Always held briefly, never across a call to the sonar.
  mutable std::mutex state_mutex_;

  /// Steady-clock time (ns) of the last config answer from the sonar. Used to ignore pings
  /// that were already in flight with the old settings (see publishPing).
  std::atomic<std::int64_t> last_config_answer_ns_{0};

  /// True while sendParamToSonar waits for the sonar and stores its answer: pings with the new
  /// settings already arrive then, before currentSonarParameters_ holds them, so publishPing does
  /// not compare their sample size with \c bit_depth.
  std::atomic<bool> config_request_pending_{false};

  /**
   *  \brief Number of subscribers of the \c ping topic.
   *  \return The subscription count (used to leave standby only when somebody listens).
   */
  int get_subscription_count() const;

private:
  std::shared_ptr<oculus::SonarDriver> sonar_driver_;  ///< Driver of the sonar (TCP connection, messages).
  oculus::AsyncService io_service_;                    ///< Boost.Asio io thread running the driver.
  // rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_publisher_;
  const std::string frame_id_;                         ///< Frame id of the published messages.
  const double temperature_warn_limit_;                ///< Warning above this temperature [deg C].
  const double temperature_stop_limit_;                ///< Standby above this temperature [deg C].
  // Ping header.stamp (read-only parameters stamp_source, stamp_window, time_offset_s). io thread only.
  bool stamp_from_sonar_clock_{false};  ///< True with <tt>stamp_source: sonar_clock</tt>; io thread only.
  double time_offset_s_{0.0};           ///< Added to every ping stamp [s]; io thread only.
  oculus::PingStamper ping_stamper_;    ///< Maps the sonar clock to host time; io thread only.
  rclcpp::Publisher<oculus_interfaces::msg::OculusStatus>::SharedPtr status_publisher_{nullptr};       ///< \c status topic.
  rclcpp::Publisher<oculus_interfaces::msg::Ping>::SharedPtr ping_publisher_{nullptr};                 ///< \c ping topic.
  rclcpp::Publisher<oculus_interfaces::msg::OculusPing2>::SharedPtr oculus_ping_publisher_{nullptr};   ///< \c oculus_ping topic.
  rclcpp::Publisher<sensor_msgs::msg::Temperature>::SharedPtr temperature_publisher_{nullptr};        ///< \c temperature topic.
  rclcpp::Publisher<sensor_msgs::msg::FluidPressure>::SharedPtr pressure_publisher_{nullptr};         ///< \c pressure topic.

  rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr param_cb_{nullptr};  ///< Handle of setConfigCallback.
  rclcpp::TimerBase::SharedPtr sync_timer_{nullptr};  ///< 10 Hz timer of syncRosParameters.

  /// When true, setConfigCallback accepts everything without touching the sonar.
  /// Set (on the calling thread only) while the node itself writes a parameter to mirror the sonar state.
  static thread_local bool syncing_from_driver_;

  // ROS - sonar synchronization
  /**
   *  \brief Sonar -> ROS for one parameter: if the value reported by the sonar differs from what
   *         the ROS parameter server holds, overwrite the ROS parameter (executor thread only).
   *  \tparam T Parameter type (int, bool or double).
   *  \param[in,out] ros_mirror Value held for the ROS parameter; set to sonar_value on a change.
   *  \param[in] sonar_value Value the sonar uses.
   *  \param[in] param_name ROS parameter name.
   */
  template <class T>
  void updateRosConfigForParam(T& ros_mirror, const T& sonar_value, const std::string& param_name);
  /**
   *  \brief Timer callback (executor thread, 10 Hz): make the ROS parameters follow the real sonar
   *         state, and mirror \c run when the io thread switched is_running_ off (overheating,
   *         standby ping rate). sound_speed is not mirrored while use_salinity is set.
   */
  void syncRosParameters();
  /**
   *  \brief Write a ROS parameter on behalf of the node itself, without the sonar validation.
   *
   *  setConfigCallback returns immediately while syncing_from_driver_ is set. The flag is
   *  thread_local: user requests handled on other threads are not affected.
   *
   *  \param[in] param Parameter to write.
   *  \return True if the parameter server accepted the value.
   */
  bool setParameterBypassingValidation(const rclcpp::Parameter& param);

  /**
   *  \brief Compare what was requested (old_val) with what the sonar answered (new_val).
   *
   *  - If the mismatching field IS the parameter being set: reject the set.
   *  - Otherwise the sonar changed something else as a side effect: only warn.
   *
   *  \tparam T Parameter type (int, bool or double).
   *  \param[in,out] result Verdict of the set request; must reach setConfigCallback.
   *  \param[in] param Parameter being set.
   *  \param[in] old_val Requested value of the compared field.
   *  \param[in] new_val Value of that field in the sonar answer.
   *  \param[in] param_name ROS name of the compared field.
   */
  template <class T>
  void handleFeedbackForParam(rcl_interfaces::msg::SetParametersResult& result,
      const rclcpp::Parameter& param,
      const T& old_val,
      const T& new_val,
      const std::string& param_name) const;

  /**
   *  \brief Copy of currentSonarParameters_ taken under state_mutex_.
   *  \return The snapshot.
   */
  SonarParameters sonarParametersSnapshot() const;
  /**
   *  \brief Copy values from a list of ROS parameters into a SonarParameters struct.
   *  \param[in,out] parameters Struct to update (unknown names are ignored).
   *  \param[in] new_parameters ROS parameters.
   */
  void updateLocalParameters(SonarParameters& parameters, const std::vector<rclcpp::Parameter>& new_parameters);
  /**
   *  \brief Copy the values of a sonar configuration (feedback) into a SonarParameters struct.
   *  \param[in,out] parameters Struct to update.
   *  \param[in] feedback Configuration reported by the sonar.
   */
  void updateLocalParameters(SonarParameters& parameters, oculus::SonarDriver::PingConfig feedback);
  /**
   *  \brief Apply ONE parameter change to the sonar.
   *
   *  Builds newConfig = last confirmed config + the change (network_speed and bit_depth always
   *  taken from the parameters), sends it, then compares the sonar's answer with the request.
   *  Anything not honoured marks \p result as failed.
   *
   *  \param[in] param Parameter to apply.
   *  \param[in,out] result Verdict of the set request (by reference: it must reach
   *                  setConfigCallback).
   */
  void sendParamToSonar(const rclcpp::Parameter& param, rcl_interfaces::msg::SetParametersResult& result);
  /**
   *  \brief Parameter validation callback (executor thread). Parameters must be set one at a time.
   *  \param[in] parameters Parameters of the set request.
   *  \return successful = false to make ROS refuse the change and keep the old value, with the
   *          reason.
   */
  rcl_interfaces::msg::SetParametersResult setConfigCallback(const std::vector<rclcpp::Parameter>& parameters);

  // run/standby
  /** \brief Wake the sonar up. \c is_running_ is already true when this is called (user intent). */
  void enableRunMode();
  /**
   *  \brief Put the sonar in standby and record that it is no longer running.
   *
   *  The ROS parameter \c run is updated later by syncRosParameters (executor thread).
   */
  void disableRunMode();
  /**
   *  \brief Update is_overheating_ from a temperature reading.
   *  \param[in] new_temperature Sonar temperature [deg C].
   */
  void checkOverheating(const double& new_temperature);

  // flags
  /**
   *  \brief Force the flag bits this driver relies on (range in metres, gains, simple ping; gain
   *         assist off at high frequency; bit 7 off).
   *
   *  The sample size (bit 1) is not forced: sendParamToSonar sets it from \c bit_depth.
   *
   *  \param[in,out] flags Flags byte of the configuration being sent.
   *  \param[in] master_mode Frequency mode of the configuration being sent (not the previous
   *             one), so that a frequency change is handled correctly.
   */
  void setMinimalFlags(uint8_t& flags, int master_mode) const;
  /**
   *  \brief Log an error for each required flag bit (range in meters, send gains, simple ping)
   *         missing from a configuration.
   *  \param[in] flags Flags byte to check.
   */
  void checkMinimalFlags(const uint8_t& flags) const;

  // driver callbacks (io thread)
  /**
   *  \brief Driver callback (io thread): publish a status message; while not running also check
   *         the temperature and publish temperature and pressure.
   *  \param[in] status Status message from the sonar.
   */
  void publishStatus(const OculusStatusMsg& status);
  /**
   *  \brief Driver callback (io thread): decide on standby, refresh the sonar state, stamp and
   *         publish the ping (\c ping, \c oculus_ping, \c temperature, \c pressure).
   *
   *  Warns (throttled) when the ping's sample size differs from the confirmed \c bit_depth.
   *  \param[in] pingMetadata Ping message from the driver; its timestamp is the host time when
   *             the message header arrived.
   */
  void publishPing(const oculus::PingMessage::ConstPtr& pingMetadata);
  /**
   *  \brief Driver callback (io thread) for dummy messages, which the sonar sends while in
   *         standby: wake it up when the user wants it running, somebody listens and nothing
   *         prevents it.
   */
  void handleDummy();
};

// Sonar -> ROS for one parameter (documented in the class).
template <class T>
void OculusSonarNode::updateRosConfigForParam(T& ros_mirror, const T& sonar_value, const std::string& param_name) {
  if (!detail::differs(ros_mirror, sonar_value)) {
    return;
  }
  RCLCPP_WARN_STREAM(this->get_logger(),
      "The parameter " << param_name << " has changed by itself from " << ros_mirror << " to " << sonar_value);
  ros_mirror = sonar_value;
  this->setParameterBypassingValidation(rclcpp::Parameter(param_name, sonar_value));
}

// Requested vs answered value of one field (documented in the class). `result` is a reference:
// the verdict must reach setConfigCallback.
template <class T>
void OculusSonarNode::handleFeedbackForParam(rcl_interfaces::msg::SetParametersResult& result,
    const rclcpp::Parameter& param,
    const T& old_val,
    const T& new_val,
    const std::string& param_name) const {
  if (detail::differs(old_val, new_val)) {
    if (param.get_name() == param_name) {
      result.successful = false;
      RCLCPP_WARN_STREAM(this->get_logger(),
          "Could not update " << param_name << " (asked " << old_val << ", sonar answered " << new_val << ")");
      result.reason.append("Could not update " + param_name + ".\n");
    } else {
      RCLCPP_WARN_STREAM(this->get_logger(),
          param_name << " changed from " << old_val << " to " << new_val << " when updating the parameter " << param.get_name());
      result.reason.append(param_name + " changed.\n");
    }
  }
}

#endif  // OCULUS_ROS2__OCULUS_SONAR_NODE_HPP_
