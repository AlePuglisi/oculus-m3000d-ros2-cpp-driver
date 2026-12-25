// SPDX-License-Identifier: MIT
/**
 *  \file ViewGeometry.hpp
 *  \brief Relation between the pixels of the displayed picture and range/bearing.
 */
#pragma once

#include <optional>

#include <opencv2/core.hpp>

namespace oculus_app {

/** \brief A point seen by the sonar. */
struct PolarPoint {
  double range{0.0};    ///< Distance from the sonar [m].
  double bearing{0.0};  ///< Angle from the axis of the sonar [rad], positive to the right.
};

/** \brief Position and scale of the sonar image in the displayed picture. */
struct ViewGeometry {
  bool polar{false};          ///< Polar view (bearing on x, range on y) instead of the fan.
  bool mirror{false};         ///< Left and right are swapped.
  bool rangeDown{false};      ///< The range increases downwards.
  cv::Rect roi;               ///< Sonar image inside the picture.
  cv::Point2d apex;           ///< Fan view: pixel of the sonar.
  double pixelsPerMeter{0.0}; ///< Fan view: scale. Polar view: vertical scale.
  double rangeMax{0.0};       ///< Range at the edge of the image [m].
  double bearingMin{0.0};     ///< Angle of the first beam [rad].
  double bearingMax{0.0};     ///< Angle of the last beam [rad].

  /** \return True if the geometry can be used. */
  bool valid() const { return pixelsPerMeter > 0.0 && bearingMax > bearingMin && roi.area() > 0; }
  /** \param[in] point Point seen by the sonar. \return Its pixel in the picture. */
  cv::Point2d toPixel(const PolarPoint& point) const;
  /** \param[in] pixel Pixel of the picture. \return Range and bearing, or nothing outside the image. */
  std::optional<PolarPoint> toPolar(const cv::Point2d& pixel) const;
};

}  // namespace oculus_app
