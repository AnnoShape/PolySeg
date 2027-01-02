#include "gradientedit.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <cstdlib>

using thermalpalette::Stop;

namespace
{

constexpr int kBarHeight = 32;
constexpr int kHandleHeight = 16;
constexpr int kHandleHalfWidth = 6;
constexpr double kMinDistance = 0.001;  // between stops
constexpr double kKeyStep = 0.01;

thermalpalette::Palette Gradient(const std::vector<Stop>& stops)
{
  thermalpalette::Palette palette;
  palette.stops = stops;
  return palette;
}

}  // namespace

GradientEdit::GradientEdit(QWidget* parent)
    : QWidget(parent), stops_{{0.0, qRgb(0, 0, 0)}, {1.0, qRgb(255, 255, 255)}}
{
  setFocusPolicy(Qt::StrongFocus);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  setToolTip(
      tr("Drag a handle to move a colour. Double-click the bar to add one, or a handle to "
         "change it. Delete removes it."));
}

void GradientEdit::SetStops(const std::vector<Stop>& stops)
{
  stops_ = stops;
  selected_ = 0;
  dragging_ = false;
  update();
  emit SelectionChanged();
}

void GradientEdit::Select(int index)
{
  if (index < 0 || index >= static_cast<int>(stops_.size()) || index == selected_)
    return;
  selected_ = index;
  update();
  emit SelectionChanged();
}

void GradientEdit::MoveSelected(double at)
{
  const auto index = static_cast<size_t>(selected_);
  const double low = index > 0 ? stops_[index - 1].at + kMinDistance : 0.0;
  const double high = index + 1 < stops_.size() ? stops_[index + 1].at - kMinDistance : 1.0;
  if (low > high)
    return;  // no room between the neighbours
  at = std::clamp(at, low, high);
  if (at == stops_[index].at)
    return;
  stops_[index].at = at;
  update();
  emit Changed();
}

void GradientEdit::SetSelectedColor(QRgb color)
{
  Stop& stop = stops_[static_cast<size_t>(selected_)];
  if (stop.color == color)
    return;
  stop.color = color;
  update();
  emit Changed();
}

void GradientEdit::AddStop(double at)
{
  at = std::clamp(at, 0.0, 1.0);
  const auto next =
      std::find_if(stops_.begin(), stops_.end(), [at](const Stop& stop) { return stop.at >= at; });
  const bool crowded = (next != stops_.end() && next->at - at < kMinDistance) ||
                       (next != stops_.begin() && at - std::prev(next)->at < kMinDistance);
  if (crowded)
    return;
  const QRgb color = Gradient(stops_).ColorAtStop(at);
  selected_ = static_cast<int>(next - stops_.begin());
  stops_.insert(next, {at, color});
  update();
  emit Changed();
  emit SelectionChanged();
}

void GradientEdit::AddStopAfterSelected()
{
  const size_t left = std::min(static_cast<size_t>(selected_), stops_.size() - 2);
  AddStop((stops_[left].at + stops_[left + 1].at) / 2.0);
}

void GradientEdit::RemoveSelected()
{
  if (!CanRemove())
    return;
  stops_.erase(stops_.begin() + selected_);
  selected_ = std::min(selected_, static_cast<int>(stops_.size()) - 1);
  update();
  emit Changed();
  emit SelectionChanged();
}

void GradientEdit::Reverse()
{
  std::reverse(stops_.begin(), stops_.end());
  for (Stop& stop : stops_)
    stop.at = 1.0 - stop.at;
  selected_ = static_cast<int>(stops_.size()) - 1 - selected_;
  update();
  emit Changed();
  emit SelectionChanged();
}

QSize GradientEdit::sizeHint() const
{
  return {360, kBarHeight + kHandleHeight + 2};
}

QRect GradientEdit::BarRect() const
{
  return {kHandleHalfWidth, 0, std::max(2, width() - 2 * kHandleHalfWidth), kBarHeight};
}

double GradientEdit::PositionAt(int x) const
{
  const QRect bar = BarRect();
  return static_cast<double>(x - bar.left()) / (bar.width() - 1);
}

int GradientEdit::HandleX(double at) const
{
  const QRect bar = BarRect();
  return bar.left() + static_cast<int>(std::lround(at * (bar.width() - 1)));
}

int GradientEdit::HandleAt(const QPoint& pos) const
{
  if (pos.y() < kBarHeight)
    return -1;
  int nearest = -1;
  int nearest_distance = kHandleHalfWidth + 2;
  for (size_t i = 0; i < stops_.size(); ++i)
  {
    const int distance = std::abs(HandleX(stops_[i].at) - pos.x());
    if (distance < nearest_distance)
    {
      nearest = static_cast<int>(i);
      nearest_distance = distance;
    }
  }
  return nearest;
}

void GradientEdit::paintEvent(QPaintEvent* /*event*/)
{
  QPainter painter(this);
  if (!isEnabled())
    painter.setOpacity(0.6);
  const QRect bar = BarRect();
  QImage gradient(bar.width(), 1, QImage::Format_RGB32);
  const thermalpalette::Palette colors = Gradient(stops_);
  for (int x = 0; x < bar.width(); ++x)
    gradient.setPixel(x, 0, colors.ColorAtStop(static_cast<double>(x) / (bar.width() - 1)));
  painter.drawImage(bar, gradient);
  painter.setRenderHint(QPainter::Antialiasing);
  for (size_t i = 0; i < stops_.size(); ++i)
  {
    const bool selected = static_cast<int>(i) == selected_;
    const int x = HandleX(stops_[i].at);
    const int top = kBarHeight + 1;
    const QPolygon shape({{x, top},
                          {x + kHandleHalfWidth - 1, top + 5},
                          {x + kHandleHalfWidth - 1, top + kHandleHeight - 1},
                          {x - kHandleHalfWidth + 1, top + kHandleHeight - 1},
                          {x - kHandleHalfWidth + 1, top + 5}});
    painter.setBrush(QColor(stops_[i].color));
    painter.setPen(QPen(palette().color(selected ? QPalette::Highlight : QPalette::WindowText),
                        selected ? 2.5 : 1.0));
    painter.drawPolygon(shape);
  }
}

void GradientEdit::mousePressEvent(QMouseEvent* event)
{
  const int handle = HandleAt(event->position().toPoint());
  if (event->button() != Qt::LeftButton || handle < 0)
    return;
  Select(handle);
  dragging_ = true;
}

void GradientEdit::mouseMoveEvent(QMouseEvent* event)
{
  if (dragging_)
    MoveSelected(PositionAt(event->position().toPoint().x()));
}

void GradientEdit::mouseReleaseEvent(QMouseEvent* /*event*/)
{
  dragging_ = false;
}

void GradientEdit::mouseDoubleClickEvent(QMouseEvent* event)
{
  if (event->button() != Qt::LeftButton)
    return;
  dragging_ = false;
  const QPoint pos = event->position().toPoint();
  const int handle = HandleAt(pos);
  if (handle < 0)
  {
    AddStop(PositionAt(pos.x()));
    return;
  }
  Select(handle);
  emit ColorRequested();
}

void GradientEdit::keyPressEvent(QKeyEvent* event)
{
  const double at = stops_[static_cast<size_t>(selected_)].at;
  if (event->key() == Qt::Key_Delete)
    RemoveSelected();
  else if (event->key() == Qt::Key_Left)
    MoveSelected(at - kKeyStep);
  else if (event->key() == Qt::Key_Right)
    MoveSelected(at + kKeyStep);
  else
    QWidget::keyPressEvent(event);
}
