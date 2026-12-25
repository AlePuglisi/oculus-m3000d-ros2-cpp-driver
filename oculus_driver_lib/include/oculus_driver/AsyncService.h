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

/******************************************************************************
 * Alessandro Puglisi - RSM,LIRMM - 2026
 * Oculus M3000d Driver Update (C++, ROS2)
 * The AsyncService handles I/O functionalities with thread safety.
 * In this software it is used to handle the sonar usage asynchronously
******************************************************************************/

/**
 *  \file AsyncService.h
 *  \brief Runs a Boost.Asio io_service in its own thread.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _DEF_OCULUS_DRIVER_ASYNC_SERVICE_H_
#define _DEF_OCULUS_DRIVER_ASYNC_SERVICE_H_

#include <iostream>
#include <thread>
#include <memory>

#include <boost/asio.hpp>

namespace oculus {

/**
 *  \class AsyncService
 *  \brief Owns an io_service and runs it in a dedicated thread.
 *
 *  All the sonar network handlers (SonarClient, StatusListener, driver callbacks) run in this
 *  thread. A handler that throws is logged and run() is restarted, so an exception never escapes
 *  the thread (it would call std::terminate).
 */
class AsyncService
{
    public:

    using IoService    = boost::asio::io_service;     ///< Boost.Asio I/O service.
    using IoServicePtr = std::shared_ptr<IoService>;  ///< Shared I/O service.

    protected:
    
    IoServicePtr service_;    ///< The I/O service.
    std::thread  thread_;     ///< Thread running service_->run().
    bool         isRunning_;  ///< True between start() and stop().

    public:

    /** \brief Create the I/O service (not running). */
    AsyncService();
    /** \brief Stop the service and join the thread. */
    ~AsyncService();

    /** \brief I/O service to give to the sonar objects. \return service_. */
    IoServicePtr io_service();

    /** \brief Thread state. \return True if the thread is running. */
    bool is_running() const;
    /**
     *  \brief Start the thread running the I/O service (no-op if already running).
     *  \throws std::runtime_error if the thread cannot be started.
     */
    void start();
    /**
     *  \brief Stop the I/O service and join the thread (no-op if not running).
     *  \throws std::runtime_error if the thread is still joinable after join().
     */
    void stop();
};

} //namespace oculus

#endif //_DEF_OCULUS_DRIVER_ASYNC_SERVICE_H_
