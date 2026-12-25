// SPDX-License-Identifier: MIT
/**
 *  \file CustomStep.cpp
 *  \brief Example of a processing step: replace its content with your own algorithm.
 *
 *  Edit this file, build again, and switch the step on in the "Processing" tab (or with
 *  "step.custom.enabled: true" in the configuration file). For several steps, copy this file, give
 *  each class its own key, and add them to makeProcessingSteps() in BuiltinSteps.cpp and to the
 *  sources in CMakeLists.txt.
 */
#include <opencv2/imgproc.hpp>

#include "oculus_app/ProcessingStep.hpp"

namespace oculus_app {
namespace {

/** \brief Sharpens the polar image and, if asked, outlines the strong echoes on the fan. */
class CustomStep : public ProcessingStep {
public:
  CustomStep()
      : ProcessingStep("custom", "Custom step (example)",
                       "Example in src/processing/CustomStep.cpp: sharpens the image.\nReplace it with your algorithm.",
                       false),
        // Each parameter becomes a slider: key, label, help, minimum, maximum, step, initial value
        amount_(addParameter("amount", "Sharpening", "Strength of the sharpening.", 0.0, 3.0, 0.1, 1.0)),
        outline_(addParameter("outline", "Outline above [%]", "Outline the echoes above this share of the maximum; "
                              "100 = no outline.", 10.0, 100.0, 1.0, 100.0)) {}

  // Polar image: CV_32FC1, one row per range, one column per beam. This is where the raw data is.
  void processPolar(cv::Mat& polar, const Ping& ping) override {
    // ping.raw has the original samples, ping.bearings the angle of each column [rad], and
    // (row + 0.5) * ping.rangeResolution is the distance of a row [m].
    (void)ping;
    cv::GaussianBlur(polar, blurred_, cv::Size(), 2.0);
    cv::addWeighted(polar, 1.0 + amount_.get(), blurred_, -amount_.get(), 0.0, polar);
    cv::max(polar, 0.0, polar);
  }

  // Fan image: CV_32FC1, in the geometry of the display. Useful when the shapes matter.
  void processFan(cv::Mat& fan, const Ping& ping, const ViewGeometry& geometry) override {
    (void)ping, (void)geometry;  // geometry.pixelsPerMeter converts pixels to metres
    if (outline_.get() >= 100.0) return;
    double maximum = 0.0;
    cv::minMaxLoc(fan, nullptr, &maximum);
    const cv::Mat strong = fan > maximum * outline_.get() / 100.0;
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(strong, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    cv::drawContours(fan, contours, -1, cv::Scalar(maximum), 1);
  }

private:
  StepParameter& amount_;
  StepParameter& outline_;
  cv::Mat blurred_;  // kept between the pings to avoid allocating memory each time
};

}  // namespace

std::unique_ptr<ProcessingStep> makeCustomStep() { return std::make_unique<CustomStep>(); }

}  // namespace oculus_app
