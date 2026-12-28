#include "viewtransform.h"

#include <algorithm>
#include <cmath>

bool ViewTransform::SetScale(double scale)
{
  const double clamped = ClampScale(scale);
  if (clamped == scale_) return false;
  scale_ = clamped;
  return true;
}

double ViewTransform::ClampScale(double scale)
{
  if (!std::isfinite(scale)) return 1.0;
  return std::clamp(scale, MIN_SCALE, MAX_SCALE);
}

double ViewTransform::ScaleForWheel(double scale, int angle_delta)
{
  return ClampScale(scale * std::pow(ZOOM_STEP, static_cast<double>(angle_delta) / 120.0));
}

double ViewTransform::FitScale(const QSize& image_size, const QSize& available)
{
  if (image_size.isEmpty() || available.isEmpty()) return 1.0;
  const double sx = static_cast<double>(available.width()) / image_size.width();
  const double sy = static_cast<double>(available.height()) / image_size.height();
  return ClampScale(std::min(sx, sy));
}

QPointF ViewTransform::ImageToView(const QPointF& image_point) const
{
  return image_point * scale_;
}

QPointF ViewTransform::ImageToView(const QPoint& image_point) const
{
  return QPointF(image_point) * scale_;
}

QPoint ViewTransform::ViewToImage(const QPointF& view_point) const
{
  return QPoint(static_cast<int>(std::lround(view_point.x() / scale_)),
                static_cast<int>(std::lround(view_point.y() / scale_)));
}

QPointF ViewTransform::ViewToImageF(const QPointF& view_point) const
{
  return view_point / scale_;
}

double ViewTransform::ViewToImageDistance(double view_distance) const
{
  return view_distance / scale_;
}

QRectF ViewTransform::ImageRectInView(const QSize& image_size) const
{
  return QRectF(0.0, 0.0, image_size.width() * scale_, image_size.height() * scale_);
}

QSize ViewTransform::ViewSize(const QSize& image_size) const
{
  // Subtract a small epsilon so that exact products (e.g. 320 * 1.25) are not rounded up.
  constexpr double kEpsilon = 1e-6;
  return QSize(static_cast<int>(std::ceil(image_size.width() * scale_ - kEpsilon)),
               static_cast<int>(std::ceil(image_size.height() * scale_ - kEpsilon)));
}

QPointF ViewTransform::RescaleViewPoint(const QPointF& view_point, double old_scale,
                                        double new_scale)
{
  if (old_scale <= 0.0) return view_point;
  return view_point * (new_scale / old_scale);
}
