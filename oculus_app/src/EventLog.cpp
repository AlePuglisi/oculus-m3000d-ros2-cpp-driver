// SPDX-License-Identifier: MIT
/**
 *  \file EventLog.cpp
 *  \brief Implementation of oculus_app::EventLog.
 */
#include "oculus_app/EventLog.hpp"

#include <iostream>

namespace oculus_app {

void EventLog::add(EventLevel level, const std::string& text) {
  const std::lock_guard<std::mutex> lock(mutex_);
  events_.push_back({nextId_++, level, text});
  if (events_.size() > kMaxEvents) events_.pop_front();
  const char* prefix = level == EventLevel::Error ? "[error] " : level == EventLevel::Warning ? "[warning] " : "[info] ";
  (level == EventLevel::Info ? std::cout : std::cerr) << prefix << text << std::endl;
}

std::vector<Event> EventLog::since(uint64_t lastId) const {
  const std::lock_guard<std::mutex> lock(mutex_);
  std::vector<Event> out;
  for (const Event& event : events_) {
    if (event.id > lastId) out.push_back(event);
  }
  return out;
}

}  // namespace oculus_app
