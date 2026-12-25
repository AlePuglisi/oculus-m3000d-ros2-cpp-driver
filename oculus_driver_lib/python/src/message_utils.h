/**
 *  \file message_utils.h
 *  \brief Zero-copy memoryviews on message and ping data for the Python bindings.
 *
 *  The views point into the message buffer: they are valid as long as the message lives.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, as the rest of the oculus_driver library
 *             (Copyright (C) 2020 ENSTA-Bretagne); this file carries no notice of its own.
 */

#ifndef _DEF_OCULUS_DRIVER_PYBIND11_UTILS_H_
#define _DEF_OCULUS_DRIVER_PYBIND11_UTILS_H_

#include <pybind11/pybind11.h>
namespace py = pybind11;

#include <vector>

#include <oculus_driver/OculusMessage.h>

#include "oculus_message.h"

/**
 *  \brief 1D view on an array.
 *  \tparam T Element type.
 *  \param[in] size Number of elements.
 *  \param[in] data Array.
 *  \return Read/write memoryview (const is cast away).
 */
template <typename T>
inline py::memoryview make_memory_view(std::size_t size, const T* data)
{
    return py::memoryview::from_buffer(const_cast<T*>(data), {size}, {sizeof(T)});
}

/**
 *  \brief 2D row-major view on an array.
 *  \tparam T Element type.
 *  \param[in] width Number of columns.
 *  \param[in] height Number of rows.
 *  \param[in] data Array.
 *  \return Memoryview of shape (height, width).
 */
template <typename T>
inline py::memoryview make_memory_view(std::size_t width, std::size_t height, const T* data)
{
    return py::memoryview::from_buffer(const_cast<T*>(data), {height, width}, {sizeof(T)*width, sizeof(T)});
}

/** \brief 1D view on a vector. \tparam T Element type. \param[in] data Vector. \return Memoryview. */
template <typename T>
inline py::memoryview make_memory_view(const std::vector<T>& data)
{
    return make_memory_view(data.size(), data.data());
}

/** \brief View on the bytes of a message. \param[in] msg Message. \return 1D uint8 memoryview. */
inline py::memoryview make_memory_view(const oculus::Message& msg)
{
    return make_memory_view(msg.data());
}

/**
 *  \brief View on the raw ping image, gains included, one row per range.
 *  \param[in] msg Ping.
 *  \return Memoryview of shape (nRanges, row length in samples), or None for an unhandled sample size.
 */
inline py::memoryview make_raw_ping_data_view(const oculus::PingMessage& msg)
{
    auto width = msg.bearing_count();
    switch(msg.sample_size()) {
        case 1:
            if(msg.has_gains()) width += 4;
            return make_memory_view(width, msg.range_count(), msg.ping_data());
            break;
        case 2:
            if(msg.has_gains()) width += 2;
            return make_memory_view(width, msg.range_count(), (const uint16_t*)msg.ping_data());
            break;
        case 4:
            if(msg.has_gains()) width += 1;
            return make_memory_view(width, msg.range_count(), (const uint32_t*)msg.ping_data());
            break;
        default:
            std::cerr << "Unhandled sample_size ("
                      << 3*msg.sample_size() << "bits)." << std::endl;
            return py::none();
            break;
    }
}

/**
 *  \brief View on the per-range gains (the uint32 at the start of each row).
 *  \param[in] msg Ping.
 *  \return Memoryview of nRanges uint32, or None if the ping has no gains.
 */
inline py::memoryview make_gains_view(const oculus::PingMessage& msg)
{
    if(!msg.has_gains()) {
        return py::none();
    }

    auto step = msg.bearing_count()*msg.sample_size() + 4;
    return py::memoryview::from_buffer((uint32_t*)const_cast<uint8_t*>(msg.ping_data()),
                                       {msg.range_count()}, {step});
}

/**
 *  \brief View on the ping samples, gains skipped.
 *  \param[in] msg Ping.
 *  \return Memoryview of shape (nRanges, nBeams), or None for an unhandled sample size.
 */
inline py::memoryview make_ping_data_view(const oculus::PingMessage& msg)
{
    std::size_t step   = msg.sample_size()*msg.bearing_count();
    std::size_t offset = 0;
    if(msg.has_gains()) {
        step   += 4;
        offset  = 4;
    }
    switch(msg.sample_size()) {
        case 1:
            return py::memoryview::from_buffer(const_cast<uint8_t*>(msg.ping_data() + offset),
                                  {msg.range_count(), msg.bearing_count()},
                                  {step, sizeof(uint8_t)});
            break;
        case 2:
            return py::memoryview::from_buffer((uint16_t*)const_cast<uint8_t*>(msg.ping_data() + offset),
                                  {msg.range_count(), msg.bearing_count()},
                                  {step, sizeof(uint16_t)});
            break;
        case 4:
            return py::memoryview::from_buffer((uint32_t*)const_cast<uint8_t*>(msg.ping_data() + offset),
                                  {msg.range_count(), msg.bearing_count()},
                                  {step, sizeof(uint32_t)});
            break;
        default:
            std::cerr << "Unhandled sample_size ("
                      << 3*msg.sample_size() << "bits)." << std::endl;
            return py::none();
            break;
    }
}

#endif //_DEF_OCULUS_DRIVER_PYBIND11_UTILS_H_





