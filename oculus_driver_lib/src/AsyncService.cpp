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
 *  \file AsyncService.cpp
 *  \brief Implementation of oculus::AsyncService.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#include <oculus_driver/AsyncService.h>

#include <exception>
#include <iostream>

namespace oculus {

AsyncService::AsyncService() :
    service_(std::make_unique<IoService>()),
    isRunning_(false)
{}

AsyncService::~AsyncService()
{
    this->stop();
}

AsyncService::IoServicePtr AsyncService::io_service()
{
    return service_;
}

bool AsyncService::is_running() const
{
    return isRunning_;
}

void AsyncService::start()
{
    if(this->is_running()) return;
    std::cout << "starting" << std::endl;

    if(service_->stopped())
        service_->reset();

    // run() is restarted after a handler throws: an exception escaping a std::thread would call
    // std::terminate and kill the node. It is logged; stop() still ends the loop normally.
    thread_ = std::thread([service = service_]() {
        for(;;) {
            try {
                service->run();
                return;
            }
            catch(const std::exception& e) {
                std::cerr << "oculus::AsyncService : handler threw: " << e.what()
                          << " (io service continues)" << std::endl;
            }
            catch(...) {
                std::cerr << "oculus::AsyncService : handler threw an unknown exception"
                          << " (io service continues)" << std::endl;
            }
        }
    });
    if(!thread_.joinable())
        throw std::runtime_error("Failed to start AsyncService");

    isRunning_ = true;
}

void AsyncService::stop()
{
    if(!this->is_running()) return;

    std::cout << "stopping" << std::endl;
    
    service_->stop();
    thread_.join();
    if(thread_.joinable())
        throw std::runtime_error("Failed to stop AsyncService");

    isRunning_ = false;

    std::cout << "stopped" << std::endl;
}

} //namespace oculus
