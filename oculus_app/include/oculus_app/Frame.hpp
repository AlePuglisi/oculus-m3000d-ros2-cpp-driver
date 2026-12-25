// SPDX-License-Identifier: MIT
/**
 *  \file Frame.hpp
 *  \brief Processed picture handed to the user interface and to the recorder.
 */
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>

#include <opencv2/core.hpp>

#include "oculus_app/Ping.hpp"
#include "oculus_app/ViewGeometry.hpp"

namespace oculus_app {

/** \brief Result of the processing of one ping. Never modified once published. */
struct Frame {
  uint64_t index{0};      ///< Increases with each picture.
  bool newPing{false};    ///< False when the same ping was drawn again (display option changed).
  cv::Mat picture;        ///< CV_8UC3 (BGR) picture with the overlays, ready to be displayed.
  cv::Mat polar;          ///< CV_32FC1 polar image after the processing steps.
  PingPtr ping;           ///< Original ping.
  ViewGeometry geometry;  ///< Position of the sonar image in the picture.
  std::chrono::steady_clock::time_point time{};  ///< End of the processing.
  double processingMs{0.0};                      ///< Duration of the processing [ms].
};

using FramePtr = std::shared_ptr<const Frame>;  ///< Shared, read-only frame.

}  // namespace oculus_app
