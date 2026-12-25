// SPDX-License-Identifier: MIT
/**
 *  \file AppConfig.hpp
 *  \brief Options of the application: configuration file and command line.
 */
#pragma once

#include <map>
#include <string>
#include <vector>

#include "oculus_app/LiveSonar.hpp"
#include "oculus_app/ProcessingStep.hpp"
#include "oculus_app/SonarSettings.hpp"

namespace oculus_app {

/** \brief How the picture is drawn. Changing it does not affect the sonar nor the raw data. */
struct ViewOptions {
  bool grid{true};         ///< Range arcs with the distances, and bearing lines.
  bool info{true};         ///< Measured ping rate, bandwidth, range... in the corner.
  bool polar{false};       ///< Polar view instead of the fan.
  bool mirror{false};      ///< Swap left and right.
  bool rangeDown{false};   ///< The range increases downwards.
  int palette{0};          ///< Index in paletteNames().
  bool autoLevel{true};    ///< Adapt the white level to the image; when off, the last level is kept.
  double brightness{1.0};  ///< Multiplies the image.
  double gamma{1.0};       ///< Below 1, weak echoes become brighter.
};

/** \brief Everything that can be set in the configuration file or on the command line. */
struct AppConfig {
  SonarSettings sonar;     ///< Settings sent to the sonar.
  LiveSonarOptions live;   ///< Start, exit and temperature options.
  ViewOptions view;        ///< Display options.
  int width{1200};         ///< Width of the picture [pixels] (OpenCV window, and Qt before the first resize).
  int height{900};         ///< Height of the picture [pixels].
  std::string outputFolder{"~/oculus_recordings"};  ///< Folder of the pictures, videos and raw data.
  double videoFps{25.0};       ///< Frame rate of the videos.
  bool saveRawImage{true};     ///< Save the raw data next to each picture.
  std::map<std::string, std::string> steps;  ///< Values of the <tt>step.*</tt> keys.

  // Command line only
  std::string file;         ///< Configuration file in use.
  std::string replayFile;   ///< Recording to replay instead of connecting to a sonar.
  bool loop{true};          ///< Start the recording again at its end.
  bool controls{true};      ///< OpenCV viewer: open the control window.
};

/**
 *  \brief Read a configuration file ("key: value" lines, with # comments).
 *  \param[in] path File.
 *  \param[in,out] config Updated with the values of the file.
 *  \param[out] warnings Unknown keys and invalid values, which are ignored.
 *  \throws std::runtime_error if the file cannot be read.
 */
void loadConfig(const std::string& path, AppConfig& config, std::vector<std::string>& warnings);
/**
 *  \brief Write a configuration file.
 *  \param[in] path File; its folder is created.
 *  \param[in] config Values.
 *  \throws std::runtime_error if the file cannot be written.
 */
void saveConfig(const std::string& path, const AppConfig& config);
/** \return File read when none is given: <tt>~/.config/oculus_app/oculus_app.yaml</tt>. */
std::string userConfigPath();

/** \brief Set the steps from the <tt>step.*</tt> values. \param[in] config Values. \param[in,out] steps Steps.
 *  \param[out] warnings Unknown keys and invalid values. */
void applyStepConfig(const AppConfig& config, ProcessingSteps& steps, std::vector<std::string>& warnings);
/** \brief Store the state of the steps. \param[in] steps Steps. \param[in,out] config Receives the values. */
void storeStepConfig(const ProcessingSteps& steps, AppConfig& config);

/**
 *  \brief Build the configuration from the user file and the command line.
 *  \param[in] argc Number of arguments.
 *  \param[in] argv Arguments.
 *  \param[in] description First line of the help.
 *  \param[out] config Result.
 *  \param[out] exitCode Exit code when the program must end.
 *  \return False if the program must end (help or error, already printed).
 */
bool parseCommandLine(int argc, char** argv, const std::string& description, AppConfig& config, int& exitCode);

}  // namespace oculus_app
