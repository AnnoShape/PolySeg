#include "imagestateicon.h"

#include <QColor>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>

namespace
{

// All coordinates below are on a grid of 16 x 16.
constexpr double kGrid = 16.0;
const QPointF kCentre(8.0, 8.0);

QColor DiscColor(ImageState state)
{
  switch (state)
  {
    case ImageState::kUntouched:
      break;
    case ImageState::kPendingReview:
      return QColor(0xF5, 0x9E, 0x0B);
    case ImageState::kReviewedEmpty:
      return QColor(0x3B, 0x82, 0xF6);
    case ImageState::kAnnotated:
      return QColor(0x10, 0xA3, 0x7F);
    case ImageState::kUnreadable:
      return QColor(0xE5, 0x48, 0x4D);
  }
  return QColor(0x9A, 0xA0, 0xA6);
}

QPainterPath FourPointStar()
{
  QPainterPath star(QPointF(8.0, 3.2));
  star.quadTo(kCentre, QPointF(12.8, 8.0));
  star.quadTo(kCentre, QPointF(8.0, 12.8));
  star.quadTo(kCentre, QPointF(3.2, 8.0));
  star.quadTo(kCentre, QPointF(8.0, 3.2));
  return star;
}

void DrawIcon(QPainter* painter, ImageState state)
{
  const QColor color = DiscColor(state);
  if (state == ImageState::kUntouched)
  {
    painter->setPen(QPen(color, 1.5));
    painter->drawEllipse(kCentre, 5.75, 5.75);
    return;
  }
  painter->setPen(Qt::NoPen);
  painter->setBrush(color);
  painter->drawEllipse(kCentre, 7.0, 7.0);

  const QPen sign(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  painter->setBrush(Qt::NoBrush);
  painter->setPen(sign);
  switch (state)
  {
    case ImageState::kUntouched:
      break;
    case ImageState::kPendingReview:
      painter->fillPath(FourPointStar(), Qt::white);
      break;
    case ImageState::kReviewedEmpty:
      painter->drawLine(QPointF(5.0, 8.0), QPointF(11.0, 8.0));
      break;
    case ImageState::kAnnotated:
      painter->drawPolyline(QPolygonF({{4.9, 8.3}, {7.1, 10.5}, {11.2, 5.9}}));
      break;
    case ImageState::kUnreadable:
      painter->drawLine(QPointF(8.0, 4.6), QPointF(8.0, 8.6));
      painter->drawPoint(QPointF(8.0, 11.3));
      break;
  }
}

}  // namespace

QIcon ImageStateIcon(ImageState state)
{
  static QHash<int, QIcon> icons;
  const auto known = icons.constFind(static_cast<int>(state));
  if (known != icons.constEnd())
    return *known;
  QIcon icon;
  for (const int size : {16, 20, 24, 32, 48, 64})
  {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / kGrid, size / kGrid);
    DrawIcon(&painter, state);
    painter.end();
    icon.addPixmap(pixmap);
    icon.addPixmap(pixmap, QIcon::Selected);  // otherwise the style tints it
  }
  icons.insert(static_cast<int>(state), icon);
  return icon;
}
