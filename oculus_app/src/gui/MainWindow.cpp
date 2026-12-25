// SPDX-License-Identifier: MIT
/**
 *  \file MainWindow.cpp
 *  \brief Implementation of oculus_app::MainWindow and of the helpers of the Qt programs.
 */
#include "oculus_app/gui/MainWindow.hpp"

#include <csignal>

#include <QAction>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QPalette>
#include <QStatusBar>
#include <QStyleFactory>
#include <QTimer>

namespace oculus_app {

MainWindow::MainWindow(SonarStream& stream) {
  setWindowTitle(tr("Oculus sonar"));
  view_ = new SonarView(stream);
  panel_ = new ControlPanel(stream);
  panel_->setMaximumWidth(420);
  auto* content = new QWidget;
  auto* layout = new QHBoxLayout(content);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(view_, 1);
  layout->addWidget(panel_);
  setCentralWidget(content);

  cursor_ = new QLabel;
  measures_ = new QLabel;
  statusBar()->addWidget(cursor_);
  statusBar()->addPermanentWidget(measures_);
  connect(view_, &SonarView::cursorMoved, cursor_, &QLabel::setText);
  connect(panel_, &ControlPanel::infoUpdated, this, &MainWindow::showInfo);
  makeMenus();
}

void MainWindow::makeMenus() {
  const auto add = [this](QMenu* menu, const QString& text, const QKeySequence& key, auto slot) {
    auto* action = menu->addAction(text);
    action->setShortcut(key);
    connect(action, &QAction::triggered, panel_, slot);
  };
  QMenu* file = menuBar()->addMenu(tr("&File"));
  add(file, tr("Start / stop pinging"), Qt::Key_Space, &ControlPanel::toggleRunning);
  file->addSeparator();
  add(file, tr("Save image"), Qt::Key_S, &ControlPanel::saveImage);
  add(file, tr("Start / stop video"), Qt::Key_V, &ControlPanel::toggleVideo);
  add(file, tr("Start / stop raw recording"), Qt::Key_R, &ControlPanel::toggleRaw);
  add(file, tr("Folder of the recordings..."), QKeySequence(), &ControlPanel::chooseFolder);
  file->addSeparator();
  add(file, tr("Save the settings as default"), QKeySequence::Save, &ControlPanel::saveSettings);
  auto* quit = file->addAction(tr("Quit"));
  quit->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
  connect(quit, &QAction::triggered, this, &QWidget::close);

  QMenu* view = menuBar()->addMenu(tr("&View"));
  add(view, tr("Grid"), Qt::Key_G, &ControlPanel::toggleGrid);
  add(view, tr("Information in the image"), Qt::Key_I, &ControlPanel::toggleInfo);
  auto* controls = view->addAction(tr("Control panel"));
  controls->setShortcut(Qt::Key_P);
  connect(controls, &QAction::triggered, this, [this] { panel_->setVisible(!panel_->isVisible()); });
  auto* full = view->addAction(tr("Full screen"));
  full->setShortcut(Qt::Key_F11);
  connect(full, &QAction::triggered, this, [this] { isFullScreen() ? showNormal() : showFullScreen(); });
}

void MainWindow::showInfo(const StreamInfo& info) {
  measures_->setText(tr("%1 pings/s   displayed %2/s   %3 Mbit/s   processing %4 ms")
                         .arg(info.pingRateHz, 0, 'f', 1)
                         .arg(info.displayRateHz, 0, 'f', 1)
                         .arg(info.megabitsPerS, 0, 'f', 1)
                         .arg(info.processingMs, 0, 'f', 0));
}

namespace {
volatile std::sig_atomic_t signalReceived = 0;
void onSignal(int) { signalReceived = 1; }
}  // namespace

void quitOnSignals(QObject* parent) {
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  auto* timer = new QTimer(parent);  // a signal handler cannot call Qt: check a flag instead
  QObject::connect(timer, &QTimer::timeout, parent, [] {
    if (signalReceived) QApplication::quit();
  });
  timer->start(100);
}

void applyDarkStyle() {
  QApplication::setStyle(QStyleFactory::create("Fusion"));
  QPalette p;
  const QColor window(37, 40, 44), base(27, 29, 32), text(222, 224, 226), disabled(125, 128, 132), accent(214, 132, 40);
  p.setColor(QPalette::Window, window);
  p.setColor(QPalette::WindowText, text);
  p.setColor(QPalette::Base, base);
  p.setColor(QPalette::AlternateBase, window);
  p.setColor(QPalette::Text, text);
  p.setColor(QPalette::Button, QColor(52, 56, 61));
  p.setColor(QPalette::ButtonText, text);
  p.setColor(QPalette::ToolTipBase, base);
  p.setColor(QPalette::ToolTipText, text);
  p.setColor(QPalette::Highlight, accent);
  p.setColor(QPalette::HighlightedText, Qt::black);
  for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
    p.setColor(QPalette::Disabled, role, disabled);
  }
  QApplication::setPalette(p);
}

}  // namespace oculus_app
