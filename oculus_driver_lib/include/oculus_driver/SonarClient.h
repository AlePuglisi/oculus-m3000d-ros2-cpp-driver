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
 *  \file SonarClient.h
 *  \brief Network connection to an Oculus sonar: discovery, TCP connection, message reception.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _OCULUS_DRIVER_SONAR_CLIENT_H_
#define _OCULUS_DRIVER_SONAR_CLIENT_H_

#include <atomic>
#include <iostream>
#include <iomanip>
#include <cstring>
#include <cmath>
#include <memory>
#include <mutex>
#include <thread>
#include <chrono>
#include <type_traits>

#include <boost/asio.hpp>

#include <oculus_driver/Oculus.h>
#include <oculus_driver/utils.h>
#include <oculus_driver/print_utils.h>
#include <oculus_driver/StatusListener.h>

#include <oculus_driver/OculusMessage.h>

namespace oculus {

/**
 *  \class SonarClient
 *  \brief Base class handling the network connection to an Oculus sonar.
 *
 *  It only handles the connection; use a subclass such as SonarDriver to control the sonar or
 *  receive data. Everything runs as asynchronous handlers of the shared io_service:
 *  -# a StatusListener waits for a UDP status broadcast (port 52102) and takes the sonar IP and
 *     device id from the first one (on_first_status());
 *  -# a TCP connection is opened to port 52100 (connect_callback()), then on_connect() is called;
 *  -# the reception loop reads a header (header_received_callback()), then its payload
 *     (data_received_callback()), and calls handle_message() for each complete message;
 *  -# a watchdog (checker_callback(), every checkerPeriod) marks the connection lost after 5 s
 *     without status (connected again when the statuses resume) and resets it after 10 s without message. Any connection or reception error
 *     also resets the connection, which restarts at step 1.
 *
 *  About concurrency on the socket: socket creation, destruction and read all happen in the
 *  io_service thread, and boost sockets can be read and written at the same time. Only a write
 *  concurrent with creation/destruction needs protection, so socketMutex_ is taken in send() and
 *  close_connection().
 */
class SonarClient
{
    public:

    using IoService    = boost::asio::io_service;          ///< Boost.Asio I/O service.
    using IoServicePtr = std::shared_ptr<IoService>;       ///< Shared I/O service.
    using Socket       = boost::asio::ip::tcp::socket;     ///< TCP socket to the sonar.
    using SocketPtr    = std::unique_ptr<Socket>;          ///< Owned socket (null when closed).
    using EndPoint     = boost::asio::ip::tcp::endpoint;   ///< Sonar address and port.
    using Duration     = boost::posix_time::time_duration; ///< Watchdog period.

    /** \brief State of the connection. */
    enum ConnectionState {
        Initializing,  ///< Constructed, nothing done yet.
        Attempt,       ///< Waiting for a status message, or connecting.
        Connected,     ///< TCP connection open, reception loop running.
        Lost           ///< No status for more than 5 s (the sonar left the network).
    };

    using TimeSource = Message::TimeSource;  ///< Clock of the message stamps.
    using TimePoint  = Message::TimePoint;   ///< Message stamp.

    protected:
    
    IoServicePtr       ioService_;        ///< I/O service running all the handlers.
    SocketPtr          socket_;           ///< TCP socket (null when not connected).
    EndPoint           remote_;           ///< Sonar address, from its status message.
    uint16_t           sonarId_;          ///< Sonar device id, from its status message.
    std::atomic<ConnectionState> connectionState_;  ///< Connection state (read by the threads calling send() and connected()).
    mutable std::mutex socketMutex_;      ///< Protects socket_ in send() and close_connection().

    Duration                     checkerPeriod_;  ///< Watchdog period.
    boost::asio::deadline_timer  checkerTimer_;   ///< Watchdog timer.
    Clock                        clock_;          ///< Time since the last complete message.
    
    StatusListener statusListener_;    ///< UDP status listener.
    unsigned int   statusCallbackId_;  ///< Id of the on_first_status() callback.

    Message::Ptr message_;  ///< Reception buffer (reused for every message).

    // helper stubs
    /**
     *  \brief Connection watchdog, re-armed every checkerPeriod_ whatever the connection state.
     *  \param[in] err Timer error (ignored).
     */
    void checker_callback(const boost::system::error_code& err);
    /**
     *  \brief Log a reception error (unused).
     *  \param[in] err Error code.
     */
    void check_reception(const boost::system::error_code& err);

    public:

    /**
     *  \brief Create the client, arm the watchdog and wait for the first status message.
     *  \param[in] ioService I/O service running the handlers (see AsyncService).
     *  \param[in] checkerPeriod Watchdog period.
     *  \throws std::runtime_error if the status UDP port cannot be opened or bound.
     */
    SonarClient(const IoServicePtr& ioService,
                const Duration& checkerPeriod = boost::posix_time::seconds(1));

    /**
     *  \brief Check that a header comes from the connected sonar.
     *  \param[in] header Received header.
     *  \return True if its oculusId is OCULUS_CHECK_ID and its source is the sonar.
     */
    bool is_valid(const OculusMessageHeader& header);
    /** \brief Connection state. \return True when connected. */
    bool connected() const;

    /**
     *  \brief Send bytes to the sonar (thread safe).
     *  \param[in] buffer Bytes to send.
     *  \return Number of bytes sent, 0 when not connected.
     */
    size_t send(const boost::asio::streambuf& buffer) const;

    // initialization states
    /** \brief Close the current connection and wait for a status message to reconnect. */
    void reset_connection();
    /** \brief Shut down, close and release the socket (pending handlers get operation_aborted). */
    void close_connection();
    /**
     *  \brief First status after a reset: store the sonar id and address and start connecting.
     *  \param[in] msg Status message.
     */
    void on_first_status(const OculusStatusMsg& msg);
    /**
     *  \brief End of the TCP connection attempt: start the reception loop, or reset on failure.
     *  \param[in] err Connection result.
     */
    void connect_callback(const boost::system::error_code& err);
    /** \brief Called after each successful connection (does nothing here). */
    virtual void on_connect();

    // main loop begin
    /** \brief Start reading the next message header. */
    void initiate_receive();
    /**
     *  \brief Header read: check it, then read the payload; on a bad header, read again.
     *  \param[in] err Read result (errors other than operation_aborted reset the connection).
     *  \param[in] receivedByteCount Bytes read.
     */
    void header_received_callback(const boost::system::error_code err,
                                  std::size_t receivedByteCount);
    /**
     *  \brief Payload read: reset the message clock, call handle_message() and read the next header.
     *  \param[in] err Read result (errors other than operation_aborted reset the connection).
     *  \param[in] receivedByteCount Bytes read.
     */
    void data_received_callback(const boost::system::error_code err,
                                std::size_t receivedByteCount);
    
    // This is called regardless of the content of the message.
    // To be reimplemented in a subclass (does nothing by default).
    /**
     *  \brief Called for every complete message, whatever its type (does nothing here).
     *  \param[in] msg Message; its buffer is reused for the next message.
     */
    virtual void handle_message(const Message::ConstPtr& msg);

    /**
     *  \brief Time since the last complete message (or since the connection).
     *  \tparam TimeT Result type.
     *  \return Elapsed time [s].
     */
    template <typename TimeT = float>
    TimeT time_since_last_message() const { return clock_.now<TimeT>(); }

    /** \brief Reception stamp of the last header. \return System clock time point. */
    TimePoint last_header_stamp() const { return message_->timestamp(); }
};

} //namespace oculus

#endif //_OCULUS_DRIVER_SONAR_CLIENT_H_
