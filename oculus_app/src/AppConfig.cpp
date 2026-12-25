// SPDX-License-Identifier: MIT
/**
 *  \file AppConfig.cpp
 *  \brief Configuration file and command line.
 */
#include "oculus_app/AppConfig.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "oculus_app/Overlay.hpp"
#include "oculus_app/Recorder.hpp"

namespace oculus_app {
namespace {

// Conversion of the values; the parsers return false on invalid text

bool parse(const std::string& text, double& out) {
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  if (text.empty() || *end != '\0' || !std::isfinite(value)) return false;
  out = value;
  return true;
}
bool parse(const std::string& text, int& out) {
  double value;
  if (!parse(text, value) || value != std::floor(value) || std::fabs(value) > 1e9) return false;
  out = static_cast<int>(value);
  return true;
}
bool parse(const std::string& text, bool& out) {
  std::string lower = text;
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
  if (lower == "true" || lower == "yes" || lower == "on" || lower == "1") return out = true, true;
  if (lower == "false" || lower == "no" || lower == "off" || lower == "0") return out = false, true;
  return false;
}
bool parse(const std::string& text, std::string& out) {
  if (text.empty()) return false;
  out = text;
  return true;
}

std::string print(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.10g", value);
  return text;
}
std::string print(int value) { return std::to_string(value); }
std::string print(bool value) { return value ? "true" : "false"; }
std::string print(const std::string& value) { return '"' + value + '"'; }

/** \brief One key of the configuration file, linked to its variable. */
struct Key {
  std::string name;
  std::string comment;
  std::function<bool(const std::string&)> set;
  std::function<std::string()> get;
};

template <typename T>
Key entry(std::string name, T& variable, std::string comment) {
  return {std::move(name), std::move(comment), [&variable](const std::string& text) { return parse(text, variable); },
          [&variable] { return print(variable); }};
}

/** \brief Keys of the file, in order. A key without a name is a section title. */
std::vector<Key> keysOf(AppConfig& c) {
  const auto title = [](std::string text) { return Key{"", std::move(text), nullptr, nullptr}; };
  Key palette;
  palette.name = "palette";
  for (const std::string& name : paletteNames()) palette.comment += (palette.comment.empty() ? "" : ", ") + name;
  palette.set = [&c](const std::string& text) {
    const auto& names = paletteNames();
    const auto found = std::find(names.begin(), names.end(), text);
    if (found == names.end()) return false;
    c.view.palette = static_cast<int>(found - names.begin());
    return true;
  };
  palette.get = [&c] { return paletteNames().at(static_cast<std::size_t>(c.view.palette)); };

  return {
      title("Sonar (same names and values as the ROS2 driver)"),
      entry("frequency_mode", c.sonar.frequencyMode, "1: 1.2 MHz, wide aperture. 2: 3.0 MHz, narrow aperture"),
      entry("range", c.sonar.range, "[m] 0.3 to 30 at 1.2 MHz, 0.3 to 5 at 3.0 MHz (M3000d)"),
      entry("gain_percent", c.sonar.gainPercent, "[%] 0.1 to 100"),
      entry("gamma_correction", c.sonar.gammaCorrection, "1 to 255 (255 = gamma 1.0, 127 = 0.5)"),
      entry("ping_rate", c.sonar.pingRate, "Maximum: 0: 10 Hz, 1: 15 Hz, 2: 40 Hz, 3: 5 Hz, 4: 2 Hz"),
      entry("network_speed", c.sonar.networkSpeed, "[Mbit/s] cap on the sonar output, limits the ping rate; 0 or 255: no cap"),
      entry("nbeams", c.sonar.nbeams, "0: 256 beams, 1: 512 beams"),
      entry("bit_depth", c.sonar.bitDepth, "8 or 16 bits per sample; 8 halves the size of a ping"),
      entry("gain_assist", c.sonar.gainAssist, "Only at 1.2 MHz"),
      entry("use_salinity", c.sonar.useSalinity, "true: sound speed computed by the sonar from the salinity"),
      entry("salinity", c.sonar.salinity, "[ppt] 0: fresh water, about 35: sea"),
      entry("sound_speed", c.sonar.soundSpeed, "[m/s] 1400 to 1600, used when use_salinity is false"),
      title("Behaviour"),
      entry("run", c.live.startRunning, "Ping as soon as the sonar is connected; false: start in standby"),
      entry("standby_on_exit", c.live.standbyOnExit, "Stop the pings when the application closes"),
      entry("temperature_warn", c.live.temperatureWarn, "[deg C] warning above this temperature"),
      entry("temperature_stop", c.live.temperatureStop, "[deg C] standby above this temperature"),
      title("Display (no effect on the sonar nor on the raw data)"),
      entry("grid", c.view.grid, "Range arcs with their distance, and bearing lines"),
      entry("info", c.view.info, "Measured ping rate and bandwidth, range... in the corner"),
      entry("polar_view", c.view.polar, "true: bearing/range image instead of the fan"),
      entry("mirror", c.view.mirror, "Swap left and right (sonar mounted upside down)"),
      entry("range_down", c.view.rangeDown, "Sonar at the top of the picture"),
      palette,
      entry("auto_level", c.view.autoLevel, "Adapt the brightness to the image"),
      entry("brightness", c.view.brightness, "0.1 to 10"),
      entry("gamma", c.view.gamma, "0.2 to 3; below 1, weak echoes become brighter"),
      entry("width", c.width, "[pixels] size of the picture at the start"),
      entry("height", c.height, "[pixels]"),
      title("Files"),
      entry("output_folder", c.outputFolder, "Pictures, videos and raw data"),
      entry("video_fps", c.videoFps, "Frame rate of the videos, 1 to 60"),
      entry("save_raw_image", c.saveRawImage, "Save the raw data next to each picture"),
  };
}

std::string trimmed(const std::string& text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return "";
  return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

/** \brief Value without its comment and quotes. */
std::string valueOf(const std::string& text) {
  const std::string value = trimmed(text);
  if (!value.empty() && (value[0] == '"' || value[0] == '\'')) {
    const auto end = value.find(value[0], 1);
    if (end != std::string::npos) return value.substr(1, end - 1);
  }
  if (!value.empty() && value[0] == '#') return "";
  return trimmed(value.substr(0, value.find(" #")));
}

void fixRanges(AppConfig& c) {
  // The range depends on the connected model: it is checked again once the sonar is known
  c.sonar = sanitized(c.sonar, RangeLimits{200.0, 200.0});
  c.view.brightness = std::clamp(c.view.brightness, 0.1, 10.0);
  c.view.gamma = std::clamp(c.view.gamma, 0.2, 3.0);
  c.width = std::clamp(c.width, 160, 7680);
  c.height = std::clamp(c.height, 120, 4320);
  c.videoFps = std::clamp(c.videoFps, 1.0, 60.0);
}

}  // namespace

void loadConfig(const std::string& path, AppConfig& config, std::vector<std::string>& warnings) {
  std::ifstream file(path);
  if (!file || std::filesystem::is_directory(path)) throw std::runtime_error("cannot read " + path);
  const std::vector<Key> keys = keysOf(config);
  std::string line;
  for (int number = 1; std::getline(file, line); ++number) {
    line = trimmed(line);
    if (line.empty() || line[0] == '#' || line[0] == '%' || line == "---") continue;
    const std::string place = path + ":" + std::to_string(number) + ": ";
    const auto colon = line.find(':');
    if (colon == std::string::npos) {
      warnings.push_back(place + "expected \"key: value\"");
      continue;
    }
    const std::string name = trimmed(line.substr(0, colon));
    const std::string value = valueOf(line.substr(colon + 1));
    if (name.rfind("step.", 0) == 0) {
      config.steps[name] = value;  // checked by applyStepConfig()
      continue;
    }
    const auto key = std::find_if(keys.begin(), keys.end(), [&](const Key& k) { return !k.name.empty() && k.name == name; });
    if (key == keys.end()) {
      warnings.push_back(place + "unknown key \"" + name + "\"");
    } else if (!key->set(value)) {
      warnings.push_back(place + "invalid value for " + name + ": \"" + value + "\"");
    }
  }
  fixRanges(config);
}

void saveConfig(const std::string& path, const AppConfig& config) {
  AppConfig copy = config;
  std::ostringstream text;
  text << "# Configuration of oculus_gui and oculus_cv_viewer: one \"key: value\" per line.\n";
  for (const Key& key : keysOf(copy)) {
    if (key.name.empty()) {
      text << "\n# --- " << key.comment << "\n";
    } else {
      const std::string line = key.name + ": " + key.get();
      text << line << std::string(line.size() < 34 ? 34 - line.size() : 1, ' ') << "# " << key.comment << "\n";
    }
  }
  text << "\n# --- Processing steps (see the Processing tab)\n";
  for (const auto& [name, value] : copy.steps) text << name << ": " << value << "\n";

  const std::filesystem::path target(path);
  std::error_code error;
  if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path(), error);
  std::ofstream file(path);
  file << text.str();
  file.close();
  if (!file) throw std::runtime_error("cannot write " + path);
}

std::string userConfigPath() {
  const char* folder = std::getenv("XDG_CONFIG_HOME");
  return (folder && *folder ? std::string(folder) : expandHome("~/.config")) + "/oculus_app/oculus_app.yaml";
}

void applyStepConfig(const AppConfig& config, ProcessingSteps& steps, std::vector<std::string>& warnings) {
  for (const auto& [name, text] : config.steps) {
    bool known = false, valid = false;
    for (const auto& step : steps) {
      const std::string prefix = "step." + step->key() + ".";
      if (name.rfind(prefix, 0) != 0) continue;
      const std::string field = name.substr(prefix.size());
      if (field == "enabled") {
        bool enabled = false;
        known = true;
        valid = parse(text, enabled);
        if (valid) step->setEnabled(enabled);
      }
      for (StepParameter& parameter : step->parameters()) {
        if (field != parameter.key) continue;
        double value = 0.0;
        known = true;
        valid = parse(text, value);
        if (valid) parameter.value = std::clamp(value, parameter.min, parameter.max);
      }
    }
    if (!known) {
      warnings.push_back("Configuration: unknown key \"" + name + "\"");
    } else if (!valid) {
      warnings.push_back("Configuration: invalid value for " + name + ": \"" + text + "\"");
    }
  }
}

void storeStepConfig(const ProcessingSteps& steps, AppConfig& config) {
  config.steps.clear();
  for (const auto& step : steps) {
    const std::string prefix = "step." + step->key() + ".";
    config.steps[prefix + "enabled"] = print(step->enabled());
    for (const StepParameter& parameter : step->parameters()) config.steps[prefix + parameter.key] = print(parameter.get());
  }
}

bool parseCommandLine(int argc, char** argv, const std::string& description, AppConfig& config, int& exitCode) {
  const std::string program = std::filesystem::path(argv[0]).filename().string();
  const auto fail = [&](const std::string& message) {
    std::cerr << program << ": " << message << "\nTry '" << program << " --help'." << std::endl;
    exitCode = 2;
    return false;
  };

  exitCode = 0;
  std::string saveTo;
  std::vector<std::pair<std::string, std::string>> options;
  for (int i = 1; i < argc; ++i) {
    const std::string option = argv[i];
    if (option == "-h" || option == "--help") {
      std::cout << description << "\n\nUsage: " << program << " [options]\n\n"
                << "  -c, --config FILE    configuration file (default: " << userConfigPath() << ", if it exists)\n"
                << "  -r, --replay FILE    replay a .oculus recording instead of connecting to a sonar\n"
                << "      --once           stop at the end of the recording instead of starting again\n"
                << "  -s, --standby        do not ping until started by the user\n"
                << "  -o, --output FOLDER  folder of the pictures, videos and raw data\n"
                << "      --size WxH       size of the picture, for example 1200x900\n"
                << "      --no-controls    oculus_cv_viewer: only the image window, without the control window\n"
                << "      --save-config FILE  write a configuration file with the current values and exit\n"
                << "  -h, --help           this text\n";
      return false;
    }
    const bool flag = option == "--once" || option == "-s" || option == "--standby" || option == "--no-controls";
    const bool valued = option == "-c" || option == "--config" || option == "-r" || option == "--replay" ||
                        option == "-o" || option == "--output" || option == "--size" || option == "--save-config";
    if (!flag && !valued) return fail("unknown option " + option);
    if (valued && i + 1 >= argc) return fail("missing value for " + option);
    options.emplace_back(option, valued ? argv[++i] : "");
  }

  // The file first, so that the command line has the priority
  for (const auto& [option, value] : options) {
    if (option == "-c" || option == "--config") config.file = expandHome(value);
  }
  const bool explicitFile = !config.file.empty();
  if (!explicitFile) config.file = userConfigPath();
  if (explicitFile || std::filesystem::exists(config.file)) {
    std::vector<std::string> warnings;
    try {
      loadConfig(config.file, config, warnings);
    } catch (const std::exception& e) {
      return fail(e.what());
    }
    std::cout << "Configuration: " << config.file << std::endl;
    for (const std::string& warning : warnings) std::cerr << "[warning] " << warning << std::endl;
  }

  for (const auto& [option, value] : options) {
    if (option == "-r" || option == "--replay") {
      config.replayFile = expandHome(value);
      if (!std::filesystem::is_regular_file(config.replayFile)) return fail("cannot find " + value);
    } else if (option == "--once") {
      config.loop = false;
    } else if (option == "-s" || option == "--standby") {
      config.live.startRunning = false;
    } else if (option == "-o" || option == "--output") {
      config.outputFolder = value;
    } else if (option == "--no-controls") {
      config.controls = false;
    } else if (option == "--save-config") {
      saveTo = expandHome(value);
    } else if (option == "--size") {
      int width = 0, height = 0;
      char extra = 0;
      if (std::sscanf(value.c_str(), "%dx%d%c", &width, &height, &extra) != 2 || width <= 0 || height <= 0) {
        return fail("invalid size " + value + ", expected for example 1200x900");
      }
      config.width = width;
      config.height = height;
    }
  }
  fixRanges(config);

  if (!saveTo.empty()) {
    try {
      ProcessingSteps steps = makeProcessingSteps();
      std::vector<std::string> warnings;
      applyStepConfig(config, steps, warnings);
      storeStepConfig(steps, config);
      saveConfig(saveTo, config);
      std::cout << "Written: " << saveTo << std::endl;
    } catch (const std::exception& e) {
      return fail(e.what());
    }
    return false;
  }
  return true;
}

}  // namespace oculus_app
