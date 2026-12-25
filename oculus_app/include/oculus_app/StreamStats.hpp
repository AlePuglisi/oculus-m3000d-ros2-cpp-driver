// SPDX-License-Identifier: MIT
/**
 *  \file StreamStats.hpp
 *  \brief Ping rate and bandwidth measured on the received data.
 */
#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>

namespace oculus_app {

/**
 *  \brief Measures a rate and a bandwidth over the last seconds.
 *
 *  These are the real values seen by the computer, not the configured ones. Thread safe.
 */
class StreamStats {
public:
  using Clock = std::chrono::steady_clock;  ///< Clock of the measurements.

  /** \brief Result of the measurement. */
  struct Snapshot {
    double rateHz{0.0};        ///< Items per second.
    double megabitsPerS{0.0};  ///< Received data [Mbit/s].
    uint64_t total{0};         ///< Items since the start.
  };

  /** \param[in] window Duration of the measurement. */
  explicit StreamStats(std::chrono::milliseconds window = std::chrono::milliseconds(3000)) : window_(window) {}

  /** \brief Count one item. \param[in] bytes Its size. \param[in] now Its arrival time. */
  void add(std::size_t bytes, Clock::time_point now = Clock::now());
  /** \param[in] now Current time. \return Rates over the window; 0 when the items stop arriving. */
  Snapshot snapshot(Clock::time_point now = Clock::now()) const;
  /** \brief Forget everything. */
  void reset();

private:
  struct Item {
    Clock::time_point time;
    std::size_t bytes;
  };
  const std::chrono::milliseconds window_;  ///< Duration of the measurement.
  mutable std::mutex mutex_;                ///< Protects the members below.
  std::deque<Item> items_;                  ///< Items of the last window.
  uint64_t total_{0};                       ///< Items since the start.
};

}  // namespace oculus_app
