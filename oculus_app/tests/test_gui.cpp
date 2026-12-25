// SPDX-License-Identifier: MIT
/**
 *  \file test_gui.cpp
 *  \brief Test of the Qt window with a simulated sonar, without a display.
 *
 *  Usage: oculus_test_gui [screenshot.png]
 */
#include <filesystem>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QGroupBox>
#include <QPushButton>
#include <QTabWidget>

#include "SonarSimulator.hpp"
#include "check.hpp"
#include "oculus_app/gui/MainWindow.hpp"

using namespace oculus_app;

namespace {

/** \brief Run the Qt events until a condition is true. */
bool waitGui(const std::function<bool()>& condition, double seconds) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < seconds * 1000) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
    if (condition()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return condition();
}

void runGui(double seconds) {
  waitGui([] { return false; }, seconds);
}

QPushButton* button(const QWidget& parent, const QString& text) {
  for (QPushButton* b : parent.findChildren<QPushButton*>()) {
    if (b->text() == text) return b;
  }
  std::cerr << "no button \"" << text.toStdString() << "\"" << std::endl;
  ++failures;
  static QPushButton none;
  return &none;
}

QDoubleSpinBox* box(const QWidget& parent, const QString& suffix) {
  for (QDoubleSpinBox* b : parent.findChildren<QDoubleSpinBox*>()) {
    if (b->suffix() == suffix) return b;
  }
  ++failures;
  static QDoubleSpinBox none;
  return &none;
}

QComboBox* combo(const QWidget& parent, const QString& entry) {
  for (QComboBox* c : parent.findChildren<QComboBox*>()) {
    if (c->findText(entry) >= 0) return c;
  }
  ++failures;
  static QComboBox none;
  return &none;
}

}  // namespace

int main(int argc, char** argv) {
  setUpThreads();
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication application(argc, argv);
  applyDarkStyle();

  const auto folder = std::filesystem::temp_directory_path() / "oculus_app_test_gui";
  std::filesystem::remove_all(folder);
  AppConfig config;
  config.outputFolder = folder.string();
  config.live.startRunning = false;
  config.sonar.networkSpeed = 0;
  config.sonar.pingRate = 2;
  SonarSimulator sonar;
  sonar.start();
  {
    SonarStream stream(config);
    MainWindow window(stream);
    window.resize(1300, 860);
    window.show();
    stream.start();
    const auto info = [&] { return stream.info(); };
    const auto settled = [&] { return info().source.link == LinkState::Pinging && !info().source.settingsPending; };

    CHECK(waitGui([&] { return info().source.link == LinkState::Standby && !info().source.settingsPending; }, 6));
    runGui(0.4);
    CHECK(sonar.pingsSent == 0);
    button(window, "Start pinging")->click();
    CHECK(waitGui(settled, 4));

    // Change the settings with the widgets
    combo(window, "1.2 MHz, wide")->setCurrentIndex(combo(window, "1.2 MHz, wide")->findText("1.2 MHz, wide"));
    CHECK_NEAR(box(window, " m")->maximum(), 30.0, 1e-6);  // the maximum range follows the frequency
    box(window, " m")->setValue(10.0);
    box(window, " %")->setValue(65.0);
    CHECK(waitGui([&] {
      const SonarSettings s = info().source.settings;
      return settled() && s.frequencyMode == 1 && std::fabs(s.range - 10.0) < 0.01 && std::fabs(s.gainPercent - 65.0) < 0.1;
    }, 5));
    runGui(1.0);
    CHECK_NEAR(box(window, " m")->value(), 10.0, 1e-6);
    CHECK_NEAR(stream.latestFrame()->ping->range, 10.0, 1e-6);

    // Refused by the sonar: the widget goes back to the value in use
    sonar.maxAcceptedRange = 12.0;
    box(window, " m")->setValue(28.0);
    CHECK(waitGui([&] { return settled() && std::fabs(box(window, " m")->value() - 10.0) < 0.01; }, 8));
    sonar.maxAcceptedRange = 1e9;

    // Back to 3.0 MHz: the range is limited to 5 m
    combo(window, "1.2 MHz, wide")->setCurrentIndex(combo(window, "1.2 MHz, wide")->findText("3.0 MHz, narrow"));
    CHECK(waitGui([&] { return settled() && info().source.settings.frequencyMode == 2; }, 5));
    CHECK_NEAR(info().source.settings.range, 5.0, 1e-6);
    combo(window, "1.2 MHz, wide")->setCurrentIndex(0);
    box(window, " m")->setValue(10.0);
    CHECK(waitGui([&] { return settled() && std::fabs(info().source.settings.range - 10.0) < 0.01; }, 5));

    // Display and processing
    for (QCheckBox* check : window.findChildren<QCheckBox*>()) {
      if (check->text().startsWith("Grid")) check->click();
    }
    CHECK(!stream.view().grid);
    for (QCheckBox* check : window.findChildren<QCheckBox*>()) {
      if (check->text().startsWith("Grid")) check->click();
    }
    CHECK(stream.view().grid);
    for (QGroupBox* group : window.findChildren<QGroupBox*>()) {
      if (group->title() == "Median filter") group->setChecked(true);
    }
    CHECK(stream.steps()[2]->enabled());

    // The picture has the size of the widget
    const auto* view = window.findChild<SonarView*>();
    CHECK(view && waitGui([&] {
      const cv::Size size = stream.latestFrame()->picture.size();
      return size.width == view->width() && size.height == view->height();
    }, 2));

    // Recording buttons
    button(window, "Record video")->click();
    button(window, "Record raw")->click();
    button(window, "Save image")->click();
    runGui(1.5);
    if (argc > 1) window.grab().save(argv[1]);

    // The user interface stops for 3 s: the reception and the raw recording do not notice it
    const uint64_t before = info().received;
    std::this_thread::sleep_for(std::chrono::seconds(3));
    const uint64_t during = info().received - before;
    CHECK_NEAR(static_cast<double>(during), 120.0, 8.0);
    CHECK_NEAR(info().pingRateHz, 40.0, 3.0);
    CHECK(info().raw.dropped == 0 && info().video.dropped == 0);
    runGui(0.5);
    button(window, "Stop video")->click();
    button(window, "Stop raw")->click();
    CHECK(waitGui([&] { return !info().video.active && !info().raw.active; }, 2));
    button(window, "Stop pinging (standby)")->click();
    CHECK(waitGui([&] { return sonar.standby.load(); }, 3));
    window.hide();
    stream.stop();
  }
  int images = 0, videos = 0, raws = 0;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    images += entry.path().extension() == ".png";
    videos += entry.path().extension() == ".mp4";
    raws += entry.path().extension() == ".oculus";
  }
  CHECK(images == 2 && videos == 1 && raws == 1);
  sonar.stop();
  std::filesystem::remove_all(folder);
  return report("gui");
}
