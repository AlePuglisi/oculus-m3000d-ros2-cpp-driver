// SPDX-License-Identifier: MIT
/**
 *  \file oculus_simulator.cpp
 *  \brief Program that simulates a sonar on this computer, until Ctrl-C.
 */
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

#include "SonarSimulator.hpp"

namespace {
volatile std::sig_atomic_t stopRequested = 0;
void onSignal(int) { stopRequested = 1; }
}  // namespace

int main(int argc, char** argv) {
  oculus_app::SimulatorOptions options;
  options.verbose = true;
  for (int i = 1; i < argc; ++i) {
    const std::string option = argv[i];
    if (option == "--rows" && i + 1 < argc) {
      options.rows = std::atoi(argv[++i]);
    } else if (option == "--temperature" && i + 1 < argc) {
      options.temperature = std::atof(argv[++i]);
    } else {
      std::cout << "Simulated Oculus M3000d on this computer (127.0.0.1), with an invented image.\n\n"
                << "Usage: " << argv[0] << " [--rows N] [--temperature DEGREES]\n";
      return option == "-h" || option == "--help" ? 0 : 2;
    }
  }
  if (options.rows < 16 || options.rows > 4096) {
    std::cerr << "--rows must be between 16 and 4096" << std::endl;
    return 2;
  }
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  try {
    oculus_app::SonarSimulator simulator(options);
    simulator.start();
    std::cout << "Simulated sonar ready. Start oculus_gui or oculus_cv_viewer in another terminal (Ctrl-C to stop)."
              << std::endl;
    while (!stopRequested) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }
  return 0;
}
