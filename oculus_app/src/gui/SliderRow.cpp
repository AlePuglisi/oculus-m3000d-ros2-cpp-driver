// SPDX-License-Identifier: MIT
/**
 *  \file SliderRow.cpp
 *  \brief Implementation of oculus_app::SliderRow.
 */
#include "oculus_app/gui/SliderRow.hpp"

#include <algorithm>
#include <cmath>

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QSlider>

namespace oculus_app {

SliderRow::SliderRow(double minimum, double maximum, double step, const QString& suffix,
                     std::function<void(double)> onChange)
    : minimum_(minimum), step_(step), onChange_(std::move(onChange)), slider_(new QSlider(Qt::Horizontal)),
      box_(new QDoubleSpinBox) {
  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(slider_, 1);
  layout->addWidget(box_);
  box_->setDecimals(std::max(0, static_cast<int>(std::ceil(-std::log10(step) - 1e-9))));
  box_->setRange(minimum, maximum);
  box_->setSingleStep(step);
  box_->setSuffix(suffix);
  box_->setKeyboardTracking(false);  // a typed number counts when it is complete
  box_->setMinimumWidth(92);
  slider_->setRange(0, toSlider(maximum));
  slider_->setPageStep(std::max(1, slider_->maximum() / 10));
  // The mouse wheel scrolls the panel, and must not change a value by accident
  slider_->setFocusPolicy(Qt::StrongFocus);
  box_->setFocusPolicy(Qt::StrongFocus);

  connect(slider_, &QSlider::valueChanged, this, [this](int position) {
    if (!showing_) changed(minimum_ + position * step_);
  });
  connect(box_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double value) {
    if (!showing_) changed(value);
  });
}

int SliderRow::toSlider(double value) const { return static_cast<int>(std::lround((value - minimum_) / step_)); }

double SliderRow::value() const { return box_->value(); }

void SliderRow::changed(double value) {
  show(value);
  if (onChange_) onChange_(box_->value());
}

void SliderRow::show(double value) {
  showing_ = true;
  // Setting the same value again would erase a number being typed
  if (std::fabs(value - box_->value()) > 0.5 * std::pow(10.0, -box_->decimals())) box_->setValue(value);
  if (slider_->value() != toSlider(value)) slider_->setValue(toSlider(value));
  showing_ = false;
}

void SliderRow::setMaximum(double maximum) {
  if (std::fabs(maximum - box_->maximum()) < 1e-9) return;
  showing_ = true;
  box_->setMaximum(maximum);
  slider_->setMaximum(toSlider(maximum));
  showing_ = false;
}

void SliderRow::setMinimumText(const QString& text) { box_->setSpecialValueText(text); }

bool SliderRow::dragging() const { return slider_->isSliderDown(); }

}  // namespace oculus_app
