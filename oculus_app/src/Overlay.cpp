// SPDX-License-Identifier: MIT
/**
 *  \file Overlay.cpp
 *  \brief Colours, grid and text drawn on the picture.
 */
#include "oculus_app/Overlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <opencv2/imgproc.hpp>

namespace oculus_app {
namespace {

const cv::Scalar kGridColor(150, 150, 150);
const cv::Scalar kTextColor(235, 235, 235);
constexpr int kFont = cv::FONT_HERSHEY_SIMPLEX;

double textScale(const cv::Mat& picture) {
  return std::clamp(std::min(picture.cols, picture.rows) / 1700.0, 0.36, 0.9);
}

/** \brief Text with a dark outline, readable on any background. */
void drawText(cv::Mat& bgr, const std::string& text, cv::Point origin, double scale, const cv::Scalar& color) {
  cv::putText(bgr, text, origin, kFont, scale, cv::Scalar(0, 0, 0), 3, cv::LINE_AA);
  cv::putText(bgr, text, origin, kFont, scale, color, 1, cv::LINE_AA);
}

/** \brief Palette going through evenly spaced BGR colours. */
cv::Mat makePalette(const std::vector<cv::Vec3b>& colors) {
  cv::Mat lut(256, 1, CV_8UC3);
  const double segments = static_cast<double>(colors.size() - 1);
  for (int i = 0; i < 256; ++i) {
    const double position = i / 255.0 * segments;
    const int k = std::min(static_cast<int>(position), static_cast<int>(colors.size()) - 2);
    const double f = position - k;
    for (int c = 0; c < 3; ++c) {
      lut.at<cv::Vec3b>(i)[c] = cv::saturate_cast<uint8_t>((1.0 - f) * colors[k][c] + f * colors[k + 1][c]);
    }
  }
  return lut;
}

}  // namespace

const std::vector<std::string>& paletteNames() {
  static const std::vector<std::string> names{"Amber", "Gray", "Ice", "Viridis", "Inferno", "Turbo"};
  return names;
}

void applyPalette(const cv::Mat& gray, cv::Mat& bgr, int palette) {
  static const cv::Mat amber = makePalette({{0, 0, 0}, {5, 35, 90}, {10, 95, 190}, {70, 190, 250}, {235, 250, 255}});
  static const cv::Mat ice = makePalette({{0, 0, 0}, {90, 35, 5}, {190, 110, 20}, {250, 210, 110}, {255, 255, 240}});
  switch (palette) {
    case 1: cv::cvtColor(gray, bgr, cv::COLOR_GRAY2BGR); break;
    case 2: cv::applyColorMap(gray, bgr, ice); break;
    case 3: cv::applyColorMap(gray, bgr, cv::COLORMAP_VIRIDIS); break;
    case 4: cv::applyColorMap(gray, bgr, cv::COLORMAP_INFERNO); break;
    case 5: cv::applyColorMap(gray, bgr, cv::COLORMAP_TURBO); break;
    default: cv::applyColorMap(gray, bgr, amber); break;
  }
}

cv::Scalar backgroundColor() { return {30, 26, 24}; }

double gridStep(double rangeMax) {
  for (const double step : {0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0}) {
    if (rangeMax / step <= 8.0) return step;
  }
  return 100.0;
}

void drawGrid(cv::Mat& bgr, const ViewGeometry& g) {
  if (!g.valid()) return;
  const double scale = textScale(bgr);
  const double step = gridStep(g.rangeMax);

  // Fine lines are blended so that they do not hide the echoes
  cv::Mat lines = bgr.clone();
  constexpr int kShift = 4;  // fractional bits of the coordinates: smooth curves
  const auto fixed = [&](const PolarPoint& p) {
    const cv::Point2d q = g.toPixel(p);
    return cv::Point(cvRound(q.x * (1 << kShift)), cvRound(q.y * (1 << kShift)));
  };
  const auto arc = [&](double range) {
    std::vector<cv::Point> points;
    constexpr int kSegments = 96;
    for (int i = 0; i <= kSegments; ++i) {
      points.push_back(fixed({range, g.bearingMin + (g.bearingMax - g.bearingMin) * i / kSegments}));
    }
    cv::polylines(lines, points, false, kGridColor, 1, cv::LINE_AA, kShift);
  };

  std::vector<double> ranges;
  for (int i = 1; i * step < g.rangeMax - 0.25 * step; ++i) ranges.push_back(i * step);
  ranges.push_back(g.rangeMax);
  for (const double range : ranges) arc(range);

  constexpr double kDegree = CV_PI / 180.0;
  const double bearingStep = (g.bearingMax - g.bearingMin > 60 * kDegree ? 10.0 : 5.0) * kDegree;
  std::vector<double> bearings;
  for (int i = static_cast<int>(std::ceil(g.bearingMin / bearingStep)); i * bearingStep <= g.bearingMax; ++i) {
    bearings.push_back(i * bearingStep);
  }
  for (const double bearing : bearings) {
    cv::line(lines, fixed({ranges.front(), bearing}), fixed({g.rangeMax, bearing}), kGridColor, 1, cv::LINE_AA, kShift);
  }
  for (const double bearing : {g.bearingMin, g.bearingMax}) {
    cv::line(lines, fixed({0.0, bearing}), fixed({g.rangeMax, bearing}), kGridColor, 1, cv::LINE_AA, kShift);
  }
  cv::addWeighted(lines, 0.5, bgr, 0.5, 0.0, bgr);

  // Distances along both edges
  const int decimals = step < 0.1 ? 2 : step < 1.0 ? 1 : 0;
  for (const double range : ranges) {
    const bool last = range == ranges.back();
    char text[32];
    const bool whole = std::fabs(range - std::round(range)) < 0.05;
    std::snprintf(text, sizeof(text), "%.*f m", last ? (whole ? 0 : 1) : decimals, range);
    int baseline = 0;
    const cv::Size size = cv::getTextSize(text, kFont, scale, 1, &baseline);
    for (const double bearing : {g.bearingMin, g.bearingMax}) {
      const cv::Point2d p = g.toPixel({range, bearing});
      const bool left = (bearing == g.bearingMin) != g.mirror;
      const cv::Point origin(cvRound(left ? p.x - size.width - 6 : p.x + 6), cvRound(p.y + size.height / 2.0));
      drawText(bgr, text, origin, scale, kTextColor);
    }
  }
  // Angles along the last arc
  for (const double bearing : bearings) {
    const std::string text = std::to_string(cvRound(bearing / kDegree));
    const cv::Size size = cv::getTextSize(text, kFont, scale * 0.9, 1, nullptr);
    cv::Point2d p = g.toPixel({g.rangeMax, bearing});
    p.y += g.rangeDown ? size.height + 5 : -5;
    drawText(bgr, text, {cvRound(p.x - size.width / 2.0), cvRound(p.y)}, scale * 0.9, kGridColor);
  }
}

void drawInfo(cv::Mat& bgr, const std::vector<std::string>& lines, const ViewGeometry& geometry) {
  if (lines.empty()) return;
  const double scale = textScale(bgr) * 1.1;
  int baseline = 0, width = 0, height = 0;
  for (const std::string& line : lines) {
    const cv::Size size = cv::getTextSize(line, kFont, scale, 1, &baseline);
    width = std::max(width, size.width);
    height = std::max(height, size.height);
  }
  const int pitch = cvRound(height * 1.9);
  const int boxHeight = pitch * static_cast<int>(lines.size()) + 10;
  // Corner that the fan leaves free: near the sonar if the fan is narrow, near its end if it is wide
  const bool narrow = geometry.bearingMax - geometry.bearingMin < 80.0 * CV_PI / 180.0;
  const bool bottom = !geometry.polar && narrow != geometry.rangeDown;
  const int top = bottom ? std::max(0, bgr.rows - boxHeight - 8) : 8;
  const cv::Rect box = cv::Rect(8, top, width + 16, boxHeight) & cv::Rect({}, bgr.size());
  cv::Mat area = bgr(box);
  area.convertTo(area, -1, 0.35);  // darken the image under the text
  int y = top + pitch;
  for (const std::string& line : lines) {
    drawText(bgr, line, {16, y}, scale, kTextColor);
    y += pitch;
  }
}

cv::Mat messagePicture(const cv::Size& size, const std::string& text) {
  cv::Mat picture(size, CV_8UC3, backgroundColor());
  const double scale = textScale(picture) * 1.5;
  const cv::Size box = cv::getTextSize(text, kFont, scale, 1, nullptr);
  drawText(picture, text, {(size.width - box.width) / 2, (size.height + box.height) / 2}, scale, kTextColor);
  return picture;
}

}  // namespace oculus_app
