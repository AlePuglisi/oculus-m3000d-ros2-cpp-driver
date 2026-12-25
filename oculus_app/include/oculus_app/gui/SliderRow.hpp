// SPDX-License-Identifier: MIT
/**
 *  \file SliderRow.hpp
 *  \brief Slider and number box that show the same value.
 */
#pragma once

#include <functional>

#include <QWidget>

class QDoubleSpinBox;
class QSlider;

namespace oculus_app {

/** \brief Value with its slider and its number box. */
class SliderRow : public QWidget {
public:
  /**
   *  \param[in] minimum Minimum.
   *  \param[in] maximum Maximum.
   *  \param[in] step Step of the slider; the number of decimals follows it.
   *  \param[in] suffix Unit.
   *  \param[in] onChange Called when the user (not the program) changes the value.
   */
  SliderRow(double minimum, double maximum, double step, const QString& suffix, std::function<void(double)> onChange);

  /** \return Current value. */
  double value() const;
  /** \brief Show a value without calling onChange. \param[in] value Value. */
  void show(double value);
  /** \brief Change the maximum. \param[in] maximum New maximum. */
  void setMaximum(double maximum);
  /** \brief Show a text instead of the minimum. \param[in] text Text, for example "No limit". */
  void setMinimumText(const QString& text);
  /** \return True while the user drags the slider. */
  bool dragging() const;

private:
  void changed(double value);
  int toSlider(double value) const;

  double minimum_, step_;                  ///< Minimum and step.
  std::function<void(double)> onChange_;   ///< Receiver of the changes.
  bool showing_{false};                    ///< The value is being changed by the program.
  QSlider* slider_;                        ///< Slider.
  QDoubleSpinBox* box_;                    ///< Number box.
};

}  // namespace oculus_app
