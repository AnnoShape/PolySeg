#include "pluginpoints.h"

#include <segcore/geometry.h>
#include <segcore/normalized_format_serializer.h>

#include <QJsonValue>

#include <algorithm>
#include <cmath>

namespace plugin_points
{

QVector<QPointF> ParseNormalizedPoints(const QJsonArray& points)
{
  QVector<QPointF> out;
  if (points.isEmpty())
    return out;
  if (points[0].isDouble())
  {
    // Flat array format: [x1, y1, x2, y2, ...]
    for (int i = 0; i + 1 < points.size(); i += 2)
      out.append(QPointF(points[i].toDouble(), points[i + 1].toDouble()));
    return out;
  }
  // Array of pairs format: [[x1, y1], [x2, y2], ...]
  for (const QJsonValue& value : points)
  {
    const QJsonArray pair = value.toArray();
    if (pair.size() >= 2)
      out.append(QPointF(pair[0].toDouble(), pair[1].toDouble()));
  }
  return out;
}

std::vector<segcore::Point2D> NormalizedToImagePolygon(const QVector<QPointF>& normalized,
                                                       int width, int height)
{
  std::vector<segcore::Point2D> out;
  if (width <= 0 || height <= 0)
    return out;
  out.reserve(static_cast<size_t>(normalized.size()));
  for (const QPointF& p : normalized)
  {
    if (!std::isfinite(p.x()) || !std::isfinite(p.y()))
      continue;
    // A huge value is a broken detection, not a point slightly off the image: drop it all
    if (!(std::fabs(p.x() * width) <= segcore::kMaxPixelCoordinate) ||
        !(std::fabs(p.y() * height) <= segcore::kMaxPixelCoordinate))
      return {};
    out.push_back({std::clamp(p.x(), 0.0, 1.0) * width, std::clamp(p.y(), 0.0, 1.0) * height});
  }
  if (static_cast<int>(out.size()) < segcore::kMinPolygonPoints)
    return {};
  // A detection outside the image collapses onto its edge: no area, nothing detected
  if (segcore::PolygonDoubleArea(out) <= 0.0)
    return {};
  return out;
}

}  // namespace plugin_points
