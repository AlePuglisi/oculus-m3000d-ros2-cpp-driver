/**
 *  \file ping_size_sweep_node.cpp
 *  \brief Implementation of PingSizeSweep and the entry point of \c ping_size_sweep.
 *
 *  Usage (on the Pi, with the payload or the sonar node running):
 *  \code
 *  ros2 run oculus_ros2 ping_size_sweep
 *  ros2 run oculus_ros2 ping_size_sweep --ros-args -p network_speeds:="[10, 255]" \
 *      -p output_csv:=$HOME/sonar_sweep.csv
 *  ros2 run oculus_ros2 ping_size_sweep --ros-args -p bit_depths:="[8, 16]"
 *  \endcode
 *
 *  \author Alessandro Puglisi (2026)
 *
 *  \copyright MIT License. This file is part of the Barreleye payload project
 *             (pi5-barreleye-payload) and is released under the MIT License. See the LICENSE
 *             file for details.
 */

#include "oculus_ros2/ping_size_sweep_node.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <future>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <thread>

namespace oculus_sweep {

std::atomic<bool> PingSizeSweep::stop_requested_{false};

namespace {

/// Missing value (written as an empty CSV cell).
constexpr double NaN = std::numeric_limits<double>::quiet_NaN();

/**
 *  \brief Host time on the clock of the ping header stamps (system clock, see oculus::Message).
 *  \return Seconds since the epoch.
 */
double nowSystemSeconds() {
  return std::chrono::duration<double>(
      std::chrono::system_clock::now().time_since_epoch()).count();
}

/**
 *  \brief Current date and time as text (CSV name: local; CSV column: UTC, ISO 8601).
 *  \param[in] format strftime format.
 *  \param[in] utc UTC instead of local time.
 *  \return The formatted time.
 */
std::string timeString(const char * format, bool utc) {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  if (utc) {
    gmtime_r(&t, &tm);
  } else {
    localtime_r(&t, &tm);
  }
  char buf[64];
  std::strftime(buf, sizeof(buf), format, &tm);
  return buf;
}

/**
 *  \brief Linearly interpolated percentile.
 *  \param[in] v Values, unsorted (copied).
 *  \param[in] q Quantile in [0, 1].
 *  \return The percentile, NaN when \p v is empty.
 */
double percentile(std::vector<double> v, double q) {
  if (v.empty()) {
    return NaN;
  }
  std::sort(v.begin(), v.end());
  const double pos = q * static_cast<double>(v.size() - 1);
  const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
  const std::size_t hi = std::min(lo + 1, v.size() - 1);
  return v[lo] + (pos - static_cast<double>(lo)) * (v[hi] - v[lo]);
}

/**
 *  \brief Arithmetic mean.
 *  \param[in] v Values.
 *  \return The mean, NaN when \p v is empty.
 */
double mean(const std::vector<double> & v) {
  if (v.empty()) {
    return NaN;
  }
  double s = 0.0;
  for (double x : v) {
    s += x;
  }
  return s / static_cast<double>(v.size());
}

/**
 *  \brief Sample standard deviation.
 *  \param[in] v Values.
 *  \return The standard deviation (0 for one value, NaN when empty).
 */
double stddev(const std::vector<double> & v) {
  if (v.size() < 2) {
    return v.empty() ? NaN : 0.0;
  }
  const double m = mean(v);
  double s = 0.0;
  for (double x : v) {
    s += (x - m) * (x - m);
  }
  return std::sqrt(s / static_cast<double>(v.size() - 1));
}

/**
 *  \brief Most frequent value (ties: the smallest).
 *  \tparam T Value type (ordered).
 *  \param[in] v Values.
 *  \param[in] fallback Returned when \p v is empty.
 *  \return The mode.
 */
template <class T>
T modeOf(const std::vector<T> & v, T fallback) {
  std::map<T, std::size_t> counts;
  for (const T & x : v) {
    ++counts[x];
  }
  T best = fallback;
  std::size_t best_n = 0;
  for (const auto & [value, n] : counts) {
    if (n > best_n) {
      best = value;
      best_n = n;
    }
  }
  return best;
}

/**
 *  \brief Number as a CSV cell.
 *  \param[in] x Value.
 *  \param[in] precision Digits after the decimal point.
 *  \return Fixed-point text, empty for NaN or infinity.
 */
std::string num(double x, int precision) {
  if (!std::isfinite(x)) {
    return "";
  }
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(precision) << x;
  return oss.str();
}

/**
 *  \brief Free text as a CSV cell (RFC 4180: quoted, inner quotes doubled).
 *  \note Not named \c quoted: argument-dependent lookup would pick std::quoted, which escapes
 *        with backslashes.
 *  \param[in] s Text.
 *  \return The quoted cell.
 */
std::string csvText(const std::string & s) {
  std::string out = "\"";
  for (char c : s) {
    out += (c == '"') ? std::string("\"\"") : std::string(1, c);
  }
  return out + "\"";
}

/**
 *  \brief Name of a frequency mode.
 *  \param[in] mode 1 or 2.
 *  \return "1.2 MHz", "3.0 MHz" or "? MHz".
 */
const char * frequencyLabel(int mode) {
  return mode == 1 ? "1.2 MHz" : (mode == 2 ? "3.0 MHz" : "? MHz");
}

/**
 *  \brief Nominal maximum of an Oculus PingRateType value.
 *  \param[in] ping_rate PingRateType value (0 to 4).
 *  \return The rate [Hz], NaN for standby or unknown values.
 */
double nominalPingRateHz(int ping_rate) {
  switch (ping_rate) {
    case 0: return 10.0;
    case 1: return 15.0;
    case 2: return 40.0;
    case 3: return 5.0;
    case 4: return 2.0;
    default: return NaN;
  }
}

/** \brief Statistics of a window of image samples (see histogramStats()). */
struct SampleStats {
  double zero_pct{NaN};    ///< Share of samples equal to 0 [%].
  double sat_pct{NaN};     ///< Share of samples at full scale (255 or 65535) [%].
  double levels{NaN};      ///< Distinct sample values seen.
  double p50_fs{NaN};      ///< Median sample / full scale [%].
  double p99_fs{NaN};      ///< 99th percentile sample / full scale [%].
};

/**
 *  \brief Statistics of a sample histogram.
 *  \param[in] h Counts per sample value (256 or 65536 bins; the last bin is full scale).
 *  \return The statistics, NaN fields when the histogram is empty.
 */
SampleStats histogramStats(const std::vector<uint64_t> & h) {
  SampleStats st;
  uint64_t total = 0;
  std::size_t levels = 0;
  for (uint64_t c : h) {
    total += c;
    levels += c > 0 ? 1 : 0;
  }
  if (total == 0 || h.size() < 2) {
    return st;
  }
  const double full_scale = static_cast<double>(h.size() - 1);
  const double n = static_cast<double>(total);
  st.zero_pct = 100.0 * static_cast<double>(h.front()) / n;
  st.sat_pct = 100.0 * static_cast<double>(h.back()) / n;
  st.levels = static_cast<double>(levels);
  // Percentiles: first value whose cumulative count reaches q of the total.
  auto quantile = [&](double q) {
    uint64_t cum = 0;
    for (std::size_t v = 0; v < h.size(); ++v) {
      cum += h[v];
      if (static_cast<double>(cum) >= q * n) {
        return static_cast<double>(v);
      }
    }
    return full_scale;
  };
  st.p50_fs = 100.0 * quantile(0.5) / full_scale;
  st.p99_fs = 100.0 * quantile(0.99) / full_scale;
  return st;
}

/**
 *  \brief Declare a list-of-numbers parameter that also accepts integers ("[1, 2]" on the command
 *         line is an integer array) and a single value.
 *  \param[in,out] node Node declaring the parameter.
 *  \param[in] name Parameter name.
 *  \param[in] default_value Default list.
 *  \param[in] description Description.
 *  \return The values as doubles.
 *  \throws std::invalid_argument for a non-numeric value.
 */
std::vector<double> declareDoubleList(rclcpp::Node & node, const std::string & name,
                                      const std::vector<double> & default_value,
                                      const std::string & description) {
  rcl_interfaces::msg::ParameterDescriptor desc;
  desc.description = description;
  desc.dynamic_typing = true;
  node.declare_parameter(name, rclcpp::ParameterValue(default_value), desc);
  const rclcpp::Parameter p = node.get_parameter(name);
  switch (p.get_type()) {
    case rclcpp::ParameterType::PARAMETER_DOUBLE_ARRAY:
      return p.as_double_array();
    case rclcpp::ParameterType::PARAMETER_INTEGER_ARRAY: {
      std::vector<double> out;
      for (int64_t v : p.as_integer_array()) {
        out.push_back(static_cast<double>(v));
      }
      return out;
    }
    case rclcpp::ParameterType::PARAMETER_DOUBLE:
      return {p.as_double()};
    case rclcpp::ParameterType::PARAMETER_INTEGER:
      return {static_cast<double>(p.as_int())};
    default:
      throw std::invalid_argument("Parameter '" + name + "' must be a list of numbers");
  }
}

/**
 *  \brief Declare a list-of-integers parameter that also accepts a single integer.
 *  \param[in,out] node Node declaring the parameter.
 *  \param[in] name Parameter name.
 *  \param[in] default_value Default list.
 *  \param[in] description Description.
 *  \return The values.
 *  \throws std::invalid_argument for a non-integer value.
 */
std::vector<int64_t> declareIntList(rclcpp::Node & node, const std::string & name,
                                    const std::vector<int64_t> & default_value,
                                    const std::string & description) {
  rcl_interfaces::msg::ParameterDescriptor desc;
  desc.description = description;
  desc.dynamic_typing = true;
  node.declare_parameter(name, rclcpp::ParameterValue(default_value), desc);
  const rclcpp::Parameter p = node.get_parameter(name);
  if (p.get_type() == rclcpp::ParameterType::PARAMETER_INTEGER_ARRAY) {
    return p.as_integer_array();
  }
  if (p.get_type() == rclcpp::ParameterType::PARAMETER_INTEGER) {
    return {p.as_int()};
  }
  throw std::invalid_argument("Parameter '" + name + "' must be a list of integers");
}

}  // namespace

PingSizeSweep::PingSizeSweep() : rclcpp::Node("ping_size_sweep") {
  sonar_node_ = declare_parameter<std::string>("sonar_node", "/sonar/oculus_sonar");
  const std::string ping_topic = declare_parameter<std::string>("ping_topic", "/sonar/ping");
  const std::string meta_topic =
      declare_parameter<std::string>("oculus_ping_topic", "/sonar/oculus_ping");

  frequency_modes_ = declareIntList(*this, "frequency_modes", {1, 2},
      "Frequency modes to test, in this order (1 = 1.2 MHz, 2 = 3.0 MHz).");
  nbeams_ = declareIntList(*this, "nbeams", {0, 1},
      "nbeams values to test (0 = 256 beams, 1 = 512 beams).");
  bit_depths_ = declareIntList(*this, "bit_depths", {8,16},
      "bit_depth values to test (8 or 16 bits per sample).");
  ranges_low_m_ = declareDoubleList(*this, "ranges_low_m",
      {1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 4.5, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 12.5, 15.0, 17.5, 20.0}, "Ranges for the 1.2 MHz mode [m].");
  ranges_high_m_ = declareDoubleList(*this, "ranges_high_m", {1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 4.5, 5.0},
      "Ranges for the 3.0 MHz mode [m].");
  max_range_low_m_ = declare_parameter<double>("max_range_low_m", 30.0);
  max_range_high_m_ = declare_parameter<double>("max_range_high_m", 5.0);
  network_speeds_ = declareIntList(*this, "network_speeds", {10, 100},
      "network_speed values to test [Mbit/s]; -1 = keep the current value, 0 or 255 = no cap.");
  ping_rate_ = static_cast<int>(declare_parameter<int64_t>("ping_rate", 0));
  repetitions_ = static_cast<int>(declare_parameter<int64_t>("repetitions", 1));
  duration_s_ = declare_parameter<double>("duration_s", 20.0);
  settle_s_ = declare_parameter<double>("settle_s", 2.0);
  param_timeout_s_ = declare_parameter<double>("param_timeout_s", 15.0);
  first_ping_timeout_s_ = declare_parameter<double>("first_ping_timeout_s", 20.0);
  restore_ = declare_parameter<bool>("restore", true);
  csv_path_ = declare_parameter<std::string>("output_csv", "");  // empty: dated file in the current directory

  // Validation: fail before touching the sonar.
  for (int64_t m : frequency_modes_) {
    if (m != 1 && m != 2) {
      throw std::invalid_argument("frequency_modes accepts 1 and 2, got " + std::to_string(m));
    }
  }
  for (int64_t b : nbeams_) {
    if (b != 0 && b != 1) {
      throw std::invalid_argument("nbeams accepts 0 and 1, got " + std::to_string(b));
    }
  }
  for (int64_t b : bit_depths_) {
    if (b != 8 && b != 16) {
      throw std::invalid_argument("bit_depths accepts 8 and 16, got " + std::to_string(b));
    }
  }
  for (int64_t s : network_speeds_) {
    if (s < -1 || s > 255) {
      throw std::invalid_argument("network_speeds accepts -1 to 255, got " + std::to_string(s));
    }
  }
  if (ping_rate_ < 0 || ping_rate_ > 4) {
    throw std::invalid_argument("ping_rate must be 0 to 4 (5 is standby)");
  }
  if (repetitions_ < 1 || duration_s_ < 1.0 || settle_s_ < 0.0) {
    throw std::invalid_argument("Need repetitions >= 1, duration_s >= 1 and settle_s >= 0");
  }

  buildPlan();
  if (plan_.empty()) {
    throw std::invalid_argument(
        "Empty sweep: check frequency_modes, nbeams, bit_depths and the range lists");
  }

  if (csv_path_.empty()) {
    csv_path_ = "sonar_ping_sweep_" + timeString("%Y%m%d_%H%M%S", false) + ".csv";
  }
  const std::filesystem::path csv_abs = std::filesystem::absolute(csv_path_);
  if (csv_abs.has_parent_path()) {
    std::filesystem::create_directories(csv_abs.parent_path());
  }
  csv_path_ = csv_abs.string();
  csv_.open(csv_path_, std::ios::out | std::ios::trunc);
  if (!csv_) {
    throw std::runtime_error("Cannot open " + csv_path_ + " for writing");
  }
  sweep_start_utc_ = timeString("%Y-%m-%dT%H:%M:%SZ", true);
  writeCsvHeader();

  param_client_ = std::make_shared<rclcpp::AsyncParametersClient>(
      get_node_base_interface(), get_node_topics_interface(), get_node_graph_interface(),
      get_node_services_interface(), sonar_node_);

  // Best effort like the publishers (oculus_sonar_node); depth 5 so a short stall of this callback
  // does not drop pings.
  const rclcpp::QoS qos = rclcpp::SensorDataQoS();
  ping_sub_ = create_subscription<oculus_interfaces::msg::Ping>(
      ping_topic, qos,
      [this](std::shared_ptr<const rclcpp::SerializedMessage> m) { onPing(std::move(m)); });
  meta_sub_ = create_subscription<oculus_interfaces::msg::OculusPing2>(
      meta_topic, qos,
      [this](const oculus_interfaces::msg::OculusPing2 & m) { onOculusPing(m); });

  RCLCPP_INFO(get_logger(), "Sonar node %s, topics %s and %s; CSV: %s", sonar_node_.c_str(),
              ping_topic.c_str(), meta_topic.c_str(), csv_path_.c_str());
}

void PingSizeSweep::buildPlan() {
  plan_.clear();
  for (int rep = 0; rep < repetitions_; ++rep) {
    for (int64_t speed : network_speeds_) {
      for (int64_t bits : bit_depths_) {
        for (int64_t mode : frequency_modes_) {
          const std::vector<double> & ranges = (mode == 2) ? ranges_high_m_ : ranges_low_m_;
          const double max_range = (mode == 2) ? max_range_high_m_ : max_range_low_m_;
          for (int64_t beams : nbeams_) {
            for (double r : ranges) {
              if (!(r >= 0.3) || r > max_range) {
                if (rep == 0 && speed == network_speeds_.front() && bits == bit_depths_.front() &&
                    beams == nbeams_.front()) {
                  RCLCPP_WARN(get_logger(), "Skipping range %.2f m in %s: outside 0.3 to %.1f m",
                              r, frequencyLabel(static_cast<int>(mode)), max_range);
                }
                continue;
              }
              SweepConfig cfg;
              cfg.repetition = rep;
              cfg.network_speed = static_cast<int>(speed);
              cfg.frequency_mode = static_cast<int>(mode);
              cfg.nbeams = static_cast<int>(beams);
              cfg.bit_depth = static_cast<int>(bits);
              cfg.range_m = r;
              plan_.push_back(cfg);
            }
          }
        }
      }
    }
  }
}

void PingSizeSweep::writeCsvHeader() {
  csv_ << "sweep_start_utc,repetition,index,frequency_mode,nbeams_param,bit_depth_param,"
          "range_req_m,"
          "ping_rate_param,network_speed,status,window_s,pings,pings_mismatch,ping_id_gaps,"
          "pings_full,frequency_khz,n_beams,sample_bytes,has_gains,step_bytes,n_ranges_mean,"
          "n_ranges_min,n_ranges_max,range_resolution_mm,range_echo_m,image_span_m,flags_echo,"
          "network_speed_echo,msg_kB_mean,msg_kB_std,msg_kB_min,msg_kB_max,image_kB_mean,"
          "overhead_bytes,ros_kB_mean,rate_hz,rate_received_hz,rate_peak_hz,period_ms_median,"
          "period_ms_p05,period_ms_p95,throughput_mbps,cap_mbps,cap_use,limited_by,"
          "latency_ms_median,latency_ms_p95,zero_pct,sat_pct,levels_used,p50_fs_pct,p99_fs_pct,"
          "note\n";
  csv_.flush();
}

void PingSizeSweep::onPing(std::shared_ptr<const rclcpp::SerializedMessage> serialized) {
  const double rx = nowSystemSeconds();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ++messages_received_;
    if (!recording_) {
      return;  // between windows only the count matters: skip the deserialization
    }
  }
  oculus_interfaces::msg::Ping msg;
  ping_serializer_.deserialize_message(serialized.get(), &msg);

  PingSample s;
  s.rx_s = rx;
  s.stamp_s = rclcpp::Time(msg.header.stamp).seconds();
  s.ping_id = msg.ping_id;
  s.master_mode = msg.master_mode;
  s.n_ranges = msg.n_ranges;
  s.n_beams = msg.n_beams;
  s.sample_size = msg.sample_size;
  s.step = msg.step;
  s.has_gains = msg.has_gains;
  s.range_m = msg.range;
  s.range_resolution = msg.range_resolution;
  s.frequency_hz = msg.frequency;
  s.msg_bytes = static_cast<uint32_t>(msg.ping_data.size());
  s.ros_bytes = static_cast<uint32_t>(serialized->size());

  // Samples of the image, which ends the Oculus message (imageOffset + imageSize = messageSize):
  // n_ranges lines of step bytes, each starting with the 4-byte gain when has_gains.
  const std::size_t ss = msg.sample_size;
  const std::size_t gain_bytes = msg.has_gains ? 4 : 0;
  const std::size_t width = msg.n_beams;
  const std::size_t image = static_cast<std::size_t>(msg.n_ranges) * msg.step;
  const bool layout_ok = (ss == 1 || ss == 2) && width > 0 && msg.n_ranges > 0 &&
      msg.step >= width * ss + gain_bytes && image <= msg.ping_data.size();

  std::lock_guard<std::mutex> lock(mutex_);
  if (!recording_) {
    return;
  }
  pings_.push_back(s);
  if (layout_ok) {
    std::vector<uint64_t> & h = (ss == 1) ? histograms_.h8 : histograms_.h16;
    const uint8_t * img = msg.ping_data.data() + (msg.ping_data.size() - image);
    for (std::size_t i = 0; i < msg.n_ranges; ++i) {
      const uint8_t * px = img + i * msg.step + gain_bytes;
      for (std::size_t j = 0; j < width; ++j) {
        // 16-bit samples are little-endian.
        ++h[ss == 1 ? px[j] : (static_cast<std::size_t>(px[2 * j]) |
                              (static_cast<std::size_t>(px[2 * j + 1]) << 8))];
      }
    }
  }
}

void PingSizeSweep::onOculusPing(const oculus_interfaces::msg::OculusPing2 & msg) {
  const double rx = nowSystemSeconds();
  PingSample s;
  s.rx_s = rx;
  s.stamp_s = rclcpp::Time(msg.header.stamp).seconds();
  s.ping_id = msg.ping_id;
  s.master_mode = msg.fire_message.master_mode;  // 0 when the node did not fill the echo
  s.n_ranges = msg.n_ranges;
  s.n_beams = msg.n_beams;
  s.sample_size = msg.data_size;  // bytes per sample (see conversions.hpp)
  s.step = msg.n_ranges > 0 ? msg.image_size / msg.n_ranges : 0;
  s.has_gains = msg.image_size > static_cast<uint32_t>(msg.n_ranges) * msg.n_beams * msg.data_size;
  s.range_m = msg.fire_message.range;
  s.range_resolution = msg.range_resolution;
  s.frequency_hz = msg.frequency;
  // message_size is 0 with older nodes: the image ends the message, after image_offset bytes.
  s.msg_bytes = msg.message_size > 0 ? msg.message_size : msg.image_offset + msg.image_size;
  s.ping_start_time = msg.ping_start_time > 0.0 ? msg.ping_start_time : -1.0;
  s.flags = msg.fire_message.flags;
  s.network_speed = msg.fire_message.network_speed;
  s.has_flags = msg.fire_message.master_mode != 0;

  std::lock_guard<std::mutex> lock(mutex_);
  ++messages_received_;
  if (recording_) {
    metas_.push_back(s);
  }
}

bool PingSizeSweep::sleepFor(double seconds) const {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (std::chrono::steady_clock::now() < end) {
    if (stopRequested()) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  return true;
}

bool PingSizeSweep::waitForPing(double timeout_s) {
  uint64_t start_count = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    start_count = messages_received_;
  }
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(timeout_s);
  while (std::chrono::steady_clock::now() < end && !stopRequested()) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (messages_received_ > start_count) {
        return true;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  return false;
}

bool PingSizeSweep::getSonarParameters(const std::vector<std::string> & names,
                                       std::vector<rclcpp::Parameter> & out) {
  try {
    auto future = param_client_->get_parameters(names);
    if (future.wait_for(std::chrono::duration<double>(param_timeout_s_)) !=
        std::future_status::ready) {
      RCLCPP_ERROR(get_logger(), "Timeout while reading the parameters of %s",
                   sonar_node_.c_str());
      return false;
    }
    out = future.get();
  } catch (const std::exception & e) {
    RCLCPP_ERROR(get_logger(), "Cannot read the parameters of %s: %s", sonar_node_.c_str(),
                 e.what());
    return false;
  }
  if (out.size() != names.size()) {
    RCLCPP_ERROR(get_logger(), "%s returned %zu of %zu parameters", sonar_node_.c_str(),
                 out.size(), names.size());
    return false;
  }
  for (const rclcpp::Parameter & p : out) {
    if (p.get_type() == rclcpp::ParameterType::PARAMETER_NOT_SET) {
      RCLCPP_ERROR(get_logger(), "%s has no parameter '%s': is it the Oculus sonar node, built "
                   "from the same oculus_ros2 version?", sonar_node_.c_str(), p.get_name().c_str());
      return false;
    }
  }
  return true;
}

bool PingSizeSweep::setSonarParameter(const rclcpp::Parameter & param, std::string & reason) {
  RCLCPP_INFO(get_logger(), "  set %s = %s", param.get_name().c_str(),
              param.value_to_string().c_str());
  try {
    auto future = param_client_->set_parameters({param});
    if (future.wait_for(std::chrono::duration<double>(param_timeout_s_)) !=
        std::future_status::ready) {
      reason = "no answer within " + num(param_timeout_s_, 0) + " s";
      return false;
    }
    const auto results = future.get();
    if (results.empty()) {
      reason = "empty answer";
      return false;
    }
    if (!results.front().successful) {
      reason = results.front().reason;
      // Multi-line reasons from the sonar node: keep the CSV cell on one line.
      std::replace(reason.begin(), reason.end(), '\n', ' ');
      return false;
    }
  } catch (const std::exception & e) {
    reason = e.what();
    return false;
  }
  return true;
}

bool PingSizeSweep::applyConfig(const SweepConfig & cfg, std::string & reason, bool check_stop) {
  std::vector<rclcpp::Parameter> steps;
  if (cfg.network_speed >= 0 && cfg.network_speed != current_.network_speed) {
    steps.emplace_back("network_speed", static_cast<int64_t>(cfg.network_speed));
  }
  const bool change_range = std::fabs(cfg.range_m - current_.range_m) > 1e-6;
  const bool change_mode = cfg.frequency_mode != current_.frequency_mode;
  // Never ask for a range the current mode cannot do: 3 MHz is limited to max_range_high_m, so go
  // there with the (short) target range already set; come back to 1.2 MHz before a long range.
  if (cfg.frequency_mode == 2) {
    if (change_range) steps.emplace_back("range", cfg.range_m);
    if (change_mode) steps.emplace_back("frequency_mode", static_cast<int64_t>(cfg.frequency_mode));
  } else {
    if (change_mode) steps.emplace_back("frequency_mode", static_cast<int64_t>(cfg.frequency_mode));
    if (change_range) steps.emplace_back("range", cfg.range_m);
  }
  if (cfg.nbeams != current_.nbeams) {
    steps.emplace_back("nbeams", static_cast<int64_t>(cfg.nbeams));
  }
  if (cfg.bit_depth != current_.bit_depth) {
    steps.emplace_back("bit_depth", static_cast<int64_t>(cfg.bit_depth));
  }

  for (const rclcpp::Parameter & p : steps) {
    if (check_stop && stopRequested()) {
      reason = "interrupted";
      return false;
    }
    std::string why;
    if (!setSonarParameter(p, why)) {
      reason = p.get_name() + "=" + p.value_to_string() + " rejected: " + why;
      return false;
    }
    const std::string & n = p.get_name();
    if (n == "network_speed") current_.network_speed = static_cast<int>(p.as_int());
    if (n == "frequency_mode") current_.frequency_mode = static_cast<int>(p.as_int());
    if (n == "range") current_.range_m = p.as_double();
    if (n == "nbeams") current_.nbeams = static_cast<int>(p.as_int());
    if (n == "bit_depth") current_.bit_depth = static_cast<int>(p.as_int());
  }
  return true;
}

void PingSizeSweep::measureAndWrite(std::size_t index, const SweepConfig & cfg,
                                    const std::string & status, const std::string & note_in) {
  std::string status_out = status;
  std::string note = note_in;
  double window_s = 0.0;
  std::vector<PingSample> pings;
  std::vector<PingSample> metas;
  SampleHistograms hist;

  if (status == "ok") {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      pings_.clear();
      metas_.clear();
      histograms_ = SampleHistograms();
      recording_ = true;
    }
    const auto t0 = std::chrono::steady_clock::now();
    const bool complete = sleepFor(duration_s_);
    window_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      recording_ = false;
      pings.swap(pings_);
      metas.swap(metas_);
      std::swap(hist, histograms_);
    }
    if (!complete) {
      status_out = "interrupted";
    }
  }

  // Keep only pings that report the requested mode and range (0 = not reported: kept). After a
  // confirmed change every new ping has the new configuration, so this only catches surprises.
  std::size_t mismatch = 0;
  auto keepRequested = [&](std::vector<PingSample> & v, bool count) {
    std::vector<PingSample> kept;
    for (const PingSample & s : v) {
      const bool mode_ok = s.master_mode == 0 || s.master_mode == cfg.frequency_mode;
      const bool range_ok = s.range_m <= 0.0 || std::fabs(s.range_m - cfg.range_m) < 0.01;
      if (mode_ok && range_ok) {
        kept.push_back(s);
      } else if (count) {
        ++mismatch;
      }
    }
    std::sort(kept.begin(), kept.end(),
              [](const PingSample & x, const PingSample & y) { return x.ping_id < y.ping_id; });
    v.swap(kept);
  };
  keepRequested(metas, true);
  keepRequested(pings, metas.empty());

  // Sizes, geometry and sonar rate from /sonar/oculus_ping (small messages, rarely lost); from
  // the full /sonar/ping only when the metadata topic is silent.
  const std::vector<PingSample> & src = metas.empty() ? pings : metas;
  if (status_out == "ok" && src.empty()) {
    status_out = "no_pings";
  }

  std::vector<double> msg_b, img_b, overhead_b, n_ranges, res_mm, range_echo, freq_khz;
  std::vector<double> latency_ms, ros_b;
  std::vector<int> beams, samples, gains, steps, flags_echo, speed_echo;
  for (const PingSample & s : src) {
    const double image = static_cast<double>(s.n_ranges) * static_cast<double>(s.step);
    msg_b.push_back(s.msg_bytes);
    img_b.push_back(image);
    overhead_b.push_back(static_cast<double>(s.msg_bytes) - image);
    n_ranges.push_back(s.n_ranges);
    res_mm.push_back(s.range_resolution * 1e3);
    if (s.range_m > 0.0) {
      range_echo.push_back(s.range_m);
    }
    freq_khz.push_back(s.frequency_hz * 1e-3);
    // Header arrival to publication: for the metadata topic, mostly the TCP transfer of the ping.
    latency_ms.push_back((s.rx_s - s.stamp_s) * 1e3);
    beams.push_back(s.n_beams);
    samples.push_back(s.sample_size);
    gains.push_back(s.has_gains ? 1 : 0);
    steps.push_back(static_cast<int>(s.step));
    if (s.has_flags) {
      flags_echo.push_back(s.flags);
      speed_echo.push_back(s.network_speed);
    }
  }
  for (const PingSample & s : pings) {
    if (s.ros_bytes > 0) {
      ros_b.push_back(s.ros_bytes);
    }
  }
  const int n_beams = modeOf(beams, 0);
  const int sample = modeOf(samples, 0);
  const int step = modeOf(steps, 0);
  const std::size_t odd_layout = static_cast<std::size_t>(std::count_if(
      src.begin(), src.end(), [&](const PingSample & s) {
        return s.n_beams != n_beams || s.sample_size != sample;
      }));
  if (odd_layout > 0) {
    note += (note.empty() ? "" : "; ") + std::to_string(odd_layout) +
            " pings with another n_beams or sample size";
  }
  if (mismatch > 0) {
    note += (note.empty() ? "" : "; ") + std::to_string(mismatch) +
            " pings with another mode or range were ignored";
  }

  // Rates. rate_hz: what the sonar sent, ping ids over the sonar clock (host stamps without it).
  // rate_received_hz: full /sonar/ping messages that reached this node.
  const bool sonar_clock = !src.empty() && std::all_of(src.begin(), src.end(),
      [](const PingSample & s) { return s.ping_start_time >= 0.0; });
  auto timeOf = [&](const PingSample & s) { return sonar_clock ? s.ping_start_time : s.stamp_s; };
  double rate_hz = NaN, rate_received_hz = NaN;
  uint64_t id_gaps = 0;
  std::vector<double> periods_ms;  // per sonar ping: a gap of n ids counts as n periods
  for (std::size_t k = 1; k < src.size(); ++k) {
    const uint32_t d = src[k].ping_id - src[k - 1].ping_id;
    const double dt = timeOf(src[k]) - timeOf(src[k - 1]);
    if (d >= 1 && d < 100000) {
      id_gaps += d - 1;
      if (dt > 0.0) {
        periods_ms.push_back(dt * 1e3 / static_cast<double>(d));
      }
    }
  }
  if (src.size() >= 2) {
    const double span = timeOf(src.back()) - timeOf(src.front());
    const double ids = static_cast<double>(src.back().ping_id - src.front().ping_id);
    if (span > 0.0 && ids > 0.0 && ids < 100000.0) {
      rate_hz = ids / span;
    }
  }
  if (pings.size() >= 2) {
    const double span = pings.back().stamp_s - pings.front().stamp_s;
    if (span > 0.0) {
      rate_received_hz = static_cast<double>(pings.size() - 1) / span;
    }
  }
  const double p05 = percentile(periods_ms, 0.05);

  const double msg_mean = mean(msg_b);
  const double throughput = msg_mean * rate_hz * 8.0 / 1e6;
  const int speed = current_.network_speed;
  const bool capped = speed > 0 && speed < 255;
  const double cap_mbps = capped ? static_cast<double>(speed) : NaN;
  const double cap_use = capped ? throughput / cap_mbps : NaN;
  const double nominal = nominalPingRateHz(current_ping_rate_);
  std::string limited_by;
  if (std::isfinite(rate_hz)) {
    if (std::isfinite(cap_use) && cap_use >= 0.85) {
      limited_by = "network_speed";
    } else if (std::isfinite(nominal) && rate_hz >= 0.9 * nominal) {
      limited_by = "ping_rate";
    } else {
      limited_by = "sonar";
    }
  }

  // Sample statistics of the full pings, for the sample size of this window (the other histogram
  // only has pings of another size, reported in the note).
  const SampleStats st = histogramStats(sample == 1 ? hist.h8 : hist.h16);

  std::ostringstream flags_hex;
  if (!flags_echo.empty()) {
    flags_hex << "0x" << std::hex << std::setw(2) << std::setfill('0') << modeOf(flags_echo, 0);
  }
  const bool any = !src.empty();
  auto minOf = [](const std::vector<double> & v) {
    return v.empty() ? NaN : *std::min_element(v.begin(), v.end());
  };
  auto maxOf = [](const std::vector<double> & v) {
    return v.empty() ? NaN : *std::max_element(v.begin(), v.end());
  };

  csv_ << sweep_start_utc_ << ',' << cfg.repetition << ',' << index << ','
       << cfg.frequency_mode << ',' << cfg.nbeams << ',' << cfg.bit_depth << ','
       << num(cfg.range_m, 2) << ','
       << current_ping_rate_ << ',' << speed << ',' << status_out << ',' << num(window_s, 2) << ','
       << src.size() << ',' << mismatch << ',' << id_gaps << ',' << pings.size() << ','
       << num(mean(freq_khz), 1) << ',' << (any ? std::to_string(n_beams) : "") << ','
       << (any ? std::to_string(sample) : "") << ','
       << (any ? std::to_string(modeOf(gains, 0)) : "") << ','
       << (any ? std::to_string(step) : "") << ',' << num(mean(n_ranges), 1) << ','
       << num(minOf(n_ranges), 0) << ',' << num(maxOf(n_ranges), 0) << ','
       << num(mean(res_mm), 3) << ',' << num(mean(range_echo), 3) << ','
       << num(mean(n_ranges) * mean(res_mm) * 1e-3, 3) << ',' << flags_hex.str() << ','
       << (speed_echo.empty() ? "" : std::to_string(modeOf(speed_echo, 0))) << ','
       << num(msg_mean / 1e3, 3) << ',' << num(stddev(msg_b) / 1e3, 3) << ','
       << num(minOf(msg_b) / 1e3, 3) << ',' << num(maxOf(msg_b) / 1e3, 3) << ','
       << num(mean(img_b) / 1e3, 3) << ',' << num(mean(overhead_b), 0) << ','
       << num(mean(ros_b) / 1e3, 3) << ',' << num(rate_hz, 3) << ','
       << num(rate_received_hz, 3) << ','
       << num(std::isfinite(p05) && p05 > 0.0 ? 1e3 / p05 : NaN, 3) << ','
       << num(percentile(periods_ms, 0.5), 2) << ',' << num(p05, 2) << ','
       << num(percentile(periods_ms, 0.95), 2) << ',' << num(throughput, 3) << ','
       << num(cap_mbps, 0) << ',' << num(cap_use, 3) << ',' << limited_by << ','
       << num(percentile(latency_ms, 0.5), 1) << ',' << num(percentile(latency_ms, 0.95), 1)
       << ',' << num(st.zero_pct, 3) << ',' << num(st.sat_pct, 3) << ',' << num(st.levels, 0)
       << ',' << num(st.p50_fs, 3) << ',' << num(st.p99_fs, 3) << ',' << csvText(note) << '\n';
  csv_.flush();

  const std::string cap_text = capped ? ("cap " + std::to_string(speed) + " Mbit/s")
                                      : std::string("no cap");
  if (!any) {
    RCLCPP_WARN(get_logger(), "[%zu/%zu] %s, nbeams %d, %d-bit, %.1f m, %s: %s %s", index + 1,
                plan_.size(), frequencyLabel(cfg.frequency_mode), cfg.nbeams, cfg.bit_depth,
                cfg.range_m, cap_text.c_str(), status_out.c_str(), note.c_str());
    return;
  }
  RCLCPP_INFO(get_logger(),
              "[%zu/%zu] %s, %d beams, %.1f m, %s: %.0f lines x %.2f mm, %d-bit, %.1f kB/ping, "
              "%.2f Hz, %.1f Mbit/s, limited by %s (full pings received here: %.2f Hz); "
              "samples: %.1f %% zero, %.2f %% saturated, median %.2f %% of full scale",
              index + 1, plan_.size(), frequencyLabel(cfg.frequency_mode), n_beams, cfg.range_m,
              cap_text.c_str(), mean(n_ranges), mean(res_mm), sample * 8, msg_mean / 1e3,
              rate_hz, throughput, limited_by.c_str(), rate_received_hz, st.zero_pct, st.sat_pct,
              st.p50_fs);
}

void PingSizeSweep::restoreParameters() {
  if (!have_original_ || !rclcpp::ok()) {
    return;
  }
  RCLCPP_INFO(get_logger(), "Restoring the sonar parameters");
  std::string reason;
  SweepConfig back = original_;
  if (!applyConfig(back, reason, false)) {
    RCLCPP_ERROR(get_logger(), "Restore failed: %s", reason.c_str());
  }
  std::string why;
  if (current_ping_rate_ != original_ping_rate_ &&
      !setSonarParameter(rclcpp::Parameter("ping_rate", static_cast<int64_t>(original_ping_rate_)),
                         why)) {
    RCLCPP_ERROR(get_logger(), "Restore of ping_rate failed: %s", why.c_str());
  }
  if (current_gain_assist_ != original_gain_assist_ &&
      !setSonarParameter(rclcpp::Parameter("gain_assist", original_gain_assist_), why)) {
    RCLCPP_ERROR(get_logger(), "Restore of gain_assist failed: %s", why.c_str());
  }
  if (current_run_ != original_run_ &&
      !setSonarParameter(rclcpp::Parameter("run", original_run_), why)) {
    RCLCPP_ERROR(get_logger(), "Restore of run failed: %s", why.c_str());
  }
}

int PingSizeSweep::run() {
  const double per_config_s = duration_s_ + settle_s_ + 1.5;
  RCLCPP_INFO(get_logger(), "%zu configurations, about %.0f min. Ctrl-C stops and restores the "
              "sonar parameters (twice: exit at once).", plan_.size(),
              static_cast<double>(plan_.size()) * per_config_s / 60.0);

  // 1. The sonar node and its current parameters.
  bool found = false;
  for (int i = 0; i < 30 && !stopRequested(); ++i) {
    if (param_client_->wait_for_service(std::chrono::seconds(1))) {
      found = true;
      break;
    }
    RCLCPP_INFO_THROTTLE(get_logger(), *get_clock(), 5000, "Waiting for %s ...",
                         sonar_node_.c_str());
  }
  if (!found) {
    RCLCPP_ERROR(get_logger(), "%s not found: is the sonar node running?", sonar_node_.c_str());
    return stopRequested() ? 2 : 1;
  }
  std::vector<rclcpp::Parameter> p;
  if (!getSonarParameters({"frequency_mode", "range", "nbeams", "ping_rate", "network_speed",
                           "gain_assist", "run", "bit_depth"}, p)) {
    return 1;
  }
  original_.frequency_mode = static_cast<int>(p[0].as_int());
  original_.range_m = p[1].as_double();
  original_.nbeams = static_cast<int>(p[2].as_int());
  original_ping_rate_ = static_cast<int>(p[3].as_int());
  original_.network_speed = static_cast<int>(p[4].as_int());
  original_gain_assist_ = p[5].as_bool();
  original_run_ = p[6].as_bool();
  original_.bit_depth = static_cast<int>(p[7].as_int());
  have_original_ = true;
  current_ = original_;
  current_ping_rate_ = original_ping_rate_;
  current_gain_assist_ = original_gain_assist_;
  current_run_ = original_run_;
  RCLCPP_INFO(get_logger(), "Sonar now: %s, nbeams %d, bit_depth %d, range %.2f m, ping_rate %d, "
              "network_speed %d, gain_assist %d, run %d", frequencyLabel(original_.frequency_mode),
              original_.nbeams, original_.bit_depth, original_.range_m, original_ping_rate_,
              original_.network_speed, original_gain_assist_ ? 1 : 0, original_run_ ? 1 : 0);

  // 2. Fixed settings for the whole sweep.
  std::string why;
  int code = 0;
  auto fail = [&](const std::string & what) {
    RCLCPP_ERROR(get_logger(), "%s", what.c_str());
    code = 1;
  };
  if (current_gain_assist_) {  // the sonar node refuses frequency changes with gain_assist on
    if (setSonarParameter(rclcpp::Parameter("gain_assist", false), why)) {
      current_gain_assist_ = false;
    } else {
      fail("Cannot switch gain_assist off: " + why);
    }
  }
  if (code == 0 && current_ping_rate_ != ping_rate_) {
    if (setSonarParameter(rclcpp::Parameter("ping_rate", static_cast<int64_t>(ping_rate_)), why)) {
      current_ping_rate_ = ping_rate_;
    } else {
      fail("Cannot set ping_rate: " + why);
    }
  }
  if (code == 0 && !current_run_) {
    // "run" needs a subscriber on /sonar/ping (this node): give the discovery a few tries.
    for (int i = 0; i < 10 && !current_run_ && !stopRequested(); ++i) {
      if (setSonarParameter(rclcpp::Parameter("run", true), why)) {
        current_run_ = true;
      } else {
        sleepFor(1.0);
      }
    }
    if (!current_run_) {
      fail("Cannot set run to true: " + why);
    }
  }
  if (code == 0 && !waitForPing(first_ping_timeout_s_)) {
    fail("No ping on /sonar/ping within " + num(first_ping_timeout_s_, 0) +
         " s: is the sonar connected and pinging?");
  }

  // 3. The sweep.
  for (std::size_t i = 0; code == 0 && i < plan_.size() && !stopRequested(); ++i) {
    const SweepConfig & cfg = plan_[i];
    std::string reason;
    if (!applyConfig(cfg, reason)) {
      if (stopRequested()) {
        break;
      }
      RCLCPP_WARN(get_logger(), "[%zu/%zu] skipped: %s", i + 1, plan_.size(), reason.c_str());
      measureAndWrite(i, cfg, "set_failed", reason);
      continue;
    }
    if (!sleepFor(settle_s_) || !waitForPing(10.0)) {
      if (stopRequested()) {
        break;
      }
      measureAndWrite(i, cfg, "no_pings", "no ping within 10 s after the change");
      continue;
    }
    measureAndWrite(i, cfg, "ok", "");
  }

  const bool interrupted = stopRequested();
  if (interrupted) {
    RCLCPP_WARN(get_logger(), "Sweep interrupted");
  }
  if (restore_) {
    restoreParameters();
  }
  csv_.close();
  RCLCPP_INFO(get_logger(), "Results: %s (plot: ros2 run oculus_ros2 plot_ping_size_sweep.py %s)",
              csv_path_.c_str(), csv_path_.c_str());
  if (code != 0) {
    return code;
  }
  return interrupted ? 2 : 0;
}

}  // namespace oculus_sweep

namespace {

volatile std::sig_atomic_t g_signal_count = 0;  ///< SIGINT/SIGTERM received so far.

/**
 *  \brief Signal handler. First SIGINT/SIGTERM: stop the sweep and restore the sonar. Second:
 *         exit at once (exit code 130).
 *  \param[in] signum Signal number (unused).
 */
extern "C" void onSignal(int signum) {
  (void)signum;
  g_signal_count = g_signal_count + 1;
  if (g_signal_count > 1) {
    std::_Exit(130);
  }
  oculus_sweep::PingSizeSweep::requestStop();
}

}  // namespace

/**
 *  \brief Entry point: run the sweep in a worker thread while the main thread spins the node.
 *
 *  rclcpp's own signal handlers are disabled so that Ctrl-C does not shut the context down
 *  before the sonar parameters are restored.
 *
 *  \param[in] argc Argument count (ROS arguments included).
 *  \param[in] argv Argument vector.
 *  \return 0 when complete, 1 on error, 2 when interrupted.
 */
int main(int argc, char ** argv) {
  rclcpp::init(argc, argv, rclcpp::InitOptions(), rclcpp::SignalHandlerOptions::None);
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);

  int code = 1;
  try {
    auto node = std::make_shared<oculus_sweep::PingSizeSweep>();
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node);
    // The executor spins until the worker hands back its exit code (no lost wake-up if the worker
    // ends before the executor starts).
    std::promise<int> done;
    std::future<int> result = done.get_future();
    std::thread worker([&]() {
      try {
        done.set_value(node->run());
      } catch (const std::exception & e) {
        RCLCPP_FATAL(node->get_logger(), "Sweep failed: %s", e.what());
        done.set_value(1);
      }
    });
    executor.spin_until_future_complete(result);
    worker.join();
    code = result.get();
  } catch (const std::exception & e) {
    RCLCPP_FATAL(rclcpp::get_logger("ping_size_sweep"), "%s", e.what());
    code = 1;
  }
  rclcpp::shutdown();
  return code;
}
