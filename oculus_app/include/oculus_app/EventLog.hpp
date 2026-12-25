// SPDX-License-Identifier: MIT
/**
 *  \file EventLog.hpp
 *  \brief Messages for the user, written by any thread and read by the user interface.
 */
#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace oculus_app {

/** \brief Importance of an event. */
enum class EventLevel { Info, Warning, Error };

/** \brief One message for the user. */
struct Event {
  uint64_t id{0};                      ///< Increasing number, starts at 1.
  EventLevel level{EventLevel::Info};  ///< Importance.
  std::string text;                    ///< Message.
};

/** \brief Thread-safe list of the most recent events. They are also printed on the terminal. */
class EventLog {
public:
  /** \param[in] level Importance. \param[in] text Message. */
  void add(EventLevel level, const std::string& text);
  /** \param[in] text Message. */
  void info(const std::string& text) { add(EventLevel::Info, text); }
  /** \param[in] text Message. */
  void warning(const std::string& text) { add(EventLevel::Warning, text); }
  /** \param[in] text Message. */
  void error(const std::string& text) { add(EventLevel::Error, text); }

  /** \param[in] lastId Id of the last event already read (0 = none). \return The newer events. */
  std::vector<Event> since(uint64_t lastId) const;

private:
  static constexpr std::size_t kMaxEvents = 200;  ///< Older events are forgotten.
  mutable std::mutex mutex_;                      ///< Protects the members below.
  std::deque<Event> events_;                      ///< Most recent events, oldest first.
  uint64_t nextId_{1};                            ///< Id of the next event.
};

}  // namespace oculus_app
