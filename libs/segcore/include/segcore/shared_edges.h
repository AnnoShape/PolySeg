#ifndef POLYSEG_SEGCORE_SHARED_EDGES_H
#define POLYSEG_SEGCORE_SHARED_EDGES_H

#include <segcore/iannotation_set.h>
#include <segcore/segment.h>
#include <segcore/types.h>

#include <optional>
#include <vector>

// Boundaries shared by neighbouring polygons: finding a point on another polygon, following its
// outline and moving a vertex that several polygons have in common.
namespace segcore
{

// Vertices of different polygons closer than this (image pixels) are the same shared vertex.
constexpr double kSharedVertexDistance = 0.01;

// A position on the outline of a polygon.
struct BoundaryPoint
{
  SegmentId id = kInvalidSegmentId;
  int edge = 0;           // from vertex `edge` to the next one
  double fraction = 0.0;  // along that edge, in [0, 1)
  Point2D pos;
  double distance = 0.0;  // from the position searched for
};

// The point of the outline of seg nearest to pos, if one is within tolerance. A vertex within
// tolerance is preferred to a nearer point inside an edge.
std::optional<BoundaryPoint> NearestBoundaryPoint(const Segment& seg, Point2D pos,
                                                  double tolerance);
// The same over all segments except those in `skip`: any vertex before any edge.
std::optional<BoundaryPoint> NearestBoundaryPoint(const std::vector<Segment>& segments, Point2D pos,
                                                  double tolerance,
                                                  const std::vector<SegmentId>& skip);

// Vertices of the closed outline between two of its points (neither included), in order from
// `from` to `to`: the shorter way round, or the longer one.
std::vector<Point2D> BoundaryPath(const std::vector<Point2D>& outline, const BoundaryPoint& from,
                                  const BoundaryPoint& to, bool longer);

// Ids of the segments, other than `id`, with a vertex at pos.
std::vector<SegmentId> SegmentsSharingVertex(const std::vector<Segment>& segments, SegmentId id,
                                             Point2D pos);
// Updates that move vertex `index` of segment `id`, and every vertex of other segments at the
// same place, to `target`. Empty for an unknown segment or index.
std::vector<PointsUpdate> SharedVertexMove(const std::vector<Segment>& segments, SegmentId id,
                                           int index, Point2D target);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_SHARED_EDGES_H
