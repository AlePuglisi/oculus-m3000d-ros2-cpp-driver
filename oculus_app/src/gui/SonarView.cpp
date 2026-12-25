// SPDX-License-Identifier: MIT
/**
 *  \file SonarView.cpp
 *  \brief Implementation of oculus_app::SonarView.
 */
#include "oculus_app/gui/SonarView.hpp"

#include <cmath>

#include <QImage>
#include <QMouseEvent>
#include <QPainter>

#include "oculus_app/Overlay.hpp"

namespace oculus_app {

SonarView::SonarView(SonarStream& stream, QWidget* parent) : QWidget(parent), stream_(stream) {
  setMinimumSize(320, 240);
  setMouseTracking(true);
  setAttribute(Qt::WA_OpaquePaintEvent);  // the picture covers the whole widget
  // Processing thread: only ask for a repaint, once until it is done
  stream_.setFrameCallback([this] {
    if (updatePending_.exchange(true)) return;
    QMetaObject::invokeMethod(this, [this] { update(); }, Qt::QueuedConnection);
  });
}

void SonarView::paintEvent(QPaintEvent*) {
  updatePending_ = false;  // before reading the frame: a newer one asks for another repaint
  frame_ = stream_.latestFrame();
  QPainter painter(this);
  if (!frame_) {
    const cv::Scalar color = backgroundColor();
    painter.fillRect(rect(), QColor(int(color[2]), int(color[1]), int(color[0])));
    painter.setPen(QColor(200, 200, 200));
    painter.drawText(rect(), Qt::AlignCenter, tr("Waiting for the first ping"));
    return;
  }
  const cv::Mat& picture = frame_->picture;
  const QImage image(picture.data, picture.cols, picture.rows, static_cast<int>(picture.step), QImage::Format_BGR888);
  painter.setRenderHint(QPainter::SmoothPixmapTransform);  // only matters while the window is being resized
  painter.drawImage(rect(), image);
}

void SonarView::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  const double ratio = devicePixelRatioF();
  stream_.setPictureSize(static_cast<int>(std::lround(width() * ratio)), static_cast<int>(std::lround(height() * ratio)));
}

void SonarView::mouseMoveEvent(QMouseEvent* event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QPointF position = event->position();
#else
  const QPointF position = event->localPos();
#endif
  if (!frame_) return;
  const cv::Point2d pixel(position.x() * frame_->picture.cols / width(), position.y() * frame_->picture.rows / height());
  const auto point = frame_->geometry.toPolar(pixel);
  emit cursorMoved(point ? tr("%1 m   %2 deg").arg(point->range, 0, 'f', 2).arg(point->bearing * 180.0 / CV_PI, 0, 'f', 1)
                         : QString());
}

void SonarView::leaveEvent(QEvent* event) {
  QWidget::leaveEvent(event);
  emit cursorMoved(QString());
}

}  // namespace oculus_app
