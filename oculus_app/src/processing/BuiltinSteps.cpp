// SPDX-License-Identifier: MIT
/**
 *  \file BuiltinSteps.cpp
 *  \brief Processing steps of the application and their order.
 */
#include <algorithm>
#include <cmath>

#include <opencv2/imgproc.hpp>

#include "oculus_app/ProcessingStep.hpp"

namespace oculus_app {
namespace {

/** \brief Undo the gain that the sonar applies to each row (automatic gain control). */
class RemoveSonarGain : public ProcessingStep {
public:
  RemoveSonarGain()
      : ProcessingStep("sonar_gain", "Remove the sonar gain",
                       "The sonar amplifies each range row differently and sends the gain it used.\n"
                       "Dividing by its square root gives back amplitudes that can be compared.", true) {}

  void processPolar(cv::Mat& polar, const Ping& ping) override {
    if (ping.rowGains.empty()) return;
    for (int row = 0; row < polar.rows; ++row) {
      const uint32_t gain = ping.rowGains[row];
      if (gain > 0) polar.row(row) *= 1.0 / std::sqrt(static_cast<double>(gain));
    }
  }
};

/** \brief Compensate the loss with the distance (time varying gain). */
class TimeVaryingGain : public ProcessingStep {
public:
  TimeVaryingGain()
      : ProcessingStep("tvg", "Compensate the distance (TVG)",
                       "Amplifies the far echoes, weakened by spreading and absorption:\n"
                       "10 log10(r) + 2 x absorption x r, constant beyond the maximum distance.\n"
                       "Use it together with \"Remove the sonar gain\", otherwise the loss is compensated twice.", true),
        absorption_(addParameter("absorption", "Absorption [dB/m]", "About 0.4 at 1.2 MHz, 2.0 to 2.5 at 3.0 MHz.",
                                 0.0, 3.0, 0.1, 0.4)),
        maxRange_(addParameter("max_range", "Up to [m]", "The gain is constant beyond this distance, to limit the noise.",
                               0.5, 30.0, 0.5, 2.5)) {}

  void processPolar(cv::Mat& polar, const Ping& ping) override {
    for (int row = 0; row < polar.rows; ++row) {
      const double r = std::clamp((row + 0.5) * ping.rangeResolution, 0.1, maxRange_.get());
      const double loss = 10.0 * std::log10(r) + 2.0 * absorption_.get() * r;  // [dB]
      polar.row(row) *= std::pow(10.0, loss / 10.0);
    }
  }

private:
  StepParameter& absorption_;
  StepParameter& maxRange_;
};

/** \brief Median filter: removes isolated bright samples. */
class Median : public ProcessingStep {
public:
  Median()
      : ProcessingStep("median", "Median filter", "Removes the speckle noise and keeps the edges.", false),
        size_(addParameter("size", "Size", "3 or 5 samples.", 3, 5, 2, 3)) {}

  void processPolar(cv::Mat& polar, const Ping&) override {
    cv::medianBlur(polar, buffer_, size_.get() < 4 ? 3 : 5);
    cv::swap(polar, buffer_);
  }

private:
  StepParameter& size_;
  cv::Mat buffer_;
};

/** \brief Gaussian filter. */
class Smooth : public ProcessingStep {
public:
  Smooth()
      : ProcessingStep("smooth", "Gaussian smoothing", "Reduces the noise and blurs the details.", false),
        sigma_(addParameter("sigma", "Sigma", "Width of the filter in samples.", 0.3, 5.0, 0.1, 1.0)) {}

  void processPolar(cv::Mat& polar, const Ping&) override { cv::GaussianBlur(polar, polar, cv::Size(), sigma_.get()); }

private:
  StepParameter& sigma_;
};

/** \brief Running average of the pings. */
class TemporalAverage : public ProcessingStep {
public:
  TemporalAverage()
      : ProcessingStep("average", "Average over time",
                       "Averages the last pings: less noise when the sonar and the scene do not move.", false),
        pings_(addParameter("pings", "Pings", "Number of pings averaged.", 2, 30, 1, 4)) {}

  void processPolar(cv::Mat& polar, const Ping& ping) override {
    if (average_.size() != polar.size()) {
      polar.copyTo(average_);
    } else if (ping.id != lastId_) {  // the same ping can be processed again after a change of the options
      cv::accumulateWeighted(polar, average_, 1.0 / pings_.get());
    }
    lastId_ = ping.id;
    average_.copyTo(polar);
  }
  void reset() override { average_.release(); }

private:
  StepParameter& pings_;
  cv::Mat average_;
  uint32_t lastId_{0};
};

/** \brief Local contrast (CLAHE). */
class LocalContrast : public ProcessingStep {
public:
  LocalContrast()
      : ProcessingStep("clahe", "Local contrast (CLAHE)",
                       "Adapts the contrast to each area of the image: shows the weak echoes near the strong ones.\n"
                       "The amplitudes can no longer be compared with each other.", false),
        clip_(addParameter("clip", "Strength", "Limit on the amplification of the contrast.", 1.0, 10.0, 0.5, 2.0)) {}

  void processPolar(cv::Mat& polar, const Ping&) override {
    double maximum = 0.0;
    cv::minMaxLoc(polar, nullptr, &maximum);
    if (!(maximum > 0.0)) return;
    polar.convertTo(image16_, CV_16U, 65535.0 / maximum);
    clahe_->setClipLimit(clip_.get());
    clahe_->apply(image16_, image16_);
    image16_.convertTo(polar, CV_32F);
  }

private:
  StepParameter& clip_;
  cv::Ptr<cv::CLAHE> clahe_ = cv::createCLAHE(2.0, cv::Size(8, 8));
  cv::Mat image16_;
};

}  // namespace

ProcessingSteps makeProcessingSteps() {
  // Order of execution. Add your own steps here.
  ProcessingSteps steps;
  steps.push_back(std::make_unique<RemoveSonarGain>());
  steps.push_back(std::make_unique<TimeVaryingGain>());
  steps.push_back(std::make_unique<Median>());
  steps.push_back(std::make_unique<Smooth>());
  steps.push_back(std::make_unique<TemporalAverage>());
  steps.push_back(std::make_unique<LocalContrast>());
  steps.push_back(makeCustomStep());
  return steps;
}

}  // namespace oculus_app
