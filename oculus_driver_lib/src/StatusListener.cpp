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
 *  \file StatusListener.cpp
 *  \brief Implementation of oculus::StatusListener.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#include <oculus_driver/StatusListener.h>

#include <iostream>
#include <stdexcept>
#include <string>

namespace oculus {

using namespace std::placeholders;

StatusListener::StatusListener(const IoServicePtr& service,
                               unsigned short listeningPort) :
    socket_(*service),
    remote_(boost::asio::ip::address_v4::any(), listeningPort)
{
    boost::system::error_code err;
    socket_.open(boost::asio::ip::udp::v4(), err);
    if(err)
        throw std::runtime_error("oculus::StatusListener : error opening socket: " + err.message());

    // Status messages are broadcast: with SO_REUSEADDR every listener bound to the port receives
    // them, so a driver being restarted (respawn) can bind while the old process is exiting.
    socket_.set_option(boost::asio::socket_base::reuse_address(true), err);
    if(err)
        std::cerr << "oculus::StatusListener : SO_REUSEADDR failed: " << err.message() << std::endl;

    socket_.bind(remote_, err);   // error_code overload: the throwing one bypassed the check below
    if(err) {
        // Thrown from the node constructor: main() logs it and exits, launch respawn retries.
        throw std::runtime_error("oculus::StatusListener : cannot bind UDP port "
            + std::to_string(remote_.port()) + ": " + err.message()
            + " (is another program, e.g. ViewPoint, using it without SO_REUSEADDR?)");
    }

    std::cout << "oculus::StatusListener : listening to remote : " << remote_ << std::endl;
    this->get_one_message();
}

void StatusListener::get_one_message()
{
    socket_.async_receive(boost::asio::buffer(static_cast<void*>(&msg_), sizeof(msg_)),
                          std::bind(&StatusListener::message_callback, this, _1, _2));
}

unsigned int StatusListener::add_callback(
    const std::function<void(const OculusStatusMsg&)>& callback)
{
    return callbacks_.add_callback(callback);
}

bool StatusListener::remove_callback(unsigned int index)
{
    return callbacks_.remove_callback(index);
}

bool StatusListener::on_next_status(
    const std::function<void(const OculusStatusMsg&)>& callback)
{
    return callbacks_.add_single_shot(callback);
}


void StatusListener::message_callback(const boost::system::error_code& err,
                                      std::size_t bytesReceived)
{
    if(err) {
        if(err == boost::asio::error::operation_aborted) {
            return; // socket closed: shutting down, do not re-arm
        }
        std::cerr << "oculus::StatusListener::read_callback : status reception error: "
                  << err.message() << "\n";
        this->get_one_message();
        return;
    }

    if(bytesReceived != sizeof(OculusStatusMsg)) {
        std::cerr << "oculus::StatusListener::read_callback : not enough bytes.\n";
        this->get_one_message();
        return;
    }
    
    // we are clean here
    clock_.reset();
    //std::cout << msg_ << std::endl;
    callbacks_.call(msg_);
    this->get_one_message();
}

} //namespace oculus
