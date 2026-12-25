// SPDX-License-Identifier: MIT
/**
 *  \file ImageProjector.cpp
 *  \brief Implementation of oculus_app::ImageProjector.
 */
#include "oculus_app/ImageProjector.hpp"

#include <algorithm>
#include <cmath>

#include <opencv2/imgproc.hpp>

namespace oculus_app {
namespace {

/**
 *  \brief Beam index for each angle, from the angles of the beams.
 *
 *  A table with linear interpolation is much faster than a search for each pixel.
 */
class BeamTable {
public:
  BeamTable(const std::vector<float>& bearings, double minimum, double maximum)
      : minimum_(minimum), scale_((kSize - 1) / (maximum - minimum)), table_(kSize) {
    const bool increasing = bearings.back() > bearings.front();
    const int n = static_cast<int>(bearings.size());
    const auto bearing = [&](int i) { return bearings[increasing ? i : n - 1 - i]; };
    int beam = 0;
    for (int k = 0; k < kSize; ++k) {
      const double angle = minimum + k / scale_;
      while (beam < n - 2 && bearing(beam + 1) < angle) ++beam;
      const double width = bearing(beam + 1) - bearing(beam);
      const double fraction = width > 0.0 ? std::clamp((angle - bearing(beam)) / width, 0.0, 1.0) : 0.0;
      const double index = beam + fraction;
      table_[k] = static_cast<float>(increasing ? index : n - 1 - index);
    }
  }

  float operator()(double angle) const {
    const double position = std::clamp((angle - minimum_) * scale_, 0.0, static_cast<double>(kSize - 1));
    const int k = std::min(static_cast<int>(position), kSize - 2);
    const float fraction = static_cast<float>(position - k);
    return table_[k] + fraction * (table_[k + 1] - table_[k]);
  }

private:
  static constexpr int kSize = 4096;
  double minimum_, scale_;
  std::vector<float> table_;
};

}  // namespace

void ImageProjector::update(const Ping& ping, const ProjectionOptions& options) {
  const bool same = rows_ == ping.raw.rows && resolution_ == ping.rangeResolution && bearings_ == ping.bearings &&
                    options.canvas == options_.canvas && options.polar == options_.polar &&
                    options.mirror == options_.mirror && options.rangeDown == options_.rangeDown;
  if (same) return;

  options_ = options;
  rows_ = ping.raw.rows;
  resolution_ = ping.rangeResolution;
  bearings_ = ping.bearings;

  geometry_ = ViewGeometry{};
  geometry_.polar = options.polar;
  geometry_.mirror = options.mirror;
  geometry_.rangeDown = options.rangeDown;
  geometry_.rangeMax = rows_ * resolution_;
  const auto [low, high] = std::minmax_element(bearings_.begin(), bearings_.end());
  geometry_.bearingMin = *low;
  geometry_.bearingMax = *high;
  if (!(geometry_.bearingMax > geometry_.bearingMin)) {
    rows_ = 0;  // forces an update at the next ping
    CV_Error(cv::Error::StsBadArg, "The beams of the ping have no angles");
  }

  placeView(options.canvas);
  buildMaps();
}

void ImageProjector::placeView(const cv::Size& canvas) {
  // Margins for the labels of the grid. They do not depend on the grid being visible, so the image
  // does not move when it is switched on and off.
  const int side = std::clamp(canvas.width / 16, 24, 64);
  const int top = std::clamp(canvas.height / 24, 14, 36);
  const int bottom = top;
  const cv::Rect area(side, top, std::max(16, canvas.width - 2 * side), std::max(16, canvas.height - top - bottom));

  const double r = geometry_.rangeMax;
  if (geometry_.polar) {
    geometry_.roi = area;
    geometry_.pixelsPerMeter = area.height / r;
    return;
  }

  // Bounding box of the fan, in metres: the sonar is at (0, 0) and looks towards +y
  const double xMin = std::min(0.0, r * std::sin(geometry_.bearingMin));
  const double xMax = std::max(0.0, r * std::sin(geometry_.bearingMax));
  const double yMax = r * std::max(std::cos(geometry_.bearingMin),
                                   geometry_.bearingMin <= 0.0 && geometry_.bearingMax >= 0.0 ? 1.0
                                                                                              : std::cos(geometry_.bearingMax));
  const double scale = std::min(area.width / (xMax - xMin), area.height / yMax);
  geometry_.pixelsPerMeter = scale;
  const int width = std::max(1, static_cast<int>(std::floor((xMax - xMin) * scale)));
  const int height = std::max(1, static_cast<int>(std::floor(yMax * scale)));
  geometry_.roi = cv::Rect(area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, width, height);
  geometry_.apex.x = geometry_.roi.x + (geometry_.mirror ? xMax : -xMin) * scale;
  geometry_.apex.y = geometry_.rangeDown ? geometry_.roi.y : geometry_.roi.y + geometry_.roi.height;
}

void ImageProjector::buildMaps() {
  // Several rows in one pixel: average them, otherwise single bright echoes would be skipped
  const double rowsPerPixel = 1.0 / (resolution_ * geometry_.pixelsPerMeter);
  shrink_ = std::clamp(static_cast<int>(std::lround(rowsPerPixel)), 1, std::max(1, rows_ / 2));
  const int rows = rows_ / shrink_;
  const double rowsPerMeter = rows / geometry_.rangeMax;

  const cv::Size size = geometry_.roi.size();
  cv::Mat mapX(size, CV_32FC1), mapY(size, CV_32FC1);
  mask_.create(size, CV_8UC1);
  const BeamTable beamOf(bearings_, geometry_.bearingMin, geometry_.bearingMax);
  const ViewGeometry geometry = geometry_;

  cv::parallel_for_(cv::Range(0, size.height), [&](const cv::Range& range) {
    for (int v = range.start; v < range.end; ++v) {
      float* x = mapX.ptr<float>(v);
      float* y = mapY.ptr<float>(v);
      uint8_t* m = mask_.ptr<uint8_t>(v);
      for (int u = 0; u < size.width; ++u) {
        const auto p = geometry.toPolar({geometry.roi.x + u + 0.5, geometry.roi.y + v + 0.5});
        if (p) {
          x[u] = beamOf(p->bearing);
          // Row i covers the ranges from i to i + 1 rows: its centre is at i + 0.5
          y[u] = std::clamp(static_cast<float>(p->range * rowsPerMeter - 0.5), 0.0f, static_cast<float>(rows - 1));
          m[u] = 255;
        } else {
          x[u] = y[u] = -10.0f;  // outside: remap() writes the border value
          m[u] = 0;
        }
      }
    }
  });
  cv::convertMaps(mapX, mapY, mapA_, mapB_, CV_16SC2);
}

void ImageProjector::project(const cv::Mat& polar, cv::Mat& view) {
  const cv::Mat* source = &polar;
  if (shrink_ > 1) {
    cv::resize(polar, shrunk_, cv::Size(polar.cols, rows_ / shrink_), 0, 0, cv::INTER_AREA);
    source = &shrunk_;
  }
  cv::remap(*source, view, mapA_, mapB_, cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(0));
}

}  // namespace oculus_app
