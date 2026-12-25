// SPDX-License-Identifier: MIT
/**
 *  \file ControlPanel.hpp
 *  \brief Qt widget with all the controls: sonar settings, display, processing steps and recording.
 */
#pragma once

#include <functional>
#include <vector>

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include "oculus_app/SonarStream.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTabWidget;

namespace oculus_app {

class SliderRow;

/**
 *  \class ControlPanel
 *  \brief Side panel of oculus_gui, and the whole control window of oculus_cv_viewer.
 *
 *  A change in the sonar settings is sent after a short delay, so that moving a slider sends few
 *  commands. The widgets then follow the values accepted by the sonar.
 */
class ControlPanel : public QWidget {
  Q_OBJECT

public:
  /** \param[in] stream Stream to control. \param[in] parent Parent. */
  explicit ControlPanel(SonarStream& stream, QWidget* parent = nullptr);

public slots:
  void toggleRunning();    ///< Start or stop the pings.
  void saveImage();        ///< Save the displayed picture.
  void toggleVideo();      ///< Start or stop the video.
  void toggleRaw();        ///< Start or stop the raw recording.
  void toggleGrid();       ///< Show or hide the grid.
  void toggleInfo();       ///< Show or hide the information in the picture.
  void chooseFolder();     ///< Ask for the output folder.
  void saveSettings();     ///< Save the current values in the configuration file.

signals:
  /** \brief New message for the user. \param[in] text Message. \param[in] warning Warning or error. */
  void message(const QString& text, bool warning);
  /** \brief New measurements, five times per second. \param[in] info Measurements. */
  void infoUpdated(const oculus_app::StreamInfo& info);

private:
  QWidget* makeSonarTab();
  QWidget* makeDisplayTab();
  QWidget* makeProcessingTab();
  QWidget* makeCaptureBox();
  void refresh();
  void showSettings(const SourceStatus& status);
  void sonarEdited();
  void sendSettings();
  void viewEdited();
  void showView();

  SonarStream& stream_;       ///< Stream to control.
  QTimer refreshTimer_;       ///< Updates the measurements and the state.
  QTimer sendTimer_;          ///< Delay between a change and its command.
  QElapsedTimer sinceEdit_;   ///< Time since the last change of a sonar setting.
  uint64_t lastEvent_{0};     ///< Last message shown.
  bool showing_{false};       ///< The widgets are being updated by the program, not by the user.

  QLabel* state_;             ///< State of the connection.
  QLabel* description_;       ///< Sonar and temperature.
  QLabel* measures_;          ///< Measured ping rate and bandwidth.
  QPushButton* runButton_;    ///< Start and stop.
  QLabel* lastMessage_;       ///< Last message for the user.

  QWidget* sonarTab_;         ///< Disabled during a replay.
  QComboBox* frequency_;      ///< Frequency mode.
  SliderRow* range_;          ///< Range.
  SliderRow* gain_;           ///< Gain.
  SliderRow* sonarGamma_;     ///< Gamma of the sonar.
  QComboBox* pingRate_;       ///< Maximum ping rate.
  SliderRow* networkSpeed_;   ///< Network speed cap.
  QComboBox* beams_;          ///< Number of beams.
  QComboBox* bitDepth_;       ///< Bits per sample.
  QCheckBox* gainAssist_;     ///< Gain assist.
  QComboBox* soundMode_;      ///< Sound speed from the salinity, or fixed.
  SliderRow* salinity_;       ///< Salinity.
  SliderRow* soundSpeed_;     ///< Sound speed.

  QCheckBox* grid_;           ///< Grid.
  QCheckBox* infoBox_;        ///< Information in the picture.
  QComboBox* viewMode_;       ///< Fan or polar view.
  QComboBox* palette_;        ///< Colours.
  QCheckBox* autoLevel_;      ///< Automatic brightness.
  SliderRow* brightness_;     ///< Brightness.
  SliderRow* gamma_;          ///< Gamma of the display.
  QCheckBox* mirror_;         ///< Swap left and right.
  QCheckBox* rangeDown_;      ///< Sonar at the top.

  std::vector<std::function<void()>> showSteps_;  ///< Update the check boxes of the processing steps.

  QPushButton* videoButton_;  ///< Start and stop the video.
  QPushButton* rawButton_;    ///< Start and stop the raw recording.
  QLabel* captureState_;      ///< Duration and problems of the recordings.
  QLabel* folder_;            ///< Output folder.
};

}  // namespace oculus_app
