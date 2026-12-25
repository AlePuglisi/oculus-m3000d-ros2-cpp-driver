// SPDX-License-Identifier: MIT
/**
 *  \file ImageProjector.hpp
 *  \brief Fast conversion of the polar image to the displayed view.
 */
#pragma once

#include <vector>

#include <opencv2/core.hpp>

#include "oculus_app/Ping.hpp"
#include "oculus_app/ViewGeometry.hpp"

namespace oculus_app {

/** \brief Layout asked by the user. */
struct ProjectionOptions {
  cv::Size canvas{1200, 900};  ///< Size of the picture [pixels].
  bool polar{false};           ///< Polar view instead of the fan.
  bool mirror{false};          ///< Swap left and right.
  bool rangeDown{false};       ///< The range increases downwards.
};

/**
 *  \class ImageProjector
 *  \brief Interpolates the polar image at each pixel of the view.
 *
 *  The source position of each pixel is computed once and kept: it changes only with the view size,
 *  the range or the beams. Each ping then costs a single cv::remap(). The beams are not evenly
 *  spaced, so the real angle of each one is used.
 */
class ImageProjector {
public:
  /**
   *  \brief Prepare the conversion; does nothing if nothing changed.
   *  \param[in] ping Ping to display.
   *  \param[in] options Layout.
   */
  void update(const Ping& ping, const ProjectionOptions& options);
  /**
   *  \brief Convert one image; update() must be called before.
   *  \param[in] polar CV_32FC1 polar image.
   *  \param[out] view CV_32FC1 image with the size of <tt>geometry().roi</tt>; 0 outside the fan.
   */
  void project(const cv::Mat& polar, cv::Mat& view);

  /** \return Position and scale of the view. */
  const ViewGeometry& geometry() const { return geometry_; }
  /** \return CV_8UC1 mask of the pixels inside the sonar image. */
  const cv::Mat& mask() const { return mask_; }

private:
  void placeView(const cv::Size& canvas);
  void buildMaps();

  ProjectionOptions options_;     ///< Layout of the current maps.
  std::vector<float> bearings_;   ///< Beam angles of the current maps.
  int rows_{0};                   ///< Rows of the polar image.
  double resolution_{0.0};        ///< Range of one row [m].
  int shrink_{1};                 ///< Rows averaged together when several fall in one pixel.
  ViewGeometry geometry_;         ///< Position and scale of the view.
  cv::Mat mapA_, mapB_;           ///< Fixed-point maps for cv::remap().
  cv::Mat mask_;                  ///< Pixels inside the sonar image.
  cv::Mat shrunk_;                ///< Polar image with averaged rows.
};

}  // namespace oculus_app
