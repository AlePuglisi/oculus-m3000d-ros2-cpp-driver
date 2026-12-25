// SPDX-License-Identifier: MIT
/**
 *  \file check.hpp
 *  \brief Minimal test helpers.
 */
#pragma once

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <thread>

#include <opencv2/core/utility.hpp>

inline int failures = 0;

#define CHECK(condition)                                                                  \
  do {                                                                                    \
    if (!(condition)) {                                                                   \
      ++failures;                                                                         \
      std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " << #condition << std::endl; \
    }                                                                                     \
  } while (false)

/** Stop the test when the rest of it cannot run without this condition. */
#define REQUIRE(condition)  \
  do {                      \
    const bool ok = (condition); \
    if (!ok) std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " << #condition << std::endl, ++failures; \
    if (!ok) return;        \
  } while (false)

#define CHECK_NEAR(value, expected, tolerance)                                                              \
  do {                                                                                                      \
    const double v = (value), e = (expected);                                                               \
    if (!(std::fabs(v - e) <= (tolerance))) {                                                               \
      ++failures;                                                                                           \
      std::cerr << __FILE__ << ":" << __LINE__ << ": " << #value << " = " << v << ", expected " << e << std::endl; \
    }                                                                                                       \
  } while (false)

/** \brief Wait until a condition is true. \return False after the timeout. */
inline bool waitFor(const std::function<bool()>& condition, double seconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  while (std::chrono::steady_clock::now() < end) {
    if (condition()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return condition();
}

/**
 *  \brief With OCULUS_TEST_NO_POOL set, OpenCV works without its own threads. The thread sanitizer does
 *         not understand them and would report false errors.
 */
inline void setUpThreads() {
  if (std::getenv("OCULUS_TEST_NO_POOL")) cv::setNumThreads(0);
}

inline int report(const char* name) {
  std::cout << name << ": " << (failures ? "FAILED" : "passed") << std::endl;
  return failures ? 1 : 0;
}
