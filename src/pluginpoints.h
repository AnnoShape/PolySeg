#ifndef PLUGINPOINTS_H
#define PLUGINPOINTS_H

#include <segcore/types.h>

#include <QJsonArray>
#include <QPointF>
#include <QVector>

#include <vector>

// Conversion of polygon points reported by AI plugins. Plugins report normalized coordinates
// (0..1); they are converted to image coordinates in the pixel-edge convention of
// segcore::Point2D without rounding to pixels.
namespace plugin_points
{

// Reads the normalized points of one detection. Both plugin formats are accepted:
// a flat array [x1, y1, x2, y2, ...] and an array of pairs [[x1, y1], [x2, y2], ...].
// Values are returned as reported (not clamped, not validated).
QVector<QPointF> ParseNormalizedPoints(const QJsonArray& points);

// Scales normalized points to an image of `width` x `height`: x * width, y * height, clamped to
// [0, width] x [0, height] so the label file stays within [0, 1]. Points with a non-finite
// coordinate are dropped. Returns an empty vector if fewer than segcore::kMinPolygonPoints valid
// points remain, the image size is not positive, or any point lies beyond
// segcore::kMaxPixelCoordinate (a broken detection, e.g. 1e308, is dropped as a whole), or the
// clamped polygon has no area (a detection outside the image collapses onto its edge).
std::vector<segcore::Point2D> NormalizedToImagePolygon(const QVector<QPointF>& normalized,
                                                       int width, int height);

}  // namespace plugin_points

#endif  // PLUGINPOINTS_H
