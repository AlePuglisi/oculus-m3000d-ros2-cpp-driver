// SPDX-License-Identifier: MIT
/**
 *  \file WorkerQueue.cpp
 *  \brief Implementation of oculus_app::WorkerQueue.
 */
#include "oculus_app/WorkerQueue.hpp"

namespace oculus_app {

WorkerQueue::WorkerQueue(std::size_t maxCost) : maxCost_(maxCost), thread_(&WorkerQueue::loop, this) {}

WorkerQueue::~WorkerQueue() {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    quit_ = true;
  }
  wakeUp_.notify_all();
  thread_.join();
}

bool WorkerQueue::post(std::function<void()> job, std::size_t cost) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (cost > 0 && cost_ + cost > maxCost_) return false;
    cost_ += cost;
    jobs_.push_back({std::move(job), cost});
  }
  wakeUp_.notify_one();
  return true;
}

void WorkerQueue::loop() {
  std::unique_lock<std::mutex> lock(mutex_);
  while (true) {
    wakeUp_.wait(lock, [this] { return quit_ || !jobs_.empty(); });
    if (jobs_.empty()) return;  // quit_ is set and nothing is left to do
    Job job = std::move(jobs_.front());
    jobs_.pop_front();
    lock.unlock();
    job.run();
    job.run = nullptr;  // release the data of the job before counting it as done
    lock.lock();
    cost_ -= job.cost;
  }
}

}  // namespace oculus_app
