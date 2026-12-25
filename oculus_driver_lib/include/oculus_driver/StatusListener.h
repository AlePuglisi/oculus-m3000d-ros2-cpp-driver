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
 *  \file StatusListener.h
 *  \brief Listener of the UDP status messages broadcast by Oculus sonars.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _DEF_OCULUS_DRIVER_STATUS_LISTENER_H_
#define _DEF_OCULUS_DRIVER_STATUS_LISTENER_H_

#include <iostream>

#include <boost/asio.hpp>

#include <oculus_driver/Oculus.h>
#include <oculus_driver/CallbackQueue.h>
#include <oculus_driver/Clock.h>

namespace oculus {

/**
 *  \class StatusListener
 *  \brief Receives the sonar status broadcasts (about 1 Hz) and calls the registered callbacks.
 *
 *  The socket uses SO_REUSEADDR, so several listeners (for example a respawning driver) can bind
 *  the port at the same time. The status gives the sonar IP address used to connect.
 */
class StatusListener
{
    public:

    using IoService    = boost::asio::io_service;               ///< Boost.Asio I/O service.
    using IoServicePtr = std::shared_ptr<IoService>;            ///< Shared I/O service.
    using Socket       = boost::asio::ip::udp::socket;          ///< UDP socket.
    using EndPoint     = boost::asio::ip::udp::endpoint;        ///< Listening address.
    using Callbacks    = CallbackQueue<const OculusStatusMsg&>; ///< Status callback queue.
    using CallbackT    = Callbacks::CallbackT;                  ///< Status callback.
    using CallbackId   = Callbacks::CallbackId;                 ///< Callback id.

    protected:

    Socket          socket_;     ///< UDP socket bound to the listening port.
    EndPoint        remote_;     ///< Listening address (any, listening port).
    OculusStatusMsg msg_;        ///< Reception buffer.
    Callbacks       callbacks_;  ///< Registered callbacks.
    Clock           clock_;      ///< Time since the last valid status.

    public:

    /**
     *  \brief Open and bind the UDP socket and start listening.
     *  \param[in] service I/O service running the handlers.
     *  \param[in] listeningPort UDP port of the status broadcasts.
     *  \throws std::runtime_error if the socket cannot be opened or bound.
     */
    StatusListener(const IoServicePtr& service, unsigned short listeningPort = 52102);
    
    /** \brief Add a callback called on every status. \param[in] callback Callback. \return Its id. */
    unsigned int add_callback(const std::function<void(const OculusStatusMsg&)>& callback);
    /** \brief Remove a callback. \param[in] index Id returned by add_callback(). \return True if it existed. */
    bool remove_callback(unsigned int index);
    /**
     *  \brief Call a callback once on the next status, blocking until then (5 s timeout).
     *  \param[in] callback Callback.
     *  \return True if called before the timeout.
     */
    bool on_next_status(const std::function<void(const OculusStatusMsg&)>& callback);

    /**
     *  \brief Time since the last valid status message.
     *  \tparam T Result type.
     *  \return Elapsed time [s].
     */
    template <typename T = float>
    T time_since_last_status() const { return clock_.now<T>(); }
    
    private:
    
    /** \brief Start receiving the next datagram. */
    void get_one_message();
    /**
     *  \brief Check the datagram size, call the callbacks and wait for the next one.
     *  \param[in] err Reception result (operation_aborted stops listening).
     *  \param[in] bytesReceived Datagram size [bytes].
     */
    void message_callback(const boost::system::error_code& err, std::size_t bytesReceived);
};

} //namespace oculus

#endif //_DEF_OCULUS_DRIVER_STATUS_LISTENER_H_
