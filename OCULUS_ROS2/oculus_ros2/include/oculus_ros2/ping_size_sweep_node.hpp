/**
 *  \file ping_size_sweep_node.hpp
 *  \brief ROS 2 node \c ping_size_sweep: measures how the sonar ping size and ping rate depend on
 *         the frequency mode, the number of beams, the bits per sample, the range and the network
 *         speed cap.
 *
 *  Run it while \c oculus_sonar_node is connected to the sonar. For every configuration of the
 *  sweep it sets the parameters of the sonar node (one at a time, as that node requires), waits
 *  until the sonar has confirmed them, listens to \c /sonar/ping and \c /sonar/oculus_ping for
 *  \c duration_s seconds and writes one CSV row of statistics. The CSV is read by
 *  \c plot_ping_size_sweep.py. At the end, or on the first Ctrl-C, it restores the sonar
 *  parameters it changed; a second Ctrl-C exits at once.
 *
 *  The sizes are read from the pings themselves (what the sonar really sent), not from the
 *  requested configuration: the sonar firmware chooses the number of range lines and the range
 *  resolution. The full pings also give sample statistics (zero and saturated shares, distinct
 *  levels, median), which show how the sonar fills 8 or 16 bits.
 *
 *  \author Alessandro Puglisi (2026)
 *
 *  \copyright MIT License. This file is part of the Barreleye payload project
 *             (pi5-barreleye-payload) and is released under the MIT License. See the LICENSE
 *             file for details.
 */

#ifndef OCULUS_ROS2__PING_SIZE_SWEEP_NODE_HPP_
#define OCULUS_ROS2__PING_SIZE_SWEEP_NODE_HPP_

#include <rclcpp/rclcpp.hpp>
#include <rclcpp/serialization.hpp>
#include <oculus_interfaces/msg/ping.hpp>
#include <oculus_interfaces/msg/oculus_ping2.hpp>

#include <atomic>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace oculus_sweep {

/** \brief One sonar configuration of the sweep. */
struct SweepConfig {
  int repetition{0};      ///< Repetition index of the whole sweep (0-based).
  int network_speed{-1};  ///< Requested \c network_speed [Mbit/s]; -1 = left as it was.
  int frequency_mode{1};  ///< Requested \c frequency_mode (1 = 1.2 MHz, 2 = 3.0 MHz).
  int nbeams{1};          ///< Requested \c nbeams (0 = 256 beams, 1 = 512 beams).
  int bit_depth{16};      ///< Requested \c bit_depth (8 or 16 bits per sample).
  double range_m{5.0};    ///< Requested \c range [m].
};

/**
 *  \brief One ping as seen on \c /sonar/oculus_ping (metadata, a few hundred bytes) or on
 *         \c /sonar/ping (metadata and data).
 *
 *  Both topics give the geometry and the sizes; only \c /sonar/ping gives the ROS message size,
 *  only \c /sonar/oculus_ping gives the sonar clock and the echoed flags.
 */
struct PingSample {
  double rx_s{0.0};             ///< Host time when this node received it [s, system clock].
  double stamp_s{0.0};          ///< header.stamp [s] (host time of the ping header arrival).
  uint32_t ping_id{0};          ///< Sonar ping counter.
  uint8_t master_mode{0};       ///< Frequency mode reported by the ping (0: unknown).
  uint16_t n_ranges{0};         ///< Range lines in the image.
  uint16_t n_beams{0};          ///< Beams in the image.
  uint8_t sample_size{0};       ///< Bytes per sample (1 = 8-bit, 2 = 16-bit).
  uint32_t step{0};             ///< Bytes per range line (gain included).
  bool has_gains{false};        ///< Each range line starts with a 4-byte gain.
  double range_m{0.0};          ///< Range reported by the ping [m].
  double range_resolution{0.0}; ///< Range of one line [m].
  double frequency_hz{0.0};     ///< Acoustic frequency [Hz].
  uint32_t msg_bytes{0};        ///< Whole Oculus network message (header to last line) [bytes].
  uint32_t ros_bytes{0};        ///< Serialized (CDR) size of the /sonar/ping message (0: unknown).
  double ping_start_time{-1.0}; ///< Ping start time [s since sonar power-up] (-1: unknown).
  uint8_t flags{0};             ///< Fire message flags echoed by the sonar (oculus_ping only).
  uint8_t network_speed{0};     ///< networkSpeed echoed by the sonar (unreliable: often 0).
  bool has_flags{false};        ///< \c flags and \c network_speed are known.
};

/**
 *  \brief Histograms of the image samples of the full pings of one window, one per sample size
 *         (index = sample value), gain bytes excluded.
 */
struct SampleHistograms {
  std::vector<uint64_t> h8 = std::vector<uint64_t>(256, 0);     ///< 8-bit samples.
  std::vector<uint64_t> h16 = std::vector<uint64_t>(65536, 0);  ///< 16-bit samples.
};

/**
 *  \class PingSizeSweep
 *  \brief Steps the sonar through a list of configurations and records ping size and rate.
 *
 *  <b>Threads</b>
 *  - executor thread (main): subscription callbacks and parameter client responses;
 *  - worker thread (run()): the sweep itself. It blocks on futures and sleeps, which is only
 *    possible because the executor runs in another thread.
 *
 *  <b>Parameters</b> (all read once at startup)
 *  - \c sonar_node (\c /sonar/oculus_sonar), \c ping_topic (\c /sonar/ping),
 *    \c oculus_ping_topic (\c /sonar/oculus_ping);
 *  - \c frequency_modes ([1, 2]), \c nbeams ([0, 1]), \c bit_depths ([16]),
 *    \c ranges_low_m ([1 ... 10]),
 *    \c ranges_high_m ([1 ... 5]), \c max_range_high_m (5.0: the 3 MHz mode limit of the M3000d),
 *    \c max_range_low_m (30.0), \c network_speeds ([-1] = keep the current value),
 *    \c ping_rate (0 = 10 Hz maximum), \c repetitions (1);
 *  - \c duration_s (20.0) listening time per configuration, \c settle_s (2.0) wait after the
 *    sonar confirmed a change, \c param_timeout_s (15.0), \c first_ping_timeout_s (20.0);
 *  - \c output_csv (empty: <tt>sonar_ping_sweep_\<date\>_\<time\>.csv</tt> in the current
 *    directory), \c restore (true).
 *
 *  The statistics come from \c /sonar/oculus_ping (small, rarely lost), and from \c /sonar/ping
 *  when the former is missing. \c /sonar/ping adds the ROS message size and the rate at which the
 *  full pings reach this node.
 *
 *  \note The sonar node pings only while \c /sonar/ping has a subscriber: this node subscribes to
 *        it, so the sweep also works without the viewer.
 *  \note The node subscribes to the full \c /sonar/ping messages (0.1 to 1 MB each). Run it on the
 *        Pi, not on the laptop, or the Zenoh link to the laptop carries every ping.
 */
class PingSizeSweep : public rclcpp::Node {
 public:
  /** \brief Read the parameters, build the sweep plan, open the CSV and subscribe. */
  PingSizeSweep();

  /**
   *  \brief Run the whole sweep (worker thread): prepare the sonar, measure every configuration,
   *         restore the parameters.
   *  \return 0 when every configuration was measured, 1 on a fatal error, 2 when interrupted.
   */
  int run();

  /** \brief Ask run() to stop after the current step (signal handler, async-signal-safe). */
  static void requestStop() { stop_requested_.store(true); }
  /** \brief Whether a stop was requested. \return True after requestStop() or rclcpp shutdown. */
  static bool stopRequested() { return stop_requested_.load() || !rclcpp::ok(); }

 private:
  /**
   *  \brief Configurations in measuring order (repetition, network speed, bit depth, mode, beams,
   *         range).
   */
  void buildPlan();
  /** \brief Write the CSV header line. */
  void writeCsvHeader();

  /**
   *  \brief Keep one \c /sonar/ping message (executor thread) and add its samples to the window
   *         histograms.
   *  \param[in] serialized The message as received, to measure its exact size.
   */
  void onPing(std::shared_ptr<const rclcpp::SerializedMessage> serialized);
  /**
   *  \brief Keep one \c /sonar/oculus_ping message (executor thread).
   *  \param[in] msg Ping metadata.
   */
  void onOculusPing(const oculus_interfaces::msg::OculusPing2 & msg);

  /**
   *  \brief Read parameters of the sonar node.
   *  \param[in] names Parameter names.
   *  \param[out] out The values, in the order of \p names.
   *  \return False on timeout or error (logged).
   */
  bool getSonarParameters(const std::vector<std::string> & names,
                          std::vector<rclcpp::Parameter> & out);
  /**
   *  \brief Set ONE parameter of the sonar node and wait for its answer. The sonar node only
   *         accepts the change once the sonar confirmed it (up to ~10 s).
   *  \param[in] param Parameter to set.
   *  \param[out] reason Rejection reason when the call fails.
   *  \return True when the sonar node accepted the change.
   */
  bool setSonarParameter(const rclcpp::Parameter & param, std::string & reason);
  /**
   *  \brief Move the sonar to a configuration, changing only what differs from the current one,
   *         in an order that never asks for an invalid range (3 MHz: range first, then the mode;
   *         1.2 MHz: mode first, then the range), then \c nbeams and \c bit_depth.
   *  \param[in] cfg Target configuration (\c network_speed -1: left unchanged).
   *  \param[out] reason Rejection reason on failure.
   *  \param[in] check_stop Give up between two changes when a stop was requested (false while
   *             restoring the original parameters).
   *  \return True when every needed change was accepted.
   */
  bool applyConfig(const SweepConfig & cfg, std::string & reason, bool check_stop = true);
  /**
   *  \brief Wait until a ping (on either topic) arrives after now, or a timeout.
   *  \param[in] timeout_s Timeout [s].
   *  \return True if a ping arrived.
   */
  bool waitForPing(double timeout_s);
  /**
   *  \brief Sleep in small steps, returning early on a stop request.
   *  \param[in] seconds Duration [s].
   *  \return False if interrupted.
   */
  bool sleepFor(double seconds) const;
  /**
   *  \brief Record one configuration and append its CSV row.
   *  \param[in] index Position in the plan (0-based).
   *  \param[in] cfg Configuration (already applied).
   *  \param[in] status \c ok, or the failure status written instead of measurements.
   *  \param[in] note Free text for the \c note column.
   */
  void measureAndWrite(std::size_t index, const SweepConfig & cfg, const std::string & status,
                       const std::string & note);
  /** \brief Restore the sonar parameters read at the start (those the sweep may change). */
  void restoreParameters();

  // Parameters
  std::string sonar_node_;              ///< Name of the sonar node.
  std::vector<int64_t> frequency_modes_;  ///< Frequency modes to test.
  std::vector<int64_t> nbeams_;         ///< nbeams values to test (0 = 256, 1 = 512).
  std::vector<int64_t> bit_depths_;     ///< bit_depth values to test (8, 16).
  std::vector<double> ranges_low_m_;    ///< Ranges for the 1.2 MHz mode [m].
  std::vector<double> ranges_high_m_;   ///< Ranges for the 3 MHz mode [m].
  double max_range_low_m_{30.0};        ///< Largest range accepted in the 1.2 MHz mode [m].
  double max_range_high_m_{5.0};        ///< Largest range accepted in the 3 MHz mode [m].
  std::vector<int64_t> network_speeds_;  ///< network_speed values (-1 = keep the current one).
  int ping_rate_{0};                    ///< ping_rate for every test (0 = 10 Hz maximum).
  int repetitions_{1};                  ///< Number of passes over the whole plan.
  double duration_s_{20.0};             ///< Listening time per configuration [s].
  double settle_s_{2.0};                ///< Wait after a confirmed change [s].
  double param_timeout_s_{15.0};        ///< Timeout of one parameter call [s].
  double first_ping_timeout_s_{20.0};   ///< Timeout for the first ping at startup [s].
  bool restore_{true};                  ///< Restore the sonar parameters at the end.
  std::string csv_path_;                ///< Output CSV path.

  std::vector<SweepConfig> plan_;       ///< Configurations in measuring order.
  std::ofstream csv_;                   ///< Output CSV (one flushed row per configuration).
  std::string sweep_start_utc_;         ///< Sweep start time, ISO 8601 UTC (CSV column).

  SweepConfig original_;                ///< Configuration before the sweep (restored at the end).
  int original_ping_rate_{0};           ///< ping_rate before the sweep.
  bool original_gain_assist_{false};    ///< gain_assist before the sweep.
  bool original_run_{true};             ///< run before the sweep.
  bool have_original_{false};           ///< The original parameters were read.
  SweepConfig current_;                 ///< Configuration the sonar is known to be in.
  int current_ping_rate_{-1};           ///< ping_rate the sonar node is known to have.
  bool current_gain_assist_{false};     ///< gain_assist the sonar node is known to have.
  bool current_run_{true};              ///< run the sonar node is known to have.

  rclcpp::AsyncParametersClient::SharedPtr param_client_;  ///< Client of the sonar node parameters.
  rclcpp::SubscriptionBase::SharedPtr ping_sub_;           ///< /sonar/ping (serialized).
  /// Subscription to /sonar/oculus_ping.
  rclcpp::Subscription<oculus_interfaces::msg::OculusPing2>::SharedPtr meta_sub_;
  /// Deserializes the /sonar/ping messages.
  rclcpp::Serialization<oculus_interfaces::msg::Ping> ping_serializer_;

  mutable std::mutex mutex_;            ///< Protects the fields below (executor vs worker thread).
  bool recording_{false};               ///< Callbacks store samples while true.
  std::vector<PingSample> pings_;       ///< /sonar/ping samples of the current window.
  std::vector<PingSample> metas_;       ///< /sonar/oculus_ping samples of the current window.
  SampleHistograms histograms_;         ///< Sample histograms of the current window.
  uint64_t messages_received_{0};       ///< Messages on either topic since the start (waitForPing).

  static std::atomic<bool> stop_requested_;  ///< Set by requestStop().
};

}  // namespace oculus_sweep

#endif  // OCULUS_ROS2__PING_SIZE_SWEEP_NODE_HPP_
