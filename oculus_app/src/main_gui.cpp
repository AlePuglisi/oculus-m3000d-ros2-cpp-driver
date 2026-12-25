// SPDX-License-Identifier: MIT
/**
 *  \file main_gui.cpp
 *  \brief oculus_gui: Qt window with the sonar picture and all the controls.
 */
#include <exception>
#include <iostream>

#include <QApplication>

#include "oculus_app/SonarStream.hpp"
#include "oculus_app/gui/MainWindow.hpp"

int main(int argc, char** argv) {
  oculus_app::AppConfig config;
  int exitCode = 0;
  if (!oculus_app::parseCommandLine(argc, argv, "Oculus sonar viewer with a Qt interface.", config, exitCode)) {
    return exitCode;
  }
  int qtArguments = 1;  // the options were already read
  QApplication application(qtArguments, argv);
  oculus_app::applyDarkStyle();
  try {
    oculus_app::SonarStream stream(config);
    oculus_app::MainWindow window(stream);
    oculus_app::quitOnSignals(&window);
    window.resize(config.width, config.height);
    window.show();
    stream.start();
    const int result = application.exec();
    window.hide();
    stream.stop();  // before the window is destroyed: the stream calls it when a frame is ready
    return result;
  } catch (const std::exception& e) {
    std::cerr << "[error] " << e.what() << std::endl;
    return 1;
  }
}
