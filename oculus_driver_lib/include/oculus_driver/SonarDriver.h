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
 *  \file SonarDriver.h
 *  \brief High-level Oculus sonar driver: fire configuration, standby and message callbacks.
 *
 *  Typical use (see OculusSonarNode in oculus_ros2):
 *  \code{.cpp}
 *  oculus::AsyncService service;
 *  oculus::SonarDriver sonar(service.io_service());
 *  sonar.add_ping_callback([](const oculus::PingMessage::ConstPtr ping) { ... });
 *  service.start();                                   // runs the network I/O in a thread
 *  auto feedback = sonar.request_ping_config(config); // blocks until confirmed (or not)
 *  \endcode
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _DEF_OCULUS_DRIVER_SONAR_DRIVER_H_
#define _DEF_OCULUS_DRIVER_SONAR_DRIVER_H_

#include <oculus_driver/Oculus.h>
#include <oculus_driver/utils.h>
#include <oculus_driver/print_utils.h>
#include <oculus_driver/CallbackQueue.h>
#include <oculus_driver/SonarClient.h>

/**
 *  \namespace oculus
 *  \brief Oculus sonar driver library (oculus_driver): network client and driver, protocol
 *         messages, ping helpers, recorder and file reader.
 */
namespace oculus {

/**
 *  \class SonarDriver
 *  \brief Controls an Oculus sonar and dispatches its messages to callbacks.
 *
 *  Adds to SonarClient the fire configuration (send, request with confirmation, standby/resume)
 *  and callback queues per message type. Every callback runs in the io_service thread (see
 *  AsyncService): keep them short and never block in them.
 *
 *  The sonar does not echo \c pingRate and \c networkSpeed in its ping results, so the driver
 *  keeps the last requested values (lastConfig_) and sends them again on standby(), resume() and
 *  reconnection (on_connect()).
 */
class SonarDriver : public SonarClient
{
    public:

    using Duration     = SonarClient::Duration;  ///< Watchdog period type.

    using IoService    = boost::asio::io_service;     ///< Boost.Asio I/O service.
    using IoServicePtr = std::shared_ptr<IoService>;  ///< Shared I/O service.

    using PingConfig    = OculusSimpleFireMessage;  ///< Fire configuration sent to the sonar.
    using PingResult    = OculusSimplePingResult;   ///< Ping result header (version 1).

    using MessageCallback = std::function<void(const Message::ConstPtr&)>;     ///< Any message.
    using StatusCallback  = std::function<void(const OculusStatusMsg&)>;       ///< Status broadcast.
    using PingCallback    = std::function<void(const PingMessage::ConstPtr)>;  ///< Ping result.
    using DummyCallback   = std::function<void(const OculusMessageHeader&)>;   ///< Standby keep-alive.
    using ConfigCallback  = std::function<void(const PingConfig&, const PingConfig&)>;  ///< Configuration change (previous, new).

    using TimeSource = SonarClient::TimeSource;  ///< Clock of the message stamps.
    using TimePoint  = typename std::invoke_result<decltype(&TimeSource::now)>::type;  ///< Message stamp.

    protected:

    PingConfig lastConfig_;    ///< Last known configuration (from the pings, plus the requested pingRate and networkSpeed).
    uint8_t    lastPingRate_;  ///< Last ping rate other than standby, restored by resume().
    /// Protects lastConfig_ and lastPingRate_: written by the io_service thread (handle_message)
    /// and by the threads sending a configuration. Never held during a send or a callback.
    mutable std::mutex configMutex_;

    // message callbacks will be called on every received message.
    // config callbacks will be called on (detectable) configuration changes.
    CallbackQueue<const Message::ConstPtr&>             messageCallbacks_;  ///< Called on every message.
    CallbackQueue<const PingMessage::ConstPtr>          pingCallbacks_;     ///< Called on ping results.
    CallbackQueue<const OculusMessageHeader&>           dummyCallbacks_;    ///< Called on dummy (standby) messages.
    CallbackQueue<const PingConfig&, const PingConfig&> configCallbacks_;   ///< Called on configuration changes.

    public:

    /**
     *  \brief Create the driver; the connection starts once the io_service runs.
     *  \param[in] service I/O service shared with the client (run it with AsyncService).
     *  \param[in] checkerPeriod Period of the connection watchdog.
     */
    SonarDriver(const IoServicePtr& service,
                const Duration& checkerPeriod = boost::posix_time::seconds(1));

    /**
     *  \brief Send a fire configuration without waiting for a confirmation.
     *
     *  The header is filled here. \c pingRate and \c networkSpeed are stored in lastConfig_
     *  because the sonar does not echo them.
     *  \param[in] config Configuration to send (the header is overwritten).
     *  \return True if the whole message was sent (false when not connected).
     */
    bool send_ping_config(PingConfig config);
    /**
     *  \brief Wait for the next message and return the configuration it reports.
     *  \return lastConfig_ with the header of that message.
     *  \throws CallbackQueue::TimeoutReached if no message arrives within 5 s.
     */
    PingConfig current_ping_config();
    /**
     *  \brief Send a configuration and wait until the sonar confirms it.
     *
     *  The gains flag (bit 2) is forced. Retries up to 30 times and for at most 10 s; blocks the
     *  caller meanwhile.
     *  \param[in] request Requested configuration.
     *  \return The configuration reported by the sonar, or the request with
     *          <tt>head.msgId = 0</tt> when it was not confirmed (the caller must reject it).
     */
    PingConfig request_ping_config(PingConfig request);
    /**
     *  \brief Last known configuration, without waiting.
     *  \return lastConfig_.
     */
    PingConfig last_ping_config() const;

    // Stanby mode (saves current ping rate and set it to 0 on the sonar
    /** \brief Stop pinging (ping rate standby); the last ping rate is kept for resume(). */
    void standby();
    /** \brief Resume pinging at the last ping rate other than standby. */
    void resume();
    
    /** \brief Called on every (re)connection: sends lastConfig_ so the sonar fires right away. */
    virtual void on_connect();
    /**
     *  \brief Update lastConfig_ from a message and call the matching callbacks.
     *
     *  Config callbacks run first if the configuration changed, then the message callbacks, then
     *  the ping or dummy callbacks. In master mode 2 the echoed gain is rescaled from the sonar's
     *  40-100 % back to 0-100 %.
     *  \param[in] message Complete message received from the sonar.
     */
    virtual void handle_message(const Message::ConstPtr& message);

    /////////////////////////////////////////////
    // All remaining member function are related to callbacks and are merely
    // helpers to add callbacks.

    /** \brief Add a callback called on every message. \param[in] callback Callback. \return Its id. */
    unsigned int add_message_callback(const MessageCallback& callback);
    /** \brief Add a callback called on every status broadcast. \param[in] callback Callback. \return Its id. */
    unsigned int add_status_callback (const StatusCallback&  callback);
    /** \brief Add a callback called on every ping. \param[in] callback Callback. \return Its id. */
    unsigned int add_ping_callback   (const PingCallback&    callback);
    /** \brief Add a callback called on every dummy message. \param[in] callback Callback. \return Its id. */
    unsigned int add_dummy_callback  (const DummyCallback&   callback);
    /** \brief Add a callback called on configuration changes. \param[in] callback Callback. \return Its id. */
    unsigned int add_config_callback (const ConfigCallback&  callback);

    /** \brief Remove a message callback. \param[in] callbackId Id returned when adding it. \return True if it existed. */
    bool remove_message_callback(unsigned int callbackId);
    /** \brief Remove a status callback. \param[in] callbackId Id returned when adding it. \return True if it existed. */
    bool remove_status_callback (unsigned int callbackId);
    /** \brief Remove a ping callback. \param[in] callbackId Id returned when adding it. \return True if it existed. */
    bool remove_ping_callback   (unsigned int callbackId);
    /** \brief Remove a dummy callback. \param[in] callbackId Id returned when adding it. \return True if it existed. */
    bool remove_dummy_callback  (unsigned int callbackId);

    // these are synchronous function which will wait for the next message
    /**
     *  \brief Block until the next message (for example to wait for the sonar to be ready).
     *  \return True if a message arrived before the 5 s timeout.
     */
    bool wait_next_message();
    /**
     *  \brief Call a callback once, on the next message, and block until then (5 s timeout).
     *  \param[in] callback Callback.
     *  \return True if it was called before the timeout.
     *  \note On timeout the callback is removed and never runs (see CallbackQueue::add_single_shot()).
     */
    bool on_next_message(const MessageCallback& callback);
    /** \brief Same as on_next_message() for the next status. \param[in] callback Callback. \return True if called before the timeout. */
    bool on_next_status (const StatusCallback&  callback);
    /** \brief Same as on_next_message() for the next ping. \param[in] callback Callback. \return True if called before the timeout. */
    bool on_next_ping   (const PingCallback&    callback);
    /** \brief Same as on_next_message() for the next dummy message. \param[in] callback Callback. \return True if called before the timeout. */
    bool on_next_dummy  (const DummyCallback&   callback);
};

} //namespace oculus

#endif //_DEF_OCULUS_DRIVER_SONAR_DRIVER_H_


