// SPDX-License-Identifier: MIT
/**
 *  \file SonarView.hpp
 *  \brief Qt widget that shows the sonar picture.
 */
#pragma once

#include <atomic>

#include <QWidget>

#include "oculus_app/SonarStream.hpp"

namespace oculus_app {

/**
 *  \class SonarView
 *  \brief Paints the last frame and reports the position of the mouse in range and bearing.
 *
 *  The processing thread draws the picture at the size of this widget, so the user interface thread
 *  only copies it to the screen. If this thread is busy, the pictures in between are skipped.
 */
class SonarView : public QWidget {
  Q_OBJECT

public:
  /** \param[in] stream Stream to show; the widget sets its frame callback. \param[in] parent Parent. */
  explicit SonarView(SonarStream& stream, QWidget* parent = nullptr);
  /** \return Preferred size. */
  QSize sizeHint() const override { return {1000, 760}; }

signals:
  /** \brief The mouse moved. \param[in] text Range and bearing under the mouse, or empty. */
  void cursorMoved(const QString& text);

protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;

private:
  SonarStream& stream_;                     ///< Stream to show.
  std::atomic<bool> updatePending_{false};  ///< A repaint is already requested: do not queue another one.
  FramePtr frame_;                          ///< Frame on the screen.
};

}  // namespace oculus_app
