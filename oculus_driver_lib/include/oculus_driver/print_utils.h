/******************************************************************************
 * oculus_driver driver library for Blueprint Subsea Oculus sonar.
 * Copyright (C) 2020 ENSTA-Bretagne
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *****************************************************************************/

/**
 *  \file print_utils.h
 *  \brief Text conversion of the Oculus protocol types (for logs and debugging).
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _DEF_OCULUS_DRIVER_PRINT_UTILS_H_
#define _DEF_OCULUS_DRIVER_PRINT_UTILS_H_

#include <iostream>
#include <sstream>

#include <oculus_driver/Oculus.h>

namespace oculus {

/**
 *  \brief IPv4 address as dotted text.
 *  \param[in] ip Address as received from the sonar (first byte in the least significant bits).
 *  \return For example "192.168.2.10".
 */
std::string ip_to_string(uint32_t ip);
/**
 *  \brief MAC address as text.
 *  \param[in] mac Pointer to the 6 address bytes.
 *  \return Hexadecimal bytes separated by ':' (not zero-padded), for example "0:11:a2:33:44:5".
 */
std::string mac_to_string(const uint8_t* mac);

/** \brief Name of a sample size. \param[in] dataType Sample size. \return Its name. */
std::string to_string(DataSizeType dataType);
/** \brief Name of a ping rate. \param[in] pingRate Ping rate. \return Its name. */
std::string to_string(PingRateType pingRate);
/** \brief Name of a sonar model. \param[in] partNumber Part number. \return Its name. */
std::string to_string(OculusPartNumberType partNumber);

/**
 *  \brief Field list of a message header.
 *  \param[in] msg Message.
 *  \param[in] prefix Text written before each field.
 *  \return Multi-line text.
 */
std::string to_string(const OculusMessageHeader& msg,      const std::string& prefix = "\n- ");
/** \copydoc to_string(const OculusMessageHeader&, const std::string&) */
std::string to_string(const OculusStatusMsg& msg,          const std::string& prefix = "\n- ");
/** \copydoc to_string(const OculusMessageHeader&, const std::string&) */
std::string to_string(const OculusSimpleFireMessage& msg,  const std::string& prefix = "\n- ");
/** \copydoc to_string(const OculusMessageHeader&, const std::string&) */
std::string to_string(const OculusSimplePingResult& msg,   const std::string& prefix = "\n- ");
/** \copydoc to_string(const OculusMessageHeader&, const std::string&) */
std::string to_string(const OculusSimpleFireMessage2& msg, const std::string& prefix = "\n- ");
/** \copydoc to_string(const OculusMessageHeader&, const std::string&) */
std::string to_string(const OculusSimplePingResult2& msg,  const std::string& prefix = "\n- ");

} //namespace oculus

/**
 *  \brief Write a protocol value or message as text (see oculus::to_string()).
 *  \param[in,out] os Output stream.
 *  \param[in] dataType Value to print.
 *  \return os.
 */
std::ostream& operator<<(std::ostream& os, DataSizeType dataType);
/** \brief Write a ping rate as text. \param[in,out] os Output stream. \param[in] pingRate Value. \return os. */
std::ostream& operator<<(std::ostream& os, PingRateType pingRate);
/** \brief Write a part number as text. \param[in,out] os Output stream. \param[in] partNumber Value. \return os. */
std::ostream& operator<<(std::ostream& os, OculusPartNumberType partNumber);

/** \brief Write a message as text. \param[in,out] os Output stream. \param[in] msg Message. \return os. */
std::ostream& operator<<(std::ostream& os, const OculusMessageHeader& msg);
/** \brief Write a message as text. \param[in,out] os Output stream. \param[in] msg Message. \return os. */
std::ostream& operator<<(std::ostream& os, const OculusStatusMsg& msg);
/** \brief Write a message as text. \param[in,out] os Output stream. \param[in] msg Message. \return os. */
std::ostream& operator<<(std::ostream& os, const OculusSimpleFireMessage& msg);
/** \brief Write a message as text. \param[in,out] os Output stream. \param[in] msg Message. \return os. */
std::ostream& operator<<(std::ostream& os, const OculusSimplePingResult& msg);
/** \brief Write a message as text. \param[in,out] os Output stream. \param[in] msg Message. \return os. */
std::ostream& operator<<(std::ostream& os, const OculusSimpleFireMessage2& msg);
/** \brief Write a message as text. \param[in,out] os Output stream. \param[in] msg Message. \return os. */
std::ostream& operator<<(std::ostream& os, const OculusSimplePingResult2& msg);

#endif //_DEF_OCULUS_DRIVER_PRINT_UTILS_H_
