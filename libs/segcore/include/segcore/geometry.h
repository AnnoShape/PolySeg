#ifndef POLYSEG_SEGCORE_GEOMETRY_H
#define POLYSEG_SEGCORE_GEOMETRY_H

#include <segcore/segment.h>
#include <segcore/types.h>

#include <cstdint>
#include <vector>

namespace segcore
{

struct PointHit
{
  SegmentId segment_id = kInvalidSegmentId;
  int point_index = -1;
};

// All positions are image coordinates (see Point2D); `tolerance` is a distance in image pixels
// (callers working in screen pixels divide by the zoom factor first).
PointHit HitTestPoint(const std::vector<Segment>& segments, Point2D pos, double tolerance);
// Segment whose polygon contains pos; where polygons overlap, the last one in `segments` (drawn
// on top). kInvalidSegmentId if none.
SegmentId HitTestSegment(const std::vector<Segment>& segments, Point2D pos);
int InsertionIndex(const Segment& seg, Point2D pos);

// Vertices between which a closed outline is led through `pos` instead, when the new line is traced
// and not straight; `insertion_index` is InsertionIndex(pos). These are the ends of the nearest
// edge, moved apart along the outline by up to the distance of `pos` from it, at most a quarter of
// the perimeter to each side: between neighbours a few pixels apart a distant point would give a
// spike. Always the ends of the edge in an outline with bridges (rings.h).
struct DetourEnds
{
  int from = 0;
  int to = 0;  // after `from` in the direction of the outline, past the end back at 0
};
DetourEnds FindDetourEnds(const std::vector<Point2D>& outline, int insertion_index, Point2D pos);
bool PointInPolygon(const std::vector<Point2D>& pts, Point2D pos);

// Axis-aligned bounding box in image coordinates (see Point2D): top-left corner
// and size. The size is max - min of the vertex coordinates (a box spanning
// x = 10..20 has width 10).
struct BoundingBox
{
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 0.0;
};

// Bounding box of the vertices; all zero for an empty vertex list.
BoundingBox PolygonBoundingBox(const std::vector<Point2D>& pts);

// Twice the enclosed area (shoelace formula), always >= 0. Integer vertices
// give an exact integer (below 2^53); the area itself is a multiple of 0.5.
// Fewer than kMinPolygonPoints vertices give 0. For a self-intersecting polygon
// the oppositely wound parts cancel, so the result is smaller than the covered
// area.
double PolygonDoubleArea(const std::vector<Point2D>& pts);

// The part of `delta` by which pts can move without leaving the image area [0, width] x
// [0, height]. Vertices already outside do not have to come back, but cannot go further out.
Point2D ClampTranslation(const std::vector<Point2D>& pts, Point2D delta, double width,
                         double height);
std::vector<Point2D> Translated(const std::vector<Point2D>& pts, Point2D delta);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_GEOMETRY_H
