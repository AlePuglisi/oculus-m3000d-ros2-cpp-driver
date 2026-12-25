// SPDX-License-Identifier: MIT
/**
 *  \file LiveSonar.cpp
 *  \brief Implementation of oculus_app::LiveSonar.
 */
#include "oculus_app/LiveSonar.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>

#include <oculus_driver/SonarDriver.h>

namespace oculus_app {
namespace {

using namespace std::chrono_literals;

constexpr auto kLoopPeriod = 100ms;         ///< Period of the command thread.
constexpr auto kResendPeriod = 1s;          ///< Time given to the sonar before sending again.
constexpr auto kConfirmTimeout = 5s;        ///< Then the values of the sonar are accepted.
constexpr auto kSoundSpeedTimeout = 12s;    ///< The sonar needs several seconds to change the sound speed.
constexpr auto kRetryPeriod = 2s;           ///< Between two attempts to open the network port.
constexpr auto kPingTimeout = 2s;           ///< Without pings for longer, the sonar is not pinging.
constexpr auto kMaxPingInterval = 10s;      ///< Limit on the measured time between two pings.
constexpr double kTemperatureHysteresis = 2.0;  ///< The sonar must cool down by this much [deg C].

std::string modelName(uint16_t partNumber) {
  switch (partNumber) {
    case partNumberM370s: return "Oculus M370s";
    case partNumberM750d: return "Oculus M750d";
    case partNumberM1200d: return "Oculus M1200d";
    case partNumberM3000d: return "Oculus M3000d";
    default: return "Oculus (part number " + std::to_string(partNumber) + ")";
  }
}

RangeLimits limitsOf(uint16_t partNumber) {
  RangeLimits limits;
  for (const OculusInfo& info : OculusSonarInfo) {
    if (info.partNumber == partNumberEnd) break;
    if (info.partNumber != partNumber) continue;
    limits.low = info.hasLF ? info.maxLF : -1.0;
    limits.high = info.hasHF ? info.maxHF : -1.0;
  }
  return limits;  // unknown model: limits of the M3000d, the most restrictive ones
}

std::string degrees(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f C", value);
  return text;
}

}  // namespace

std::string toString(LinkState state) {
  switch (state) {
    case LinkState::Error: return "Network error";
    case LinkState::Searching: return "Searching for a sonar";
    case LinkState::Connected: return "Connected";
    case LinkState::Pinging: return "Pinging";
    case LinkState::Standby: return "Standby";
    case LinkState::Overheated: return "Standby (too hot)";
    case LinkState::Finished: return "End of the recording";
  }
  return "";
}

/** \brief SonarDriver that leaves the first command to LiveSonar. */
class LiveSonar::Driver : public oculus::SonarDriver {
public:
  using SonarDriver::SonarDriver;
  /// The base class sends its own default configuration here, which makes the sonar ping at once
  /// even if the user asked to start in standby.
  void on_connect() override {}
};

LiveSonar::LiveSonar(const SonarSettings& settings, const LiveSonarOptions& options, EventLog& log)
    : options_(options), log_(log), running_(options.startRunning) {
  requested_ = settings;
  reported_ = settings;
}

LiveSonar::~LiveSonar() { stop(); }

LiveSonar::Clock::duration LiveSonar::pingTimeout() const {
  return std::max<Clock::duration>(kPingTimeout, 3 * pingInterval_);
}

void LiveSonar::start(MessageCallback onMessage) {
  if (commandThread_.joinable()) return;
  onMessage_ = std::move(onMessage);
  quit_ = false;
  commandThread_ = std::thread(&LiveSonar::commandLoop, this);
}

void LiveSonar::stop() {
  if (!commandThread_.joinable()) return;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    quit_ = true;
  }
  wakeUp_.notify_all();
  commandThread_.join();
}

void LiveSonar::apply(const SonarSettings& settings) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    requested_ = sanitized(settings, limits_);
    dirty_ = true;
  }
  wakeUp_.notify_all();
}

void LiveSonar::setRunning(bool running) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (running && overheated_) {
      log_.warning("The sonar is too hot (" + degrees(temperature_) + "): wait until it is below " +
                   degrees(options_.temperatureStop - kTemperatureHysteresis) + ".");
      return;
    }
    if (running == running_) return;
    running_ = running;
    dirty_ = true;
  }
  wakeUp_.notify_all();
}

SourceStatus LiveSonar::status() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  SourceStatus out;
  if (portError_) {
    out.link = LinkState::Error;
  } else if (!linkUp_) {
    out.link = LinkState::Searching;
  } else if (overheated_) {
    out.link = LinkState::Overheated;
  } else if (pingTime_ > dummyTime_ && Clock::now() - pingTime_ < pingTimeout()) {
    out.link = LinkState::Pinging;
  } else if (!running_) {
    out.link = LinkState::Standby;
  } else {
    out.link = LinkState::Connected;
  }
  out.description = description_;
  out.live = true;
  out.running = running_;
  out.temperature = temperature_;
  out.hasTemperature = hasTemperature_;
  out.limits = limits_;
  out.settings = requested_;
  out.settingsPending = dirty_ || pending_;
  return out;
}

// ---------------------------------------------------------------------------------------------
// Command thread
// ---------------------------------------------------------------------------------------------

void LiveSonar::commandLoop() {
  std::unique_lock<std::mutex> lock(mutex_);
  while (!quit_) {
    if (!driver_) {
      lock.unlock();
      const bool opened = openDriver();
      lock.lock();
      portError_ = !opened;
      if (!opened) {
        wakeUp_.wait_for(lock, kRetryPeriod, [this] { return quit_; });
        continue;
      }
    }
    wakeUp_.wait_for(lock, kLoopPeriod, [this] { return quit_ || dirty_; });
    if (quit_) break;
    synchronize(lock);
    // A slider that moves fast must not flood the sonar
    wakeUp_.wait_for(lock, 30ms, [this] { return quit_; });
  }
  if (options_.standbyOnExit) standbyBeforeExit(lock);
  lock.unlock();
  closeDriver();
}

bool LiveSonar::openDriver() {
  try {
    service_ = std::make_unique<oculus::AsyncService>();
    driver_ = std::make_unique<Driver>(service_->io_service());
    driver_->add_ping_callback([this](const oculus::PingMessage::ConstPtr& ping) { onPing(*ping->message()); });
    driver_->add_dummy_callback([this](const OculusMessageHeader&) { onDummy(); });
    driver_->add_status_callback([this](const OculusStatusMsg& status) { onStatus(status); });
    service_->start();
    return true;
  } catch (const std::exception& e) {
    bool first;
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      first = !portError_;
    }
    if (first) log_.error(std::string("Cannot listen for the sonar: ") + e.what());
    closeDriver();
    return false;
  }
}

void LiveSonar::closeDriver() {
  if (service_) service_->stop();  // joins the network thread: no callback runs after this
  driver_.reset();
  service_.reset();
}

void LiveSonar::synchronize(std::unique_lock<std::mutex>& lock) {
  if (!driver_->connected()) {
    if (linkUp_) log_.warning("Connection with the sonar lost, reconnecting.");
    linkUp_ = false;
    return;
  }
  if (!linkUp_) {
    linkUp_ = true;
    dirty_ = true;  // also after a reconnection: the sonar may have restarted
    log_.info("Connected to " + (description_.empty() ? std::string("the sonar") : description_) + ".");
  }

  const auto now = Clock::now();
  if (dirty_) {
    dirty_ = false;
    pending_ = true;
    requestTime_ = now;
    send(lock);
    return;
  }

  // Pings sent before the last command still have the old settings
  const bool pinged = pingTime_ > sendTime_;
  const std::vector<std::string> mismatch =
      running_ && pinged ? differences(requested_, reported_) : std::vector<std::string>{};

  if (pending_) {
    const bool confirmed = running_ ? (pinged && mismatch.empty()) : dummyTime_ > sendTime_;
    if (confirmed) {
      pending_ = false;
      return;
    }
    SonarSettings sameSound = reported_;
    sameSound.salinity = requested_.salinity;
    sameSound.soundSpeed = requested_.soundSpeed;
    const bool onlySound = !mismatch.empty() && differences(requested_, sameSound).empty();
    const Clock::duration timeout = std::max<Clock::duration>(
        onlySound ? Clock::duration(kSoundSpeedTimeout) : Clock::duration(kConfirmTimeout), 4 * pingInterval_);
    if (running_ && !mismatch.empty() && now - requestTime_ > timeout) {
      std::string text = "Not accepted by the sonar: ";
      for (std::size_t i = 0; i < mismatch.size(); ++i) text += (i ? ", " : "") + mismatch[i];
      log_.warning(text + ".");
      requested_ = reported_;
      pending_ = false;
      return;
    }
    if (now - sendTime_ > std::max<Clock::duration>(kResendPeriod, 2 * pingInterval_)) send(lock);
    return;
  }

  // Nothing pending: the sonar must still be in the wanted state (it may have restarted)
  if (now - sendTime_ < kResendPeriod) return;
  const bool pinging = pingTime_ > dummyTime_ && now - pingTime_ < pingTimeout();
  const bool dummies = dummyTime_ > pingTime_ && now - dummyTime_ < kPingTimeout;
  if ((running_ && dummies) || (!running_ && pinging) || !mismatch.empty()) dirty_ = true;
}

void LiveSonar::send(std::unique_lock<std::mutex>& lock) {
  const OculusSimpleFireMessage message = toFireMessage(requested_, !running_);
  sendTime_ = Clock::now();
  lock.unlock();
  try {
    driver_->send_ping_config(message);
  } catch (const std::exception& e) {  // the socket was closed meanwhile
    log_.warning(std::string("Command not sent: ") + e.what());
  }
  lock.lock();
}

void LiveSonar::standbyBeforeExit(std::unique_lock<std::mutex>& lock) {
  if (!driver_ || !driver_->connected()) return;
  running_ = false;
  bool confirmed = false;
  for (int attempt = 0; attempt < 4 && !confirmed && driver_->connected(); ++attempt) {
    send(lock);
    confirmed = wakeUp_.wait_for(lock, 500ms, [this] { return dummyTime_ > sendTime_; });
  }
  if (confirmed) {
    log_.info("The sonar is in standby.");
  } else {
    log_.warning("The sonar did not confirm the standby: it may still be pinging.");
  }
}

// ---------------------------------------------------------------------------------------------
// Network thread
// ---------------------------------------------------------------------------------------------

void LiveSonar::onPing(const oculus::Message& message) {
  // The driver reuses its buffer for the next message: this copy is the only heavy operation here
  const oculus::Message::ConstPtr copy = message.copy();
  if (copy->data().size() >= sizeof(OculusSimplePingResult)) {
    OculusSimplePingResult ping;  // the first fields are the same in both versions
    std::memcpy(&ping, copy->data().data(), sizeof(ping));
    double temperature = ping.temperature;
    if (copy->message_version() == 2 && copy->data().size() >= sizeof(OculusSimplePingResult2)) {
      OculusSimplePingResult2 ping2;
      std::memcpy(&ping2, copy->data().data(), sizeof(ping2));
      temperature = ping2.temperature;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto now = Clock::now();
    if (pingTime_ > dummyTime_) pingInterval_ = std::min<Clock::duration>(now - pingTime_, kMaxPingInterval);
    pingTime_ = now;
    reported_ = fromEcho(ping.fireMessage, requested_);
    checkTemperature(temperature);
  }
  onMessage_(copy);
}

void LiveSonar::onDummy() {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    dummyTime_ = Clock::now();
  }
  wakeUp_.notify_all();
}

void LiveSonar::onStatus(const OculusStatusMsg& status) {
  const std::lock_guard<std::mutex> lock(mutex_);
  const bool first = description_.empty();
  description_ = modelName(status.partNumber) + " at " + oculus::ip_to_string(status.ipAddr);
  const RangeLimits limits = limitsOf(status.partNumber);
  if (first || limits.low != limits_.low || limits.high != limits_.high) {
    limits_ = limits;
    const double range = requested_.range;
    requested_ = sanitized(requested_, limits_);
    if (requested_.range < range) log_.warning("Range reduced to the maximum of this sonar in this frequency mode.");
    dirty_ = true;
  }
  // While pinging the temperature comes with the pings
  if (Clock::now() - pingTime_ > pingTimeout()) checkTemperature(status.temperature6);
}

void LiveSonar::checkTemperature(double temperature) {
  temperature_ = temperature;
  hasTemperature_ = true;
  if (temperature >= options_.temperatureStop) {
    if (!overheated_) {
      log_.error("The sonar is too hot (" + degrees(temperature) + "): it goes to standby. Is it in the water?");
      overheated_ = true;
      running_ = false;  // the user must start it again
      dirty_ = true;
      wakeUp_.notify_all();
    }
  } else if (overheated_ && temperature < options_.temperatureStop - kTemperatureHysteresis) {
    overheated_ = false;
    log_.info("The sonar cooled down (" + degrees(temperature) + "): it can be started again.");
  }
  if (temperature >= options_.temperatureWarn && !warned_ && !overheated_) {
    log_.warning("The sonar is getting hot (" + degrees(temperature) + "). It stops at " +
                 degrees(options_.temperatureStop) + ".");
    warned_ = true;
  } else if (temperature < options_.temperatureWarn - kTemperatureHysteresis) {
    warned_ = false;
  }
}

}  // namespace oculus_app
