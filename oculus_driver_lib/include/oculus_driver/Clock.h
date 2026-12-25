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
 *  \file Clock.h
 *  \brief Small stopwatch on std::chrono::high_resolution_clock.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _DEF_OCULUS_DRIVER_CLOCK_H_
#define _DEF_OCULUS_DRIVER_CLOCK_H_

#include <iostream>
#include <chrono>

namespace oculus {

/** 
 *  \class Clock
 *  \brief Simple stopwatch, less verbose than std::chrono.
 */
class Clock
{
    protected:

    std::chrono::time_point<std::chrono::high_resolution_clock> t0_;  ///< Reference time.

    public:

    /** \brief Start the clock. */
    Clock() { this->reset(); }
    
    /** \brief Set the reference time to now. */
    void reset() { t0_ = std::chrono::high_resolution_clock::now(); }
    
    /**
     *  \brief Time elapsed since the last reset().
     *  \tparam T Result type.
     *  \return Elapsed time [s].
     */
    template<typename T = double>
    T now() const
    {
        return std::chrono::duration<T>(
            std::chrono::high_resolution_clock::now() - t0_).count();
    } 

    /**
     *  \brief Time elapsed since the last reset() or interval(), then reset.
     *  \tparam T Result type.
     *  \return Elapsed time [s].
     */
    template<typename T = double>
    T interval()
    {
        T res;
        auto t = std::chrono::high_resolution_clock::now();
        res = std::chrono::duration<T>(t - t0_).count();
        t0_ = t;

        return res;
    } 
};

} //namespace oculus

/**
 *  \brief Print the elapsed time of a clock, as "<seconds>s".
 *  \param[in,out] os Output stream.
 *  \param[in] clock Clock.
 *  \return os.
 */
inline std::ostream& operator<<(std::ostream& os, const oculus::Clock& clock)
{
    os << clock.now() << "s";
    return os;
}

#endif //_DEF_OCULUS_DRIVER_CLOCK_H_
