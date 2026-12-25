// SPDX-License-Identifier: MIT
/**
 *  \file Ping.cpp
 *  \brief Decoding of the ping messages.
 */
#include "oculus_app/Ping.hpp"

#include <cmath>
#include <cstring>

namespace oculus_app {
namespace {

static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "The samples of the sonar are little-endian");

/** \brief Copy a wire structure from the start of a message, if the message is long enough. */
template <typename T>
bool readStruct(const std::vector<uint8_t>& data, T& out) {
  if (data.size() < sizeof(T)) return false;
  std::memcpy(&out, data.data(), sizeof(T));
  return true;
}

/** \brief Fields with the same name in both versions of the message. */
template <typename T>
void copyCommon(const T& m, Ping& ping) {
  ping.id = m.pingId;
  ping.range = m.fireMessage.range;
  ping.rangeResolution = m.rangeResolution;
  ping.frequencyMode = m.fireMessage.masterMode;
  ping.frequency = m.frequency;
  ping.gainPercent = m.fireMessage.gainPercent;
  ping.soundSpeed = m.speedOfSoundUsed;
  ping.temperature = m.temperature;
  ping.pressure = m.pressure;
}

/** \brief Position of the image in the message. */
struct Layout {
  std::size_t rows, beams, bearingOffset, imageOffset, imageSize;
};

template <typename T>
Layout layoutOf(const T& m) {
  return {m.nRanges, m.nBeams, sizeof(T), m.imageOffset, m.imageSize};
}

}  // namespace

PingPtr decodePing(const oculus::Message& message, std::string& error) {
  const std::vector<uint8_t>& data = message.data();
  OculusMessageHeader header;
  if (!readStruct(data, header) || !oculus::header_valid(header)) {
    error = "not an Oculus message";
    return nullptr;
  }
  if (header.msgId != messageSimplePingResult) {
    error = "not a ping result";
    return nullptr;
  }

  auto ping = std::make_shared<Ping>();
  Layout layout{};
  if (header.msgVersion == 2) {
    OculusSimplePingResult2 m;
    if (!readStruct(data, m)) {
      error = "truncated ping header";
      return nullptr;
    }
    copyCommon(m, *ping);
    ping->sonarTime = m.pingStartTime;
    ping->heading = m.heading;
    ping->pitch = m.pitch;
    ping->roll = m.roll;
    layout = layoutOf(m);
  } else {
    OculusSimplePingResult m;
    if (!readStruct(data, m)) {
      error = "truncated ping header";
      return nullptr;
    }
    copyCommon(m, *ping);
    ping->sonarTime = m.pingStartTime;
    layout = layoutOf(m);
  }

  if (layout.rows < 2 || layout.beams < 2 || !(ping->rangeResolution > 0.0) || !std::isfinite(ping->rangeResolution)) {
    error = "empty image";
    return nullptr;
  }
  if (layout.bearingOffset + 2 * layout.beams > data.size() || layout.imageOffset > data.size() ||
      layout.imageSize > data.size() - layout.imageOffset || layout.imageSize % layout.rows != 0) {
    error = "image sizes do not match the message";
    return nullptr;
  }

  // The number of bytes per row tells the sample size and whether the row starts with its gain.
  // dataSize and the flags are not used: they are not reliable in version 2.
  const std::size_t step = layout.imageSize / layout.rows;
  std::size_t gainBytes = 0;
  int type = -1;
  if (step == layout.beams || step == layout.beams + 4) {
    type = CV_8UC1;
    gainBytes = step - layout.beams;
  } else if (step == 2 * layout.beams || step == 2 * layout.beams + 4) {
    type = CV_16UC1;
    gainBytes = step - 2 * layout.beams;
  } else {
    error = "unsupported sample size (" + std::to_string(step) + " bytes for " + std::to_string(layout.beams) + " beams)";
    return nullptr;
  }

  ping->stamp = message.timestamp();
  ping->messageBytes = data.size();

  ping->bearings.resize(layout.beams);
  for (std::size_t i = 0; i < layout.beams; ++i) {
    int16_t bearing;
    std::memcpy(&bearing, data.data() + layout.bearingOffset + 2 * i, sizeof(bearing));
    ping->bearings[i] = static_cast<float>(bearing * 0.01 * CV_PI / 180.0);
  }

  ping->raw.create(static_cast<int>(layout.rows), static_cast<int>(layout.beams), type);
  if (gainBytes) ping->rowGains.resize(layout.rows);
  const uint8_t* source = data.data() + layout.imageOffset;
  for (std::size_t row = 0; row < layout.rows; ++row, source += step) {
    if (gainBytes) std::memcpy(&ping->rowGains[row], source, sizeof(uint32_t));
    std::memcpy(ping->raw.ptr(static_cast<int>(row)), source + gainBytes, step - gainBytes);
  }
  return ping;
}

}  // namespace oculus_app
