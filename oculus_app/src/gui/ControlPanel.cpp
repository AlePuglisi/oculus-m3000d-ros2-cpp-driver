// SPDX-License-Identifier: MIT
/**
 *  \file ControlPanel.cpp
 *  \brief Implementation of oculus_app::ControlPanel.
 */
#include "oculus_app/gui/ControlPanel.hpp"

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>

#include "oculus_app/Overlay.hpp"
#include "oculus_app/gui/SliderRow.hpp"

namespace oculus_app {
namespace {

constexpr int kSendDelayMs = 120;      ///< Between a change and its command.
constexpr int kFollowDelayMs = 700;    ///< After a change, before following the values of the sonar.

/** \brief Ignores the mouse wheel on the controls without focus: it scrolls the panel instead. */
class WheelFilter : public QObject {
public:
  using QObject::QObject;
  bool eventFilter(QObject* object, QEvent* event) override {
    if (event->type() != QEvent::Wheel) return QObject::eventFilter(object, event);
    const auto* widget = qobject_cast<QWidget*>(object);
    if (!widget || widget->hasFocus()) return false;
    event->ignore();
    return true;
  }
};

QScrollArea* scrollable(QWidget* content) {
  auto* area = new QScrollArea;
  area->setWidget(content);
  area->setWidgetResizable(true);
  area->setFrameShape(QFrame::NoFrame);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto* filter = new WheelFilter(area);
  for (QWidget* child : content->findChildren<QWidget*>()) {
    if (qobject_cast<QAbstractSpinBox*>(child) || qobject_cast<QSlider*>(child) || qobject_cast<QComboBox*>(child)) {
      child->setFocusPolicy(Qt::StrongFocus);
      child->installEventFilter(filter);
    }
  }
  return area;
}

/** \brief Combo box whose entries hold the value of the setting. */
QComboBox* makeCombo(const std::vector<std::pair<QString, int>>& entries) {
  auto* combo = new QComboBox;
  for (const auto& [text, value] : entries) combo->addItem(text, value);
  return combo;
}

void showCombo(QComboBox* combo, int value) {
  const QSignalBlocker blocker(combo);
  combo->setCurrentIndex(combo->findData(value));
}

void showCheck(QCheckBox* check, bool value) {
  const QSignalBlocker blocker(check);
  check->setChecked(value);
}

QString duration(double seconds) {
  const int s = static_cast<int>(seconds);
  return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

}  // namespace

ControlPanel::ControlPanel(SonarStream& stream, QWidget* parent) : QWidget(parent), stream_(stream) {
  setWindowTitle(tr("Oculus controls"));

  state_ = new QLabel;
  state_->setObjectName("state");
  description_ = new QLabel;
  description_->setWordWrap(true);
  measures_ = new QLabel;
  runButton_ = new QPushButton;
  runButton_->setMinimumHeight(34);
  connect(runButton_, &QPushButton::clicked, this, &ControlPanel::toggleRunning);
  lastMessage_ = new QLabel;
  lastMessage_->setWordWrap(true);
  lastMessage_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  lastMessage_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  lastMessage_->setMinimumHeight(3 * fontMetrics().height());

  auto* tabs = new QTabWidget;
  sonarTab_ = makeSonarTab();
  tabs->addTab(scrollable(sonarTab_), tr("Sonar"));
  tabs->addTab(scrollable(makeDisplayTab()), tr("Display"));
  tabs->addTab(scrollable(makeProcessingTab()), tr("Processing"));

  auto* layout = new QVBoxLayout(this);
  layout->addWidget(state_);
  layout->addWidget(description_);
  layout->addWidget(measures_);
  layout->addWidget(runButton_);
  layout->addWidget(tabs, 1);
  layout->addWidget(makeCaptureBox());
  layout->addWidget(lastMessage_);
  setMinimumWidth(360);

  sendTimer_.setSingleShot(true);
  sendTimer_.setInterval(kSendDelayMs);
  connect(&sendTimer_, &QTimer::timeout, this, &ControlPanel::sendSettings);
  connect(&refreshTimer_, &QTimer::timeout, this, &ControlPanel::refresh);
  refreshTimer_.start(200);

  showSettings(stream_.info().source);
  showView();
  refresh();
}

QWidget* ControlPanel::makeSonarTab() {
  const auto edited = [this](double) { sonarEdited(); };
  frequency_ = makeCombo({{tr("1.2 MHz, wide"), 1}, {tr("3.0 MHz, narrow"), 2}});
  range_ = new SliderRow(kMinRange, 5.0, 0.1, " m", edited);
  gain_ = new SliderRow(0.1, 100.0, 0.1, " %", edited);
  sonarGamma_ = new SliderRow(1, 255, 1, "", edited);
  sonarGamma_->setToolTip(tr("Gamma applied by the sonar. 255 = 1.0 (linear), 127 = 0.5."));
  pingRate_ = makeCombo({{tr("2 Hz"), 4}, {tr("5 Hz"), 3}, {tr("10 Hz"), 0}, {tr("15 Hz"), 1}, {tr("40 Hz"), 2}});
  pingRate_->setToolTip(tr("Maximum ping rate. The real one also depends on the range, on the size of a ping and on\n"
                           "the network speed: it is measured above."));
  networkSpeed_ = new SliderRow(0, 255, 1, " Mbit/s", edited);
  networkSpeed_->setMinimumText(tr("No limit"));
  networkSpeed_->setToolTip(tr("Limit on the data sent by the sonar. It also limits the ping rate.\n0 or 255: no limit."));
  beams_ = makeCombo({{tr("256"), 0}, {tr("512"), 1}});
  bitDepth_ = makeCombo({{tr("8 bits"), 8}, {tr("16 bits"), 16}});
  bitDepth_->setToolTip(tr("8 bits halve the size of a ping, 16 bits keep the weak echoes."));
  gainAssist_ = new QCheckBox(tr("Gain assist (1.2 MHz only)"));
  soundMode_ = makeCombo({{tr("From the salinity"), 1}, {tr("Fixed"), 0}});
  salinity_ = new SliderRow(0, 100, 0.1, " ppt", edited);
  salinity_->setToolTip(tr("0: fresh water, about 35: sea."));
  soundSpeed_ = new SliderRow(1400, 1600, 0.1, " m/s", edited);

  for (QComboBox* combo : {frequency_, pingRate_, beams_, bitDepth_, soundMode_}) {
    connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { sonarEdited(); });
  }
  connect(gainAssist_, &QCheckBox::toggled, this, [this](bool) { sonarEdited(); });

  auto* tab = new QWidget;
  auto* form = new QFormLayout(tab);
  form->addRow(tr("Frequency"), frequency_);
  form->addRow(tr("Range"), range_);
  form->addRow(tr("Gain"), gain_);
  form->addRow(tr("Gamma"), sonarGamma_);
  form->addRow(tr("Max. ping rate"), pingRate_);
  form->addRow(tr("Network speed"), networkSpeed_);
  form->addRow(tr("Beams"), beams_);
  form->addRow(tr("Samples"), bitDepth_);
  form->addRow(tr("Sound speed"), soundMode_);
  form->addRow(tr("Salinity"), salinity_);
  form->addRow(tr("Fixed speed"), soundSpeed_);
  form->addRow(gainAssist_);
  return tab;
}

QWidget* ControlPanel::makeDisplayTab() {
  const auto edited = [this](double) { viewEdited(); };
  grid_ = new QCheckBox(tr("Grid with the distances (G)"));
  infoBox_ = new QCheckBox(tr("Ping rate, bandwidth, range (I)"));
  viewMode_ = makeCombo({{tr("Fan"), 0}, {tr("Polar (bearing, range)"), 1}});
  std::vector<std::pair<QString, int>> palettes;
  for (std::size_t i = 0; i < paletteNames().size(); ++i) {
    palettes.emplace_back(QString::fromStdString(paletteNames()[i]), static_cast<int>(i));
  }
  palette_ = makeCombo(palettes);
  autoLevel_ = new QCheckBox(tr("Automatic level"));
  autoLevel_->setToolTip(tr("Adapts the white level to each image. Switch it off to keep the present level, for\n"
                            "example to compare the brightness of two images."));
  brightness_ = new SliderRow(0.1, 10.0, 0.1, "", edited);
  gamma_ = new SliderRow(0.2, 3.0, 0.05, "", edited);
  gamma_->setToolTip(tr("Below 1, the weak echoes become brighter."));
  mirror_ = new QCheckBox(tr("Swap left and right"));
  rangeDown_ = new QCheckBox(tr("Sonar at the top"));
  for (QCheckBox* check : {grid_, infoBox_, autoLevel_, mirror_, rangeDown_}) {
    connect(check, &QCheckBox::toggled, this, [this](bool) { viewEdited(); });
  }
  for (QComboBox* combo : {viewMode_, palette_}) {
    connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { viewEdited(); });
  }

  auto* tab = new QWidget;
  auto* form = new QFormLayout(tab);
  form->addRow(grid_);
  form->addRow(infoBox_);
  form->addRow(tr("View"), viewMode_);
  form->addRow(tr("Colours"), palette_);
  form->addRow(autoLevel_);
  form->addRow(tr("Brightness"), brightness_);
  form->addRow(tr("Gamma"), gamma_);
  form->addRow(mirror_);
  form->addRow(rangeDown_);
  return tab;
}

QWidget* ControlPanel::makeProcessingTab() {
  auto* tab = new QWidget;
  auto* layout = new QVBoxLayout(tab);
  auto* help = new QLabel(tr("Applied from top to bottom to the raw image. They change the display and the videos, "
                             "never the raw recording."));
  help->setWordWrap(true);
  layout->addWidget(help);
  for (const auto& pointer : stream_.steps()) {
    ProcessingStep* step = pointer.get();
    auto* box = new QGroupBox(QString::fromStdString(step->label()));
    box->setToolTip(QString::fromStdString(step->tooltip()));
    box->setCheckable(true);
    box->setChecked(step->enabled());
    connect(box, &QGroupBox::toggled, this, [this, step](bool on) {
      step->setEnabled(on);
      stream_.stepsChanged();
    });
    showSteps_.push_back([box, step] {  // a step that fails is switched off by the program
      const QSignalBlocker blocker(box);
      if (box->isChecked() != step->enabled()) box->setChecked(step->enabled());
    });
    auto* form = new QFormLayout(box);
    for (StepParameter& parameter : step->parameters()) {
      auto* row = new SliderRow(parameter.min, parameter.max, parameter.step, "", [this, &parameter](double value) {
        parameter.value = value;
        stream_.stepsChanged();
      });
      row->show(parameter.get());
      row->setToolTip(QString::fromStdString(parameter.tooltip));
      form->addRow(QString::fromStdString(parameter.label), row);
    }
    layout->addWidget(box);
  }
  layout->addStretch(1);
  return tab;
}

QWidget* ControlPanel::makeCaptureBox() {
  auto* image = new QPushButton(tr("Save image"));
  image->setToolTip(tr("Save the picture as displayed (S)"));
  videoButton_ = new QPushButton;
  videoButton_->setToolTip(tr("Video of the picture as displayed (V)"));
  rawButton_ = new QPushButton;
  rawButton_->setToolTip(tr("Record the data of the sonar in a .oculus file, which can be replayed (R)"));
  connect(image, &QPushButton::clicked, this, &ControlPanel::saveImage);
  connect(videoButton_, &QPushButton::clicked, this, &ControlPanel::toggleVideo);
  connect(rawButton_, &QPushButton::clicked, this, &ControlPanel::toggleRaw);
  auto* withRaw = new QCheckBox(tr("Save the raw data with each image"));
  withRaw->setChecked(stream_.currentConfig().saveRawImage);
  connect(withRaw, &QCheckBox::toggled, this, [this](bool on) { stream_.setSaveRawImage(on); });
  captureState_ = new QLabel;
  captureState_->setWordWrap(true);
  folder_ = new QLabel;
  folder_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  auto* change = new QPushButton(tr("Folder..."));
  connect(change, &QPushButton::clicked, this, &ControlPanel::chooseFolder);

  auto* box = new QGroupBox(tr("Recording"));
  auto* layout = new QVBoxLayout(box);
  auto* buttons = new QHBoxLayout;
  buttons->addWidget(image);
  buttons->addWidget(videoButton_);
  buttons->addWidget(rawButton_);
  layout->addLayout(buttons);
  layout->addWidget(withRaw);
  layout->addWidget(captureState_);
  auto* place = new QHBoxLayout;
  place->addWidget(folder_, 1);
  place->addWidget(change);
  layout->addLayout(place);
  return box;
}

// ---------------------------------------------------------------------------------------------
// Program to widgets
// ---------------------------------------------------------------------------------------------

void ControlPanel::refresh() {
  const StreamInfo info = stream_.info();
  const SourceStatus& source = info.source;

  const char* color = "#d0a030";  // searching, standby
  if (source.link == LinkState::Pinging) color = "#50c060";
  if (source.link == LinkState::Error || source.link == LinkState::Overheated) color = "#e05050";
  QString state = QString::fromStdString(toString(source.link));
  if (!source.live && source.link != LinkState::Error && source.link != LinkState::Finished) {
    state = source.running ? tr("Replay") : tr("Replay (paused)");
  }
  if (source.settingsPending && source.link == LinkState::Pinging) state += tr(", applying the settings");
  state_->setText(QString("<span style='color:%1; font-size:large'>&#9679;</span> <b>%2</b>").arg(color, state.toHtmlEscaped()));

  QString description = QString::fromStdString(source.description);
  if (source.hasTemperature) description += tr("   %1 °C").arg(source.temperature, 0, 'f', 1);
  description_->setText(description);
  measures_->setText(tr("%1 pings/s   %2 Mbit/s").arg(info.pingRateHz, 0, 'f', 1).arg(info.megabitsPerS, 0, 'f', 1));
  runButton_->setText(source.live ? (source.running ? tr("Stop pinging (standby)") : tr("Start pinging"))
                                  : (source.running ? tr("Pause") : tr("Play")));

  videoButton_->setText(info.video.active ? tr("Stop video") : tr("Record video"));
  rawButton_->setText(info.raw.active ? tr("Stop raw") : tr("Record raw"));
  QStringList captures;
  const auto describe = [&](const QString& name, const RecordingStatus& status) {
    if (!status.active) return;
    QString text = tr("<span style='color:#e05050'>&#9679;</span> %1 %2").arg(name, duration(status.seconds));
    if (status.dropped) text += tr(", %1 pings lost: disk too slow").arg(status.dropped);
    captures << text;
  };
  describe(tr("Video"), info.video);
  describe(tr("Raw"), info.raw);
  captureState_->setText(captures.isEmpty() ? tr("Not recording") : captures.join("&nbsp;&nbsp;"));
  const QString folder = QString::fromStdString(stream_.recorder().folder());
  folder_->setText(folder_->fontMetrics().elidedText(folder, Qt::ElideMiddle, 230));
  folder_->setToolTip(folder);

  sonarTab_->setEnabled(source.live);
  const bool dragging = range_->dragging() || gain_->dragging() || sonarGamma_->dragging() ||
                        networkSpeed_->dragging() || salinity_->dragging() || soundSpeed_->dragging();
  if (source.live && !source.settingsPending && !dragging && !sendTimer_.isActive() &&
      (!sinceEdit_.isValid() || sinceEdit_.elapsed() > kFollowDelayMs)) {
    showSettings(source);
  }
  for (const auto& show : showSteps_) show();

  for (const Event& event : stream_.log().since(lastEvent_)) {
    lastEvent_ = event.id;
    const QString text = QString::fromStdString(event.text);
    const bool warning = event.level != EventLevel::Info;
    lastMessage_->setText(text);
    lastMessage_->setStyleSheet(warning ? "color: #e08040" : "");
    emit message(text, warning);
  }
  emit infoUpdated(info);
}

void ControlPanel::showSettings(const SourceStatus& status) {
  const SonarSettings& s = status.settings;
  showing_ = true;
  showCombo(frequency_, s.frequencyMode);
  range_->setMaximum(status.limits.forMode(s.frequencyMode));
  range_->show(s.range);
  gain_->show(s.gainPercent);
  sonarGamma_->show(s.gammaCorrection);
  showCombo(pingRate_, s.pingRate);
  networkSpeed_->show(s.networkSpeed);
  showCombo(beams_, s.nbeams);
  showCombo(bitDepth_, s.bitDepth);
  showCheck(gainAssist_, s.gainAssist);
  gainAssist_->setEnabled(s.frequencyMode == 1);
  showCombo(soundMode_, s.useSalinity ? 1 : 0);
  salinity_->show(s.salinity);
  salinity_->setEnabled(s.useSalinity);
  soundSpeed_->show(s.soundSpeed);
  soundSpeed_->setEnabled(!s.useSalinity);
  showing_ = false;
}

void ControlPanel::showView() {
  const ViewOptions view = stream_.view();
  showing_ = true;
  showCheck(grid_, view.grid);
  showCheck(infoBox_, view.info);
  showCombo(viewMode_, view.polar ? 1 : 0);
  showCombo(palette_, view.palette);
  showCheck(autoLevel_, view.autoLevel);
  brightness_->show(view.brightness);
  gamma_->show(view.gamma);
  showCheck(mirror_, view.mirror);
  showCheck(rangeDown_, view.rangeDown);
  showing_ = false;
}

// ---------------------------------------------------------------------------------------------
// User to program
// ---------------------------------------------------------------------------------------------

void ControlPanel::sonarEdited() {
  if (showing_) return;
  // Settings that depend on another one
  const int mode = frequency_->currentData().toInt();
  range_->setMaximum(stream_.info().source.limits.forMode(mode));
  gainAssist_->setEnabled(mode == 1);
  const bool fromSalinity = soundMode_->currentData().toInt() == 1;
  salinity_->setEnabled(fromSalinity);
  soundSpeed_->setEnabled(!fromSalinity);
  sinceEdit_.start();
  if (!sendTimer_.isActive()) sendTimer_.start();
}

void ControlPanel::sendSettings() {
  SonarSettings s = stream_.info().source.settings;
  s.frequencyMode = frequency_->currentData().toInt();
  s.range = range_->value();
  s.gainPercent = gain_->value();
  s.gammaCorrection = static_cast<int>(sonarGamma_->value());
  s.pingRate = pingRate_->currentData().toInt();
  s.networkSpeed = static_cast<int>(networkSpeed_->value());
  s.nbeams = beams_->currentData().toInt();
  s.bitDepth = bitDepth_->currentData().toInt();
  s.gainAssist = gainAssist_->isChecked();
  s.useSalinity = soundMode_->currentData().toInt() == 1;
  s.salinity = salinity_->value();
  s.soundSpeed = soundSpeed_->value();
  stream_.apply(s);
}

void ControlPanel::viewEdited() {
  if (showing_) return;
  ViewOptions view;
  view.grid = grid_->isChecked();
  view.info = infoBox_->isChecked();
  view.polar = viewMode_->currentData().toInt() == 1;
  view.palette = palette_->currentData().toInt();
  view.autoLevel = autoLevel_->isChecked();
  view.brightness = brightness_->value();
  view.gamma = gamma_->value();
  view.mirror = mirror_->isChecked();
  view.rangeDown = rangeDown_->isChecked();
  stream_.setView(view);
}

void ControlPanel::toggleRunning() {
  stream_.setRunning(!stream_.info().source.running);
  refresh();
}

void ControlPanel::saveImage() { stream_.saveImage(); }

void ControlPanel::toggleVideo() {
  Recorder& recorder = stream_.recorder();
  recorder.videoStatus().active ? recorder.stopVideo() : recorder.startVideo();
  refresh();
}

void ControlPanel::toggleRaw() {
  Recorder& recorder = stream_.recorder();
  recorder.rawStatus().active ? recorder.stopRaw() : recorder.startRaw();
  refresh();
}

void ControlPanel::toggleGrid() { grid_->toggle(); }

void ControlPanel::toggleInfo() { infoBox_->toggle(); }

void ControlPanel::chooseFolder() {
  const QString folder = QFileDialog::getExistingDirectory(this, tr("Folder of the recordings"),
                                                           QString::fromStdString(stream_.recorder().folder()));
  if (!folder.isEmpty()) stream_.recorder().setFolder(folder.toStdString());
}

void ControlPanel::saveSettings() {
  const AppConfig config = stream_.currentConfig();
  try {
    saveConfig(config.file, config);
    stream_.log().info("Settings saved in " + config.file);
  } catch (const std::exception& e) {
    stream_.log().error(std::string("Settings not saved: ") + e.what());
  }
}

}  // namespace oculus_app
