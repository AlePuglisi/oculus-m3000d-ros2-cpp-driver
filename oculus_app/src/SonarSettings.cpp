// SPDX-License-Identifier: MIT
/**
 *  \file SonarSettings.cpp
 *  \brief Implementation of the sonar settings conversions.
 */
#include "oculus_app/SonarSettings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <oculus_driver/utils.h>

namespace oculus_app {
namespace {

// Bits of OculusSimpleFireMessage::flags
constexpr uint8_t kRangeInMeters = 0x01;
constexpr uint8_t k16Bits = 0x02;
constexpr uint8_t kSendGains = 0x04;
constexpr uint8_t kSimplePing = 0x08;
constexpr uint8_t kGainAssist = 0x10;
constexpr uint8_t k512Beams = 0x40;

double clampFinite(double value, double low, double high, double fallback) {
  return std::isfinite(value) ? std::clamp(value, low, std::max(low, high)) : fallback;
}

template <typename... Args>
std::string format(const char* pattern, Args... args) {
  char text[160];
  std::snprintf(text, sizeof(text), pattern, args...);
  return text;
}

}  // namespace

SonarSettings sanitized(SonarSettings s, const RangeLimits& limits) {
  const SonarSettings defaults;
  s.frequencyMode = s.frequencyMode == 1 ? 1 : 2;
  if (limits.forMode(s.frequencyMode) <= 0.0) s.frequencyMode = 3 - s.frequencyMode;  // single-frequency model
  s.range = clampFinite(s.range, kMinRange, limits.forMode(s.frequencyMode), defaults.range);
  s.gainPercent = clampFinite(s.gainPercent, 0.1, 100.0, defaults.gainPercent);
  s.gammaCorrection = std::clamp(s.gammaCorrection, 1, 255);
  s.pingRate = (s.pingRate >= 0 && s.pingRate <= 4) ? s.pingRate : defaults.pingRate;
  s.networkSpeed = std::clamp(s.networkSpeed, 0, 255);
  s.nbeams = s.nbeams == 0 ? 0 : 1;
  s.bitDepth = s.bitDepth == 8 ? 8 : 16;
  if (s.frequencyMode == 2) s.gainAssist = false;  // does not work at high frequency
  s.salinity = clampFinite(s.salinity, 0.0, 100.0, defaults.salinity);
  s.soundSpeed = clampFinite(s.soundSpeed, 1400.0, 1600.0, defaults.soundSpeed);
  return s;
}

OculusSimpleFireMessage toFireMessage(const SonarSettings& s, bool standby) {
  OculusSimpleFireMessage msg = oculus::default_ping_config();
  msg.masterMode = static_cast<uint8_t>(s.frequencyMode);
  msg.pingRate = standby ? pingRateStandby : static_cast<PingRateType>(s.pingRate);
  msg.networkSpeed = static_cast<uint8_t>(s.networkSpeed);
  msg.gammaCorrection = static_cast<uint8_t>(s.gammaCorrection);
  msg.flags = kRangeInMeters | kSendGains | kSimplePing;
  if (s.bitDepth == 16) msg.flags |= k16Bits;
  if (s.nbeams == 1) msg.flags |= k512Beams;
  if (s.gainAssist && s.frequencyMode == 1) msg.flags |= kGainAssist;
  msg.range = s.range;
  msg.gainPercent = s.gainPercent;
  msg.speedOfSound = s.useSalinity ? 0.0 : s.soundSpeed;
  msg.salinity = s.salinity;
  return msg;
}

SonarSettings fromEcho(const OculusSimpleFireMessage& echo, const SonarSettings& requested) {
  SonarSettings s = requested;  // pingRate, networkSpeed and useSalinity are not reported
  s.frequencyMode = echo.masterMode;
  s.range = echo.range;
  s.gainPercent = echo.masterMode == 2 ? (echo.gainPercent - 40.0) / 0.6 : echo.gainPercent;
  s.gammaCorrection = echo.gammaCorrection;
  s.bitDepth = (echo.flags & k16Bits) ? 16 : 8;
  s.nbeams = (echo.flags & k512Beams) ? 1 : 0;
  s.gainAssist = (echo.flags & kGainAssist) != 0;
  if (requested.useSalinity) {
    s.salinity = echo.salinity;
  } else {
    s.soundSpeed = echo.speedOfSound;
  }
  return s;
}

std::vector<std::string> differences(const SonarSettings& a, const SonarSettings& b) {
  std::vector<std::string> out;
  const auto differ = [](double x, double y, double tolerance) { return !(std::fabs(x - y) <= tolerance); };
  if (a.frequencyMode != b.frequencyMode)
    out.push_back(format("frequency mode %d (sonar: %d)", a.frequencyMode, b.frequencyMode));
  if (differ(a.range, b.range, 0.05)) out.push_back(format("range %.1f m (sonar: %.1f m)", a.range, b.range));
  if (differ(a.gainPercent, b.gainPercent, 0.2))
    out.push_back(format("gain %.1f %% (sonar: %.1f %%)", a.gainPercent, b.gainPercent));
  if (a.gammaCorrection != b.gammaCorrection)
    out.push_back(format("gamma %d (sonar: %d)", a.gammaCorrection, b.gammaCorrection));
  if (a.bitDepth != b.bitDepth) out.push_back(format("%d bits (sonar: %d bits)", a.bitDepth, b.bitDepth));
  if (a.nbeams != b.nbeams)
    out.push_back(format("%d beams (sonar: %d beams)", a.nbeams ? 512 : 256, b.nbeams ? 512 : 256));
  if (a.gainAssist != b.gainAssist)
    out.push_back(format("gain assist %s (sonar: %s)", a.gainAssist ? "on" : "off", b.gainAssist ? "on" : "off"));
  if (a.useSalinity) {
    if (differ(a.salinity, b.salinity, 0.1))
      out.push_back(format("salinity %.1f ppt (sonar: %.1f ppt)", a.salinity, b.salinity));
  } else if (differ(a.soundSpeed, b.soundSpeed, 0.1)) {
    out.push_back(format("sound speed %.1f m/s (sonar: %.1f m/s)", a.soundSpeed, b.soundSpeed));
  }
  return out;
}

double pingRateHz(int code) {
  switch (code) {
    case 0: return 10.0;
    case 1: return 15.0;
    case 2: return 40.0;
    case 3: return 5.0;
    case 4: return 2.0;
    default: return 0.0;
  }
}

}  // namespace oculus_app
