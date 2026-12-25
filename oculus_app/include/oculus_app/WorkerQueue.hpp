// SPDX-License-Identifier: MIT
/**
 *  \file WorkerQueue.hpp
 *  \brief Thread that runs jobs in order, with a limit on the waiting ones.
 */
#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace oculus_app {

/**
 *  \class WorkerQueue
 *  \brief Moves slow work (disk, video encoding) out of the caller's thread.
 *
 *  post() never waits: when the waiting jobs exceed the limit, the new one is refused. The
 *  destructor runs the jobs still waiting, so a file is always completed.
 */
class WorkerQueue {
public:
  /** \param[in] maxCost Limit on the total cost of the waiting jobs (for example bytes). */
  explicit WorkerQueue(std::size_t maxCost);
  ~WorkerQueue();
  WorkerQueue(const WorkerQueue&) = delete;
  WorkerQueue& operator=(const WorkerQueue&) = delete;

  /**
   *  \brief Add a job.
   *  \param[in] job Function to run in the worker thread. It must not throw.
   *  \param[in] cost Its cost; 0 for a job that is never refused.
   *  \return False if the job was refused.
   */
  bool post(std::function<void()> job, std::size_t cost = 0);

private:
  struct Job {
    std::function<void()> run;
    std::size_t cost;
  };
  void loop();

  const std::size_t maxCost_;       ///< Limit on the waiting jobs.
  std::mutex mutex_;                ///< Protects the members below.
  std::condition_variable wakeUp_;  ///< Wakes the thread.
  std::deque<Job> jobs_;            ///< Waiting jobs.
  std::size_t cost_{0};             ///< Total cost of the waiting jobs.
  bool quit_{false};                ///< End once the queue is empty.
  std::thread thread_;              ///< Runs loop().
};

}  // namespace oculus_app
