// SPDX-License-Identifier: MIT
/**
 *  \file Overlay.hpp
 *  \brief Drawing on the picture: colours, grid and text.
 */
#pragma once

#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "oculus_app/ViewGeometry.hpp"

namespace oculus_app {

/** \return Names of the available colour palettes, in the order of the palette index. */
const std::vector<std::string>& paletteNames();
/**
 *  \brief Colour an 8-bit image.
 *  \param[in] gray CV_8UC1 image.
 *  \param[out] bgr CV_8UC3 image.
 *  \param[in] palette Index in paletteNames().
 */
void applyPalette(const cv::Mat& gray, cv::Mat& bgr, int palette);

/** \return Colour of the picture outside the sonar image (BGR). */
cv::Scalar backgroundColor();
/**
 *  \brief Draw the range arcs with their distance on the sides, and the bearing lines.
 *  \param[in,out] bgr Picture.
 *  \param[in] geometry Position and scale of the sonar image.
 */
void drawGrid(cv::Mat& bgr, const ViewGeometry& geometry);
/** \brief Distance between two range arcs. \param[in] rangeMax Displayed range [m]. \return Spacing [m]. */
double gridStep(double rangeMax);
/**
 *  \brief Write lines of text on the left, in the corner that the sonar image leaves free.
 *  \param[in,out] bgr Picture.
 *  \param[in] lines Text.
 *  \param[in] geometry Position and scale of the sonar image.
 */
void drawInfo(cv::Mat& bgr, const std::vector<std::string>& lines, const ViewGeometry& geometry);
/** \brief Picture with one centred text, shown before the first ping. \param[in] size Size. \param[in] text Text. \return Picture. */
cv::Mat messagePicture(const cv::Size& size, const std::string& text);

}  // namespace oculus_app
