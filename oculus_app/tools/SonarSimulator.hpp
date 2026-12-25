// SPDX-License-Identifier: MIT
/**
 *  \file SonarSimulator.hpp
 *  \brief Simulated Oculus M3000d on the local computer, to use the application without the sonar.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <oculus_driver/Oculus.h>

namespace oculus_app {

/** \brief Options of the simulator. */
struct SimulatorOptions {
  int rows{256};             ///< Range rows of each ping.
  double temperature{20.0};  ///< Reported temperature [deg C].
  bool verbose{false};       ///< Print the received commands.
};

/**
 *  \class SonarSimulator
 *  \brief Speaks the protocol of the sonar: UDP status messages, TCP commands and pings.
 *
 *  It only listens on 127.0.0.1. It follows the commands as the sonar does: ping rate, network speed
 *  cap, range, gain (40 + 0.6 x gain at 3.0 MHz), beams, 8 or 16 bits, standby. The image is
 *  invented: noise, a wall, fixed and moving objects.
 */
class SonarSimulator {
public:
  /** \param[in] options Options. */
  explicit SonarSimulator(const SimulatorOptions& options = {});
  ~SonarSimulator();
  SonarSimulator(const SonarSimulator&) = delete;
  SonarSimulator& operator=(const SonarSimulator&) = delete;

  /** \brief Open the ports and start. \throws std::runtime_error if the port is already used. */
  void start();
  /** \brief Close the connection and stop. */
  void stop();
  /** \brief Close the connection with the client, as if the cable was unplugged. */
  void dropClient() { drop_ = true; }

  std::atomic<double> temperature;            ///< Reported temperature [deg C]; can be changed at any time.
  std::atomic<double> maxAcceptedRange{1e9};  ///< Larger ranges are ignored, to test a refused setting.
  std::atomic<uint64_t> pingsSent{0};         ///< Pings sent.
  std::atomic<uint64_t> commands{0};          ///< Commands received.
  std::atomic<bool> standby{true};            ///< The last command asked for standby, or no command arrived.

private:
  void statusLoop();
  void serverLoop();
  void serveClient(int client);
  std::vector<uint8_t> makePing(const OculusSimpleFireMessage& fire, double time);

  const SimulatorOptions options_;    ///< Options.
  std::atomic<bool> quit_{false};     ///< The threads must end.
  std::atomic<bool> drop_{false};     ///< The client must be disconnected.
  int server_{-1};                    ///< Listening TCP socket.
  uint32_t pingId_{0};                ///< Number of the next ping.
  uint32_t random_{0x9e3779b9u};      ///< State of the noise generator.
  std::thread statusThread_, serverThread_;  ///< Threads of the two loops.
};

}  // namespace oculus_app
