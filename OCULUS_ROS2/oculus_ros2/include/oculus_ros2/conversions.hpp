/*
 * BSD 3-Clause License
 *
 * Copyright (c) 2022, ENSTA-Bretagne
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this
 *    list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/**
 *  \file oculus_ros2/conversions.hpp
 *  \brief Conversions from oculus_driver_lib messages to oculus_interfaces ROS messages.
 *
 *  One overloaded \c toMsg() per message type, plus two readers of the V2 ping metadata that keep
 *  the full (microsecond) resolution of the sonar ping start time (SON-01).
 *
 *  \author ENSTA Bretagne Robotics (original Oculus M1200d ROS 2 driver,
 *          https://github.com/godardma/oculus_ros2); adapted for the M3000d and the Barreleye
 *          payload by Alessandro Puglisi (2026)
 *
 *  \copyright BSD 3-Clause License, Copyright (c) 2022, ENSTA-Bretagne (full notice above).
 */

#ifndef OCULUS_ROS2__CONVERSIONS_HPP_
#define OCULUS_ROS2__CONVERSIONS_HPP_

#include <oculus_driver/Oculus.h>
#include <oculus_driver/OculusMessage.h>
#include <oculus_driver/SonarDriver.h>

#include <oculus_interfaces/msg/oculus_fire_config.hpp>
#include <oculus_interfaces/msg/oculus_header.hpp>
#include <oculus_interfaces/msg/oculus_ping.hpp>
#include <oculus_interfaces/msg/oculus_ping2.hpp>
#include <oculus_interfaces/msg/oculus_status.hpp>
#include <oculus_interfaces/msg/oculus_version_info.hpp>
#include <oculus_interfaces/msg/ping.hpp>
#include <oculus_interfaces/msg/oculus_fire_config2.hpp>
#include <rclcpp/rclcpp.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// #include <sensor_msgs/Image.h>

namespace oculus {

/**
 *  \brief Copy the V2 ping metadata (OculusSimplePingResult2) at the start of the message.
 *
 *  Read with memcpy: no alignment assumption on the byte buffer.
 *
 *  \param[in] ping Ping message from the driver.
 *  \param[out] out Metadata, valid only when the function returns true.
 *  \return False for a V1 or truncated message.
 */
inline bool pingMetadataV2(const oculus::PingMessage::ConstPtr& ping, OculusSimplePingResult2& out) {
  const std::vector<uint8_t>& d = ping->data();
  if (ping->header().msgVersion != 2 || d.size() < sizeof(OculusSimplePingResult2)) {
    return false;
  }
  std::memcpy(&out, d.data(), sizeof(OculusSimplePingResult2));
  return true;
}

/**
 *  \brief Ping start time in seconds since sonar power-up, at full (microsecond) resolution.
 *
 *  The driver accessor ping_firing_date() casts the V2 double to uint32, i.e. whole seconds
 *  (SON-01); this reads the raw message instead, so the installed driver library does not need
 *  to change.
 *
 *  \param[in] ping Ping message from the driver.
 *  \return The start time [s, sonar clock], or -1 when not available (V1 pings, invalid value).
 */
inline double pingStartTimeSeconds(const oculus::PingMessage::ConstPtr& ping) {
  OculusSimplePingResult2 meta;
  if (!pingMetadataV2(ping, meta) || !std::isfinite(meta.pingStartTime) || meta.pingStartTime < 0.0) {
    return -1.0;
  }
  return meta.pingStartTime;
}

/**
 *  \brief Convert a driver time point (system clock) to an rclcpp::Time.
 *  \param[in] stamp Driver time point.
 *  \return The same instant as rclcpp::Time.
 */
inline rclcpp::Time toMsg(const SonarDriver::TimePoint& stamp) {
  size_t nano = std::chrono::duration_cast<std::chrono::nanoseconds>(stamp.time_since_epoch()).count();
  size_t seconds = nano / 1000000000;
  return rclcpp::Time(seconds, nano - 1000000000 * seconds);
}

/**
 *  \brief Copy an Oculus message header.
 *  \param[out] msg ROS message.
 *  \param[in] header Header from the sonar.
 */
inline void toMsg(oculus_interfaces::msg::OculusHeader& msg, const OculusMessageHeader& header) {
  msg.oculus_id = header.oculusId;
  msg.src_device_id = header.srcDeviceId;
  msg.dst_device_id = header.dstDeviceId;
  msg.msg_id = header.msgId;
  msg.msg_version = header.msgVersion;
  msg.payload_size = header.payloadSize;
  msg.part_number = header.partNumber;
}

/**
 *  \brief Copy the firmware version information.
 *  \param[out] msg ROS message.
 *  \param[in] version Version block of a status message.
 */
inline void toMsg(oculus_interfaces::msg::OculusVersionInfo& msg, const OculusVersionInfo& version) {
  msg.firmware_version0 = version.firmwareVersion0;
  msg.firmware_date0 = version.firmwareDate0;
  msg.firmware_version1 = version.firmwareVersion1;
  msg.firmware_date1 = version.firmwareDate1;
  msg.firmware_version2 = version.firmwareVersion2;
  msg.firmware_date2 = version.firmwareDate2;
}

/**
 *  \brief Copy a status message (device, network, temperatures, pressure).
 *  \param[out] msg ROS message.
 *  \param[in] status Status message from the sonar.
 */
inline void toMsg(oculus_interfaces::msg::OculusStatus& msg, const OculusStatusMsg& status) {
  toMsg(msg.hdr, status.hdr);

  msg.device_id = status.deviceId;
  msg.device_type = status.deviceType;
  msg.part_number = status.partNumber;
  msg.status = status.status;

  toMsg(msg.version_info, status.versionInfo);

  msg.ip_addr = status.ipAddr;
  msg.ip_mask = status.ipMask;
  msg.connected_ip_addr = status.connectedIpAddr;

  msg.mac_addr0 = status.macAddr0;
  msg.mac_addr1 = status.macAddr1;
  msg.mac_addr2 = status.macAddr2;
  msg.mac_addr3 = status.macAddr3;
  msg.mac_addr4 = status.macAddr4;
  msg.mac_addr5 = status.macAddr5;

  msg.temperature0 = status.temperature0;
  msg.temperature1 = status.temperature1;
  msg.temperature2 = status.temperature2;
  msg.temperature3 = status.temperature3;
  msg.temperature4 = status.temperature4;
  msg.temperature5 = status.temperature5;
  msg.temperature6 = status.temperature6;
  msg.temperature7 = status.temperature7;
  msg.pressure = status.pressure;
}

/**
 *  \brief Copy a V1 fire configuration.
 *  \param[out] msg ROS message.
 *  \param[in] fireConfig Fire message (ping configuration).
 */
inline void toMsg(oculus_interfaces::msg::OculusFireConfig& msg, const OculusSimpleFireMessage& fireConfig) {
  toMsg(msg.head, fireConfig.head);

  msg.master_mode = fireConfig.masterMode;
  msg.ping_rate = fireConfig.pingRate;
  msg.network_speed = fireConfig.networkSpeed;
  msg.gamma_correction = fireConfig.gammaCorrection;
  msg.flags = fireConfig.flags;
  msg.range = fireConfig.range;
  msg.gain_percent = fireConfig.gainPercent;
  msg.speed_of_sound = fireConfig.speedOfSound;
  msg.salinity = fireConfig.salinity;
}

/**
 *  \brief Copy a V1 ping result header.
 *  \param[out] msg ROS message.
 *  \param[in] ping V1 ping result.
 */
inline void toMsg(oculus_interfaces::msg::OculusPing& msg, const OculusSimplePingResult& ping) {
  toMsg(msg.fire_message, ping.fireMessage);
  msg.ping_id = ping.pingId;
  msg.status = ping.status;
  msg.frequency = ping.frequency;
  msg.temperature = ping.temperature;
  msg.pressure = ping.pressure;
  msg.speed_of_sound_used = ping.speedOfSoundUsed;
  msg.ping_start_time = ping.pingStartTime;
  msg.data_size = ping.dataSize;
  msg.range_resolution = ping.rangeResolution;
  msg.n_ranges = ping.nRanges;
  msg.n_beams = ping.nBeams;
  msg.image_offset = ping.imageOffset;
  msg.image_size = ping.imageSize;
  msg.message_size = ping.messageSize;
}

/**
 *  \brief Fill the \c ping topic message: settings, bearings and ping data.
 *
 *  The header stamp is the host receive time; OculusSonarNode::publishPing overwrites it with the
 *  chosen stamp. ping_firing_date is rebuilt in microseconds from the V2 metadata (32 bits, wraps
 *  after ~71 min), as Ping.msg documents it.
 *
 *  \param[out] msg ROS message (frame_id is left to the caller).
 *  \param[in] ping Ping message from the driver.
 */
inline void toMsg(oculus_interfaces::msg::Ping& msg, const oculus::PingMessage::ConstPtr& ping) {
  msg.header.stamp = toMsg(ping->timestamp());

  msg.ping_id = ping->ping_index();
  msg.ping_firing_date = ping->ping_firing_date();
  msg.range = ping->range();
  msg.gain_percent = ping->gain_percent();
  msg.frequency = ping->frequency();
  msg.speed_of_sound_used = ping->speed_of_sound_used();
  msg.range_resolution = ping->range_resolution();
  msg.temperature = ping->temperature();
  msg.pressure = ping->pressure();
  msg.master_mode = ping->master_mode();
  msg.has_gains = ping->has_gains();
  msg.n_ranges = ping->range_count();
  msg.n_beams = ping->bearing_count();
  msg.step = ping->step();
  msg.sample_size = ping->sample_size();

  // Ping.msg documents ping_firing_date as the sonar clock in microseconds (32 bits, wraps after
  // ~71 min). For V2 pings the driver returns whole seconds: rebuild the microseconds instead.
  const double t_start = pingStartTimeSeconds(ping);
  if (t_start >= 0.0) {
    msg.ping_firing_date = static_cast<uint32_t>(static_cast<uint64_t>(std::llround(t_start * 1e6)) & 0xFFFFFFFFull);
  }

  msg.bearings.assign(ping->bearing_data(), ping->bearing_data() + ping->bearing_count());
  msg.ping_data = ping->data();
}

/**
 *  \brief Copy a V2 fire configuration (with the extended flags and reserved fields).
 *  \param[out] msg ROS message.
 *  \param[in] fireConfig V2 fire message.
 */
inline void toMsg(oculus_interfaces::msg::OculusFireConfig2& msg, const OculusSimpleFireMessage2& fireConfig) {
  toMsg(msg.head, fireConfig.head);

  msg.master_mode = fireConfig.masterMode;
  msg.ping_rate = fireConfig.pingRate;
  msg.network_speed = fireConfig.networkSpeed;
  msg.gamma_correction = fireConfig.gammaCorrection;
  msg.flags = fireConfig.flags;
  msg.range = fireConfig.range;
  msg.gain_percent = fireConfig.gainPercent;
  msg.speed_of_sound = fireConfig.speedOfSound;
  msg.salinity = fireConfig.salinity;
  msg.ext_flags = fireConfig.extFlags;
  for (std::size_t i = 0; i < msg.reserved0.size(); ++i) { msg.reserved0[i] = fireConfig.reserved0[i]; }
  msg.beacon_locator_frequency = fireConfig.beaconLocatorFrequency;
  for (std::size_t i = 0; i < msg.reserved1.size(); ++i) { msg.reserved1[i] = fireConfig.reserved1[i]; }
}

/**
 *  \brief Fill the \c oculus_ping topic message: all OculusSimplePingResult2 fields.
 *
 *  ping_start_time keeps the full resolution (SON-01). For a V1 ping the V2-only fields are
 *  zeroed and ping_start_time keeps the driver value.
 *
 *  \param[out] msg ROS message (frame_id is left to the caller).
 *  \param[in] ping Ping message from the driver.
 */
inline void toMsg(oculus_interfaces::msg::OculusPing2& msg, const oculus::PingMessage::ConstPtr& ping) {
  msg.header.stamp = toMsg(ping->timestamp());
  
  msg.ping_id = ping->ping_index();
  msg.frequency = ping->frequency();
  msg.temperature = ping->temperature();
  msg.pressure = ping->pressure();
  msg.heading = ping->heading();
  msg.pitch = ping->pitch();
  msg.roll = ping->roll();
  msg.speed_of_sound_used = ping->speed_of_sound_used();
  msg.data_size = ping->sample_size();
  msg.range_resolution = ping->range_resolution();
  msg.n_ranges = ping->range_count();
  msg.n_beams = ping->bearing_count();
  msg.image_offset = ping->ping_data_offset();
  msg.image_size = ping->ping_data_size();

  OculusSimplePingResult2 meta;
  if (pingMetadataV2(ping, meta)) {
    toMsg(msg.fire_message, meta.fireMessage);
    msg.status = meta.status;
    msg.ping_start_time = std::isfinite(meta.pingStartTime) ? meta.pingStartTime : 0.0;  // full resolution (SON-01)
    msg.spare0 = meta.spare0;
    msg.spare1 = meta.spare1;
    msg.spare2 = meta.spare2;
    msg.spare3 = meta.spare3;
    msg.message_size = meta.messageSize;
  } else {
    // V1 ping: no V2 metadata. ping_start_time keeps the driver value (unit undocumented for V1).
    msg.fire_message = oculus_interfaces::msg::OculusFireConfig2();
    msg.status = 0;
    msg.ping_start_time = ping->ping_firing_date();
    msg.spare0 = msg.spare1 = msg.spare2 = msg.spare3 = 0;
    msg.message_size = static_cast<uint32_t>(ping->data().size());
  }
}

}  // namespace oculus

#endif  // OCULUS_ROS2__CONVERSIONS_HPP_
