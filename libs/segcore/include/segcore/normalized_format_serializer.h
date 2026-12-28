#ifndef POLYSEG_SEGCORE_NORMALIZED_FORMAT_SERIALIZER_H
#define POLYSEG_SEGCORE_NORMALIZED_FORMAT_SERIALIZER_H

#include <segcore/segment.h>

#include <string>
#include <vector>

namespace segcore
{

// Decimal places of the native label files (labels/*.txt). Every PolySeg
// version writes six decimals; changing this default changes the bytes of every
// saved label file.
constexpr int kDefaultNormalizedPrecision = 6;
// Accepted precision range; values outside it are clamped by
// ClampNormalizedPrecision(). Below three decimals normalized coordinates lose
// whole pixels even on small images (precision 0 turns every value into 0 or 1).
constexpr int kMinNormalizedPrecision = 3;
constexpr int kMaxNormalizedPrecision = 10;

// Largest accepted magnitude of a pixel coordinate read from normalized
// values. Far beyond any real image, yet small enough that a conversion to int
// (drawing) is defined and later arithmetic on vertices (drawing offsets,
// areas) cannot overflow. Lines with a coordinate beyond it are skipped.
constexpr int kMaxPixelCoordinate = 1 << 20;

// The single clamping rule for every precision value (serializer, project
// file, settings).
int ClampNormalizedPrecision(int precision);

// Native segmentation format (a contract, see README): one line per polygon,
// `class_id x1 y1 x2 y2 ...`, coordinates divided by the image size.
// Polygons with fewer than kMinPolygonPoints vertices are skipped.
// Normalization follows the pixel-edge convention of Point2D: x_norm = x / w,
// y_norm = y / h, so the right/bottom image edge is 1.0. Loading does not round
// to pixels, so a file loaded and saved again is reproduced exactly at the
// precision it was written with.
std::string SegmentsToNormalizedFormat(const std::vector<Segment>& segs, int w, int h,
                                       int precision = kDefaultNormalizedPrecision);
std::vector<Segment> NormalizedFormatToSegments(const std::string& text, int w, int h);

// Detection format (YOLO style): one line per polygon,
// `class_id x_center y_center width height` of the axis-aligned bounding box of
// its vertices, divided by the image size. Export only; there is no reader.
std::string SegmentsToNormalizedBoxes(const std::vector<Segment>& segs, int w, int h,
                                      int precision = kDefaultNormalizedPrecision);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_NORMALIZED_FORMAT_SERIALIZER_H
