// SPDX-License-Identifier: MIT
/**
 *  \file StreamStats.cpp
 *  \brief Implementation of oculus_app::StreamStats.
 */
#include "oculus_app/StreamStats.hpp"

#include <algorithm>

namespace oculus_app {

void StreamStats::add(std::size_t bytes, Clock::time_point now) {
  const std::lock_guard<std::mutex> lock(mutex_);
  items_.push_back({now, bytes});
  ++total_;
  // Keep at least two items, so that slow pings (2 Hz or less) can still be measured
  while (items_.size() > 2 && now - items_.front().time > window_) items_.pop_front();
}

StreamStats::Snapshot StreamStats::snapshot(Clock::time_point now) const {
  const std::lock_guard<std::mutex> lock(mutex_);
  Snapshot out;
  out.total = total_;
  if (items_.size() < 2 || now - items_.back().time > window_) return out;

  // n items make n - 1 intervals. When the next item is late, count the time already waited:
  // the displayed rate then falls smoothly instead of staying at its last value.
  const std::chrono::duration<double> span = items_.back().time - items_.front().time;
  const double intervals = static_cast<double>(items_.size() - 1);
  const double period = span.count() / intervals;
  const double waited = std::chrono::duration<double>(now - items_.back().time).count();
  const double seconds = span.count() + std::max(0.0, waited - period);
  if (!(seconds > 0.0)) return out;

  double bytes = 0.0;
  for (std::size_t i = 1; i < items_.size(); ++i) bytes += static_cast<double>(items_[i].bytes);
  out.rateHz = intervals / seconds;
  out.megabitsPerS = bytes * 8.0 / 1e6 / seconds;
  return out;
}

void StreamStats::reset() {
  const std::lock_guard<std::mutex> lock(mutex_);
  items_.clear();
  total_ = 0;
}

}  // namespace oculus_app
