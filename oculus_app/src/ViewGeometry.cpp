// SPDX-License-Identifier: MIT
/**
 *  \file ViewGeometry.cpp
 *  \brief Implementation of oculus_app::ViewGeometry.
 */
#include "oculus_app/ViewGeometry.hpp"

#include <cmath>

namespace oculus_app {

cv::Point2d ViewGeometry::toPixel(const PolarPoint& p) const {
  const double side = mirror ? -1.0 : 1.0;
  const double forward = rangeDown ? 1.0 : -1.0;  // the y axis of the picture points down
  if (polar) {
    const double middle = 0.5 * (bearingMin + bearingMax);
    const double x = roi.x + 0.5 * roi.width + side * (p.bearing - middle) / (bearingMax - bearingMin) * roi.width;
    const double start = rangeDown ? roi.y : roi.y + roi.height;
    return {x, start + forward * p.range * pixelsPerMeter};
  }
  return {apex.x + side * p.range * std::sin(p.bearing) * pixelsPerMeter,
          apex.y + forward * p.range * std::cos(p.bearing) * pixelsPerMeter};
}

std::optional<PolarPoint> ViewGeometry::toPolar(const cv::Point2d& pixel) const {
  if (!valid()) return std::nullopt;
  const double side = mirror ? -1.0 : 1.0;
  const double forward = rangeDown ? 1.0 : -1.0;
  PolarPoint p;
  if (polar) {
    const double start = rangeDown ? roi.y : roi.y + roi.height;
    p.range = forward * (pixel.y - start) / pixelsPerMeter;
    p.bearing = 0.5 * (bearingMin + bearingMax) +
                side * (pixel.x - roi.x - 0.5 * roi.width) / roi.width * (bearingMax - bearingMin);
  } else {
    const double x = side * (pixel.x - apex.x) / pixelsPerMeter;
    const double y = forward * (pixel.y - apex.y) / pixelsPerMeter;
    p.range = std::hypot(x, y);
    p.bearing = std::atan2(x, y);
  }
  if (p.range < 0.0 || p.range > rangeMax || p.bearing < bearingMin || p.bearing > bearingMax) return std::nullopt;
  return p;
}

}  // namespace oculus_app
