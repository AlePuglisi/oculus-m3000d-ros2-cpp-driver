// SPDX-License-Identifier: MIT
/**
 *  \file FileReplay.cpp
 *  \brief Implementation of oculus_app::FileReplay.
 */
#include "oculus_app/FileReplay.hpp"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>

#include <oculus_driver/Recorder.h>

namespace oculus_app {

using namespace std::chrono_literals;

FileReplay::FileReplay(std::string path, bool loop, EventLog& log) : path_(std::move(path)), loop_(loop), log_(log) {}

FileReplay::~FileReplay() { stop(); }

void FileReplay::start(MessageCallback onMessage) {
  if (thread_.joinable()) return;
  onMessage_ = std::move(onMessage);
  quit_ = false;
  thread_ = std::thread(&FileReplay::readLoop, this);
}

void FileReplay::stop() {
  if (!thread_.joinable()) return;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    quit_ = true;
  }
  wakeUp_.notify_all();
  thread_.join();
}

void FileReplay::setRunning(bool running) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    running_ = running;
  }
  wakeUp_.notify_all();
}

SourceStatus FileReplay::status() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  SourceStatus out;
  out.live = false;
  out.running = running_;
  out.link = link_ == LinkState::Pinging && !running_ ? LinkState::Standby : link_;
  out.description = std::filesystem::path(path_).filename().string();
  return out;
}

void FileReplay::readLoop() {
  while (playOnce()) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (link_ == LinkState::Error) {
      wakeUp_.wait(lock, [this] { return quit_; });
      return;
    }
    if (!loop_) {  // wait for the user to press start again
      link_ = LinkState::Finished;
      running_ = false;
      wakeUp_.wait(lock, [this] { return quit_ || running_; });
      if (quit_) return;
    }
  }
}

bool FileReplay::playOnce() {
  uint64_t pings = 0;
  try {
    oculus::FileReader reader(path_);
    bool first = true;
    oculus::Message::TimePoint previous{};
    auto due = std::chrono::steady_clock::now();
    while (const oculus::Message::ConstPtr message = reader.read_next_message()) {
      if (!message->is_ping_message()) continue;
      // Same delay as in the recording, without the long pauses
      const auto gap = first ? 0ns : std::clamp<std::chrono::nanoseconds>(message->timestamp() - previous, 0ns, 2s);
      previous = message->timestamp();
      first = false;
      due += gap;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        if (wakeUp_.wait_until(lock, due, [this] { return quit_ || !running_; })) {
          if (quit_) return false;
          wakeUp_.wait(lock, [this] { return quit_ || running_; });  // paused
          if (quit_) return false;
          due = std::chrono::steady_clock::now();
        }
        link_ = LinkState::Pinging;
      }
      ++pings;
      onMessage_(message->copy());  // the reader reuses its buffer
    }
  } catch (const std::exception& e) {
    log_.error(e.what());
  }
  const std::lock_guard<std::mutex> lock(mutex_);
  if (pings == 0) {
    link_ = LinkState::Error;
    log_.error("No ping found in " + path_ + ".");
  }
  return !quit_;
}

}  // namespace oculus_app
