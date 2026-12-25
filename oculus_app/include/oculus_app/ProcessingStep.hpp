// SPDX-License-Identifier: MIT
/**
 *  \file ProcessingStep.hpp
 *  \brief Base class of the image processing steps. Derive from it to add your own algorithm.
 */
#pragma once

#include <atomic>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "oculus_app/Ping.hpp"
#include "oculus_app/ViewGeometry.hpp"

namespace oculus_app {

/**
 *  \brief Number that the user can change while the stream runs.
 *
 *  The user interface shows a slider for it, and the configuration file stores it as
 *  <tt>step.<step key>.<parameter key></tt>.
 */
struct StepParameter {
  /**
   *  \param[in] key_ Name in the configuration file (lower case, no spaces).
   *  \param[in] label_ Name in the user interface.
   *  \param[in] tooltip_ Help text.
   *  \param[in] min_ Minimum.
   *  \param[in] max_ Maximum.
   *  \param[in] step_ Slider step; use 1 for an integer.
   *  \param[in] value_ Initial value.
   */
  StepParameter(std::string key_, std::string label_, std::string tooltip_, double min_, double max_, double step_,
                double value_)
      : key(std::move(key_)), label(std::move(label_)), tooltip(std::move(tooltip_)), min(min_), max(max_), step(step_),
        value(value_) {}

  const std::string key;      ///< Name in the configuration file.
  const std::string label;    ///< Name in the user interface.
  const std::string tooltip;  ///< Help text.
  const double min;           ///< Minimum.
  const double max;           ///< Maximum.
  const double step;          ///< Slider step.
  std::atomic<double> value;  ///< Current value (written by the user interface, read by the processing thread).

  /** \return Current value. */
  double get() const { return value.load(); }
  /** \return Current value rounded to an integer. */
  int getInt() const { return cvRound(value.load()); }
};

/**
 *  \class ProcessingStep
 *  \brief One operation on the sonar image, for example a filter.
 *
 *  To add a step: derive from this class, implement processPolar() or processFan(), and add the
 *  class to makeProcessingSteps() (src/processing/CustomStep.cpp has an example to start from).
 *  The check box, the sliders and the configuration keys are created automatically.
 *
 *  The steps run one after the other in the processing thread, never in the network or user
 *  interface threads: a slow step lowers the number of displayed images, but no data is lost and the
 *  sonar is not slowed down. A step that throws is disabled and the error is shown to the user.
 */
class ProcessingStep {
public:
  /**
   *  \param[in] key Name in the configuration file (lower case, no spaces).
   *  \param[in] label Name in the user interface.
   *  \param[in] tooltip Help text.
   *  \param[in] enabled Initial state.
   */
  ProcessingStep(std::string key, std::string label, std::string tooltip, bool enabled)
      : key_(std::move(key)), label_(std::move(label)), tooltip_(std::move(tooltip)), enabled_(enabled) {}
  virtual ~ProcessingStep() = default;
  ProcessingStep(const ProcessingStep&) = delete;
  ProcessingStep& operator=(const ProcessingStep&) = delete;

  /**
   *  \brief Process the polar image (the data of the sonar, before the fan is drawn).
   *
   *  \param[in,out] polar CV_32FC1, one row per range (row 0 is the closest), one column per beam.
   *                 Before the first step the values are those sent by the sonar, 0 to 65535 (8-bit
   *                 samples are multiplied by 256). Keep its size and type; the values can take any
   *                 positive scale.
   *  \param[in] ping The ping: original image, row gains, beam angles, range, attitude...
   */
  virtual void processPolar(cv::Mat& polar, const Ping& ping) { (void)polar, (void)ping; }

  /**
   *  \brief Process the fan (Cartesian) image. Not called in the polar view.
   *
   *  \param[in,out] fan CV_32FC1, same values as the polar image. It has the resolution of the
   *                 display. Pixels outside the fan are 0.
   *  \param[in] ping The ping.
   *  \param[in] geometry Position and scale of the fan. Its pixel coordinates refer to the whole
   *             picture: the origin of \p fan is <tt>geometry.roi.tl()</tt>.
   */
  virtual void processFan(cv::Mat& fan, const Ping& ping, const ViewGeometry& geometry) {
    (void)fan, (void)ping, (void)geometry;
  }

  /** \brief Forget the previous pings. Called when the range, the beams or the frequency change. */
  virtual void reset() {}

  /** \return Name in the configuration file. */
  const std::string& key() const { return key_; }
  /** \return Name in the user interface. */
  const std::string& label() const { return label_; }
  /** \return Help text. */
  const std::string& tooltip() const { return tooltip_; }
  /** \return True if the step is applied. */
  bool enabled() const { return enabled_; }
  /** \param[in] enabled True to apply the step. */
  void setEnabled(bool enabled) { enabled_ = enabled; }
  /** \return Parameters, in the order of creation. */
  std::deque<StepParameter>& parameters() { return parameters_; }
  /** \return Parameters, in the order of creation. */
  const std::deque<StepParameter>& parameters() const { return parameters_; }

protected:
  /**
   *  \brief Create a parameter; call it in the constructor. See StepParameter for the arguments.
   *  \return Reference that stays valid as long as the step.
   */
  StepParameter& addParameter(std::string key, std::string label, std::string tooltip, double min, double max,
                              double step, double value) {
    return parameters_.emplace_back(std::move(key), std::move(label), std::move(tooltip), min, max, step, value);
  }

private:
  const std::string key_;                 ///< Name in the configuration file.
  const std::string label_;               ///< Name in the user interface.
  const std::string tooltip_;             ///< Help text.
  std::atomic<bool> enabled_;             ///< The step is applied.
  std::deque<StepParameter> parameters_;  ///< Parameters (a deque never moves its elements).
};

using ProcessingSteps = std::vector<std::unique_ptr<ProcessingStep>>;  ///< Steps in the order of execution.

/** \return All the steps of the application, in the order of execution (see BuiltinSteps.cpp). */
ProcessingSteps makeProcessingSteps();

/** \return The example step of CustomStep.cpp. */
std::unique_ptr<ProcessingStep> makeCustomStep();

}  // namespace oculus_app
