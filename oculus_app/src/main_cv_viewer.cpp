// SPDX-License-Identifier: MIT
/**
 *  \file main_cv_viewer.cpp
 *  \brief oculus_cv_viewer: OpenCV window with the sonar picture, controlled from the keyboard and,
 *         if built with Qt, from a second window.
 */
#include <chrono>
#include <csignal>
#include <exception>
#include <iostream>
#include <string>

#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>

#ifdef OCULUS_HAS_CONTROLS
#include <QAbstractEventDispatcher>
#include <QApplication>
#include <QTimer>

#include "oculus_app/gui/ControlPanel.hpp"
#include "oculus_app/gui/MainWindow.hpp"
#endif

#include "oculus_app/Overlay.hpp"
#include "oculus_app/SonarStream.hpp"

namespace {

const char* const kWindow = "Oculus sonar";
volatile std::sig_atomic_t signalReceived = 0;
void onSignal(int) { signalReceived = 1; }

const char* const kKeys =
    "Keys in the image window:\n"
    "  space  start / stop pinging        s  save image\n"
    "  + -    range                       v  start / stop video\n"
    "  ] [    gain                        r  start / stop raw recording\n"
    "  m      frequency 1.2 / 3.0 MHz     g  grid\n"
    "  c      colours                     i  ping rate, bandwidth, range\n"
    "  p      fan / polar view            q  quit (or Esc)";

/** \brief OpenCV window: shows the last frame and handles the keys. Main thread only. */
class ImageWindow {
public:
  ImageWindow(oculus_app::SonarStream& stream, const cv::Size& size) : stream_(stream) {
    cv::namedWindow(kWindow, cv::WINDOW_NORMAL | cv::WINDOW_FREERATIO | cv::WINDOW_GUI_NORMAL);
    cv::resizeWindow(kWindow, size);
    cv::imshow(kWindow, oculus_app::messagePicture(size, "Waiting for the first ping"));
  }

  /** \brief Show the last frame, if it is new. */
  void draw() {
    const auto now = std::chrono::steady_clock::now();
    const bool refresh = now - lastRefresh_ > std::chrono::milliseconds(500);
    const oculus_app::FramePtr frame = stream_.latestFrame();
    if (frame && (frame->index != shown_ || refresh)) {
      shown_ = frame->index;
      const oculus_app::StreamInfo info = stream_.info();
      if (info.video.active || info.raw.active) {
        cv::Mat picture = frame->picture.clone();  // the mark is not part of the recorded picture
        cv::circle(picture, {picture.cols - 24, 24}, 9, {40, 40, 230}, cv::FILLED, cv::LINE_AA);
        cv::imshow(kWindow, picture);
      } else {
        cv::imshow(kWindow, frame->picture);
      }
    }
    if (refresh) {
      lastRefresh_ = now;
      const cv::Rect area = cv::getWindowImageRect(kWindow);  // draw at the size of the window
      if (area.width >= 160 && area.height >= 120) stream_.setPictureSize(area.width, area.height);
    }
  }

  /** \brief Draw, then process the keys. \return False when the window must close. */
  bool update() {
    draw();
    // Read all the waiting keys: outside waitKey() they would be lost
    for (int key = cv::waitKey(10); key >= 0; key = cv::waitKey(1)) {
      if (!onKey(key & 0xff)) return false;
    }
    return isOpen();
  }

private:
  /** \return False once the user closed the window. */
  static bool isOpen() {
    const double visible = cv::getWindowProperty(kWindow, cv::WND_PROP_VISIBLE);
    if (visible >= 0.0) return visible > 0.0;
    // OpenCV built with GTK cannot tell if a window is visible, but a closed one has no properties
    return cv::getWindowProperty(kWindow, cv::WND_PROP_AUTOSIZE) >= 0.0;
  }

  bool onKey(int key) {
    oculus_app::ViewOptions view = stream_.view();
    oculus_app::SonarSettings settings = stream_.info().source.settings;
    oculus_app::Recorder& recorder = stream_.recorder();
    const double rangeStep = settings.range < 4.95 ? 0.5 : settings.range < 9.95 ? 1.0 : 2.0;
    switch (key) {
      case 'q': case 27: return false;
      case ' ': stream_.setRunning(!stream_.info().source.running); return true;
      case 's': stream_.saveImage(); return true;
      case 'v': recorder.videoStatus().active ? recorder.stopVideo() : recorder.startVideo(); return true;
      case 'r': recorder.rawStatus().active ? recorder.stopRaw() : recorder.startRaw(); return true;
      case '+': case '=': settings.range += rangeStep; break;
      case '-': settings.range -= rangeStep; break;
      case ']': settings.gainPercent += 5.0; break;
      case '[': settings.gainPercent -= 5.0; break;
      case 'm': settings.frequencyMode = 3 - settings.frequencyMode; break;
      case 'g': view.grid = !view.grid; stream_.setView(view); return true;
      case 'i': view.info = !view.info; stream_.setView(view); return true;
      case 'p': view.polar = !view.polar; stream_.setView(view); return true;
      case 'c':
        view.palette = (view.palette + 1) % static_cast<int>(oculus_app::paletteNames().size());
        stream_.setView(view);
        return true;
      default: return true;
    }
    stream_.apply(settings);
    return true;
  }

  oculus_app::SonarStream& stream_;
  uint64_t shown_{0};
  /// The size of the window is only known after its first events: do not ask for it at once
  std::chrono::steady_clock::time_point lastRefresh_{std::chrono::steady_clock::now()};
};

/** \brief Run until the window is closed. \param[in] otherEvents Called at each cycle. */
template <typename F>
int run(oculus_app::SonarStream& stream, const oculus_app::AppConfig& config, F&& otherEvents) {
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  ImageWindow window(stream, cv::Size(config.width, config.height));
  stream.start();
  while (!signalReceived && window.update()) otherEvents(window);
  cv::destroyAllWindows();
  stream.stop();
  return 0;
}

int runAlone(const oculus_app::AppConfig& config) {
  oculus_app::SonarStream stream(config);
  return run(stream, config, [](ImageWindow&) {});
}

#ifdef OCULUS_HAS_CONTROLS
int runWithControls(char** argv, const oculus_app::AppConfig& config) {
  int qtArguments = 1;  // the options were already read
  QApplication application(qtArguments, argv);
  oculus_app::applyDarkStyle();
  oculus_app::SonarStream stream(config);
  oculus_app::ControlPanel panel(stream);  // closing it leaves the image window open
  panel.resize(400, 760);
  panel.show();

  // The loop of run() drives both windows. The timer keeps the image moving while a dialog of the
  // control window is open, because the dialog has its own loop.
  QTimer timer;
  timer.start(20);
  // With an OpenCV built with GTK, waitKey() runs the GLib loop, which Qt also uses: the Qt events are
  // already processed there, and processEvents() would take the keys of the image window.
  const bool sharedLoop = OCULUS_OPENCV_QT_VERSION == 0 &&
                          QAbstractEventDispatcher::instance()->inherits("QEventDispatcherGlib");
  bool connected = false;
  return run(stream, config, [&](ImageWindow& window) {
    if (!connected) QObject::connect(&timer, &QTimer::timeout, &panel, [&window] { window.draw(); });
    connected = true;
    if (sharedLoop) {
      QApplication::sendPostedEvents();
    } else {
      QApplication::processEvents();
    }
  });
}
#endif

}  // namespace

int main(int argc, char** argv) {
  oculus_app::AppConfig config;
  int exitCode = 0;
  const std::string help = std::string("Oculus sonar viewer in an OpenCV window.\n\n") + kKeys;
  if (!oculus_app::parseCommandLine(argc, argv, help, config, exitCode)) return exitCode;
  std::cout << kKeys << std::endl;
  try {
#ifdef OCULUS_HAS_CONTROLS
    if (config.controls) return runWithControls(argv, config);
#endif
    return runAlone(config);
  } catch (const std::exception& e) {
    std::cerr << "[error] " << e.what() << std::endl;
    return 1;
  }
}
