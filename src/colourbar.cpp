#include "colourbar.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

#include "pixelvalues.h"

namespace
{

constexpr int kBarHeight = 12;
constexpr int kTickLength = 3;
constexpr int kMargin = 8;
constexpr int kTickDistance = 90;  // pixels between labels, about

}  // namespace

ColourBar::ColourBar(QWidget* parent) : QWidget(parent)
{
  setObjectName("colour_bar");
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void ColourBar::ShowScale(const thermalpalette::Palette& palette,
                          const thermalpalette::Range& range, const QString& unit)
{
  palette_ = palette;
  const bool absolute = palette.mode == thermalpalette::Palette::Mode::kAbsolute;
  scale_ = absolute && !palette.stops.empty()
               ? thermalpalette::Range{palette.stops.front().at, palette.stops.back().at}
               : range;
  unit_ = unit;
  setToolTip(palette.name);
  update();
}

std::vector<double> ColourBar::Ticks(const thermalpalette::Range& scale, int count)
{
  const double span = scale.max - scale.min;
  if (!(span > 0.0) || !std::isfinite(span))
    return {scale.min};
  const double raw = span / std::max(count, 1);
  const double power = std::pow(10.0, std::floor(std::log10(raw)));
  double step = 10.0 * power;
  for (const double factor : {1.0, 2.0, 5.0})
  {
    if (raw <= factor * power)
    {
      step = factor * power;
      break;
    }
  }
  std::vector<double> ticks;
  const double tolerance = 1e-9 * span;  // a round end of the scale is a tick
  const double first = std::ceil((scale.min - tolerance) / step);
  const double last = std::floor((scale.max + tolerance) / step);
  const int steps = static_cast<int>(last - first);
  for (int i = 0; i <= steps; ++i)
    ticks.push_back((first + i) * step);
  return ticks.empty() ? std::vector<double>{scale.min} : ticks;
}

QSize ColourBar::sizeHint() const
{
  return {400, kBarHeight + kTickLength + fontMetrics().height() + 4};
}

QSize ColourBar::minimumSizeHint() const
{
  return {100, sizeHint().height()};
}

void ColourBar::paintEvent(QPaintEvent* /*event*/)
{
  QPainter painter(this);
  const QRect bar(kMargin, 1, width() - 2 * kMargin, kBarHeight);
  if (bar.width() < 2)
    return;
  const double span = scale_.max - scale_.min;
  QImage gradient(bar.width(), 1, QImage::Format_RGB32);
  for (int x = 0; x < bar.width(); ++x)
  {
    const double value = scale_.min + span * x / (bar.width() - 1);
    gradient.setPixel(x, 0, palette_.Map(value, scale_.min, scale_.max));
  }
  painter.drawImage(bar, gradient);
  painter.setPen(palette().color(QPalette::Mid));
  painter.drawRect(bar.adjusted(0, 0, -1, -1));

  painter.setPen(palette().color(QPalette::WindowText));
  const auto ticks = Ticks(scale_, std::max(2, bar.width() / kTickDistance));
  const QString unit = unit_.isEmpty() ? QString() : " " + unit_;
  for (const double tick : ticks)
  {
    const double f = span > 0.0 ? std::clamp((tick - scale_.min) / span, 0.0, 1.0) : 0.0;
    const int x = bar.left() + static_cast<int>(std::lround(f * (bar.width() - 1)));
    painter.drawLine(x, bar.bottom() + 1, x, bar.bottom() + kTickLength);
    const QString text = PixelValues::Number(tick) + unit;
    const int text_width = fontMetrics().horizontalAdvance(text);
    const int left = std::clamp(x - text_width / 2, 0, std::max(0, width() - text_width));
    painter.drawText(left, bar.bottom() + kTickLength + 1 + fontMetrics().ascent(), text);
  }
}
