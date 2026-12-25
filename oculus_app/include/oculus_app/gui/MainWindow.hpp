// SPDX-License-Identifier: MIT
/**
 *  \file MainWindow.hpp
 *  \brief Window of oculus_gui.
 */
#pragma once

#include <QMainWindow>

#include "oculus_app/gui/ControlPanel.hpp"
#include "oculus_app/gui/SonarView.hpp"

namespace oculus_app {

/** \brief Sonar picture on the left, controls on the right, measurements in the status bar. */
class MainWindow : public QMainWindow {
  Q_OBJECT

public:
  /** \param[in] stream Stream to show and control. */
  explicit MainWindow(SonarStream& stream);

private:
  void makeMenus();
  void showInfo(const StreamInfo& info);

  SonarView* view_;       ///< Picture.
  ControlPanel* panel_;   ///< Controls.
  QLabel* cursor_;        ///< Range and bearing under the mouse.
  QLabel* measures_;      ///< Measurements.
};

/**
 *  \brief Close the application on Ctrl-C and SIGTERM as if the window was closed, so that the sonar
 *         goes to standby and the files are completed.
 *  \param[in] parent Owner of the timer that checks the signals.
 */
void quitOnSignals(QObject* parent);

/** \brief Dark colours: the sonar image is easier to read, and the room stays dark. */
void applyDarkStyle();

}  // namespace oculus_app
