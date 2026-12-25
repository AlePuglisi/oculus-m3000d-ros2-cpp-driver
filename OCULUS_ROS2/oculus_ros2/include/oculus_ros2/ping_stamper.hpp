/**
 *  \file ping_stamper.hpp
 *  \brief oculus::PingStamper: maps the sonar clock to host time for the ping stamps (SON-02).
 *
 *  Used by OculusSonarNode with <tt>stamp_source: sonar_clock</tt>.
 *
 *  \author Alessandro Puglisi (2026)
 *
 *  \copyright MIT License
 *  This file is part of the Barreleye payload project (pi5-barreleye-payload) and is released
 *  under the MIT License. See the LICENSE file for details.
 */

#ifndef OCULUS_ROS2__PING_STAMPER_HPP_
#define OCULUS_ROS2__PING_STAMPER_HPP_

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>

namespace oculus {

/**
 *  \class PingStamper
 *  \brief Maps the sonar clock (ping start, seconds since sonar power-up) to host time (SON-02).
 *
 *  For every ping: offset = host_receive_time - sonar_ping_start. The offset is the true clock
 *  offset plus a variable delay (beamforming, queueing, network). Its minimum over a sliding
 *  window of pings is the least-delayed ping, so
 *  \code
 *  stamp = sonar_ping_start + min(offset)
 *  \endcode
 *  removes the jitter of the host arrival time while staying causal (stamp <= host arrival).
 *  The constant part of the delay remains: compensate it with time_offset_s if it is measured.
 *
 *  The window restarts when the sonar clock goes backwards (sonar reboot) or the offset jumps by
 *  more than kJumpS (host clock step by chrony, sonar power cycle). The sliding minimum is a
 *  monotonic deque: O(1) amortised per ping. Not thread-safe (used from the driver io thread only).
 */
class PingStamper {
 public:
  /// Offset jump [s] that restarts the window.
  static constexpr double kJumpS = 1.0;

  /**
   *  \brief Create a stamper.
   *  \param[in] window Number of pings in the sliding minimum (0 is treated as 1).
   */
  explicit PingStamper(std::size_t window = 100) : window_(window > 0 ? window : 1) {}

  /**
   *  \brief Stamp one ping.
   *  \param[in] host_s Host receive time [s].
   *  \param[in] sonar_s Ping start time [s, sonar clock], < 0 if unknown.
   *  \return The stamp in host time [s]. Falls back to host_s when the sonar time is unknown.
   */
  double stamp(double host_s, double sonar_s) {
    if (!(sonar_s >= 0.0) || !std::isfinite(host_s)) {
      return host_s;
    }
    const double offset = host_s - sonar_s;
    if (!mins_.empty() &&
        (sonar_s <= last_sonar_s_ || std::fabs(offset - mins_.front().second) > kJumpS)) {
      mins_.clear();
      ++resets_;
    }
    last_sonar_s_ = sonar_s;

    // Monotonic deque: front = minimum of the last window_ offsets.
    while (!mins_.empty() && mins_.back().second >= offset) {
      mins_.pop_back();
    }
    mins_.emplace_back(count_, offset);
    while (mins_.front().first + window_ <= count_) {
      mins_.pop_front();
    }
    ++count_;
    return sonar_s + mins_.front().second;
  }

  /**
   *  \brief Current minimum offset of the window.
   *  \return host - sonar offset [s], NaN before the first ping.
   */
  double min_offset() const { return mins_.empty() ? std::nan("") : mins_.front().second; }
  /**
   *  \brief Number of window restarts (sonar clock backwards or offset jump).
   *  \return The restart count since construction.
   */
  uint64_t resets() const { return resets_; }

 private:
  std::size_t window_;                            ///< Number of pings in the sliding minimum.
  std::deque<std::pair<uint64_t, double>> mins_;  ///< Monotonic deque of (ping index, offset [s]); front = minimum.
  uint64_t count_{0};                             ///< Index of the next ping (never reset; expires old deque entries).
  uint64_t resets_{0};                            ///< Window restarts.
  double last_sonar_s_{-1.0};                     ///< Sonar time of the previous ping [s] (-1 = none).
};

}  // namespace oculus

#endif  // OCULUS_ROS2__PING_STAMPER_HPP_
