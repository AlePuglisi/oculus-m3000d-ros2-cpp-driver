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
 *  \file CallbackQueue.h
 *  \brief Thread-safe set of callbacks, with blocking single-shot callbacks.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _DEF_OCULUS_DRIVER_CALLBACK_QUEUE_H_
#define _DEF_OCULUS_DRIVER_CALLBACK_QUEUE_H_

#include <functional>
#include <unordered_map>
#include <mutex>
#include <condition_variable>
#include <chrono>

#include <thread>

namespace oculus {

/**
 *  \class CallbackQueue
 *  \brief Thread-safe set of callbacks called with the same arguments.
 *
 *  Regular callbacks stay until removed. Single-shot callbacks are called once, by the next
 *  call(), and their caller blocks until then. The call order is not guaranteed.
 *
 *  \tparam ArgTypes Argument types of the callbacks.
 */
template <class ...ArgTypes>
class CallbackQueue
{
    // Thread safe callback handler
    // /!\ call order not guarantied !

    public:

    /** \brief Exception for a single shot that was not called before its timeout. */
    struct TimeoutReached : public std::exception {
        /** \brief Exception message. \return "Timeout reached before callback call.". */
        const char* what() const throw() {
            return "Timeout reached before callback call.";
        }
    };

    using CallbackId    = unsigned int;                                   ///< Callback id.
    using CallbackT     = std::function<void(ArgTypes...)>;               ///< Callback type.
    using CallbackDict  = std::unordered_map<CallbackId, CallbackT>;      ///< Callbacks by id.

    // deleted functions to prevent copy
    CallbackQueue(const CallbackQueue&) = delete;             ///< Not copyable.
    CallbackQueue& operator=(const CallbackQueue&) = delete;  ///< Not copyable.

    protected:
    
    CallbackDict       callbacks_;  ///< Regular callbacks.
    mutable std::mutex mutex_;      ///< Protects callbacks_.

    CallbackDict            singleShots_;   ///< Pending single-shot callbacks.
    std::mutex              sShotsMutex_;   ///< Protects the single-shot state.
    std::condition_variable sShotsCv_;      ///< Wakes the threads waiting in add_single_shot().
    bool                    sShotsCalled_;  ///< Set by call() once the single shots ran.

    public:

    /** \brief Empty queue. */
    CallbackQueue() {}

    /**
     *  \brief Add a regular callback.
     *  \param[in] callback Callback.
     *  \return Its id (the smallest free id from the current size).
     */
    CallbackId add_callback(const CallbackT& callback);
    /**
     *  \brief Remove a regular callback.
     *  \param[in] index Id returned by add_callback().
     *  \return True if it existed.
     */
    bool remove_callback(CallbackId index);
    
    /**
     *  \brief Register a callback for the next call() and block until it runs.
     *  \param[in] callback Callback.
     *  \param[in] timeoutMillis Timeout [ms]; negative waits forever.
     *  \return True if the callback ran before the timeout.
     *  \note On timeout the callback is removed: it never runs after this function returned, so
     *        it may capture variables of the caller's stack by reference.
     */
    bool add_single_shot(const CallbackT& callback, int64_t timeoutMillis = 5000);

    /**
     *  \brief Call every regular callback, then the pending single shots, and wake their waiters.
     *
     *  The regular callbacks are copied first, so they can add or remove callbacks.
     *  \param[in] args Arguments given to every callback.
     */
    void call(ArgTypes... args);
};

template <class ...ArgTypes>
typename CallbackQueue<ArgTypes...>::CallbackId 
CallbackQueue<ArgTypes...>::add_callback(const CallbackT& callback)
{
    const std::lock_guard<std::mutex> lock(mutex_); // will release mutex when out of scope

    // finding index value not already used
    CallbackId newId = callbacks_.size();
    for(; callbacks_.find(newId) != callbacks_.end(); newId++);

    callbacks_[newId] = callback;
    return newId;
}

template <class ...ArgTypes>
bool CallbackQueue<ArgTypes...>::remove_callback(CallbackId index)
{
    const std::lock_guard<std::mutex> lock(mutex_); // will release mutex when out of scope
    return callbacks_.erase(index) > 0;
}

template <class ...ArgTypes>
bool CallbackQueue<ArgTypes...>::add_single_shot(const CallbackT& callback,
                                                 int64_t timeoutMillis)
{
    std::unique_lock<std::mutex> lock(sShotsMutex_);
    // Using a single boolean to check for spurious wake up for all threads
    // works because the lock is reaquired before sShotsCv_.wait exists.
    // Therefore, the sShotsMutex_ won't be available, i.e. sShotsCalled will
    // retain its value until all already registered singleShots_ callbacks are
    // returned.
    sShotsCalled_ = false;

    CallbackId callbackId = singleShots_.size();
    for(; singleShots_.find(callbackId) != singleShots_.end(); callbackId++);
    singleShots_[callbackId] = callback;
    
    if(timeoutMillis < 0) {
        // infinite wait
        sShotsCv_.wait(lock, [&]{return sShotsCalled_; });
    }
    else {
        // Waiting with a timeout (returns false if timeout reached).
        if(!sShotsCv_.wait_for(lock, std::chrono::milliseconds(timeoutMillis),
                               [&]{return sShotsCalled_; })) {
            // The lock is held again here. Without this the callback would run on a later call(),
            // after the caller's stack frame (often captured by reference) is gone.
            singleShots_.erase(callbackId);
            return false;
        }
    }
    
    return sShotsCalled_;
}

template <class ...ArgTypes>
void CallbackQueue<ArgTypes...>::call(ArgTypes... args)
{
    CallbackDict callbacks;
    
    {
        // Copying callbacks first allows to release the mutex while callbacks
        // are called. This allows callbacks to modify this object (
        // adding/removing callbacks...)  without creating deadlocks.
        const std::lock_guard<std::mutex> lock(mutex_); // will release mutex when out of scope
        callbacks = callbacks_;
    }
    
    // calling regular callbacks
    for(auto& item : callbacks) {
        item.second(args...);
    }

    // calling single shots
    {
        std::unique_lock<std::mutex> lock(sShotsMutex_);
        for(auto& item : singleShots_) {
            item.second(args...);
        }
        singleShots_.clear();
        sShotsCalled_ = true;
    }

    sShotsCv_.notify_all();
}

} //namespace oculus

#endif //_DEF_OCULUS_DRIVER_CALLBACK_QUEUE_H_
