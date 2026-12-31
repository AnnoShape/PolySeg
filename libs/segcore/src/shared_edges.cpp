#include <segcore/rings.h>
#include <segcore/shared_edges.h>

#include <algorithm>
#include <cmath>

namespace segcore
{

namespace
{

double Distance(Point2D a, Point2D b)
{
  return std::hypot(a.x - b.x, a.y - b.y);
}

bool IsVertex(const BoundaryPoint& point)
{
  return point.fraction == 0.0;
}

// Vertices passed when following the outline forward, and the length of that way.
std::vector<Point2D> ForwardPath(const std::vector<Point2D>& outline, const BoundaryPoint& from,
                                 const BoundaryPoint& to, double* length)
{
  const int n = static_cast<int>(outline.size());
  std::vector<Point2D> path;
  // Number of vertices between: from edge.fraction up to to.edge.fraction, wrapping around
  int steps = to.edge - from.edge;
  if (steps < 0 || (steps == 0 && to.fraction < from.fraction))
  {
    steps += n;
  }
  for (int i = 1; i <= steps; ++i)
  {
    path.push_back(outline[static_cast<size_t>((from.edge + i) % n)]);
  }
  if (!path.empty() && IsVertex(to))
  {
    path.pop_back();  // that vertex is `to` itself
  }
  Point2D previous = from.pos;
  *length = 0.0;
  for (const Point2D& p : path)
  {
    *length += Distance(previous, p);
    previous = p;
  }
  *length += Distance(previous, to.pos);
  return path;
}

}  // namespace

std::optional<BoundaryPoint> NearestBoundaryPoint(const Segment& seg, Point2D pos, double tolerance)
{
  const int n = static_cast<int>(seg.points.size());
  std::optional<BoundaryPoint> best;
  for (int i = 0; i < n; ++i)
  {
    const Point2D& p = seg.points[static_cast<size_t>(i)];
    const double distance = Distance(p, pos);
    if (distance <= tolerance && (!best || distance < best->distance))
    {
      best = BoundaryPoint{seg.id, i, 0.0, p, distance};
    }
  }
  if (best)
  {
    return best;
  }
  for (int i = 0; i < n; ++i)
  {
    const Point2D& a = seg.points[static_cast<size_t>(i)];
    const Point2D& b = seg.points[static_cast<size_t>((i + 1) % n)];
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double squared = dx * dx + dy * dy;
    if (squared == 0.0)
    {
      continue;
    }
    // The ends of the edge are vertices and were too far away above
    const double t = ((pos.x - a.x) * dx + (pos.y - a.y) * dy) / squared;
    if (t <= 0.0 || t >= 1.0)
    {
      continue;
    }
    const Point2D p{a.x + t * dx, a.y + t * dy};
    const double distance = Distance(p, pos);
    if (distance <= tolerance && (!best || distance < best->distance))
    {
      best = BoundaryPoint{seg.id, i, t, p, distance};
    }
  }
  return best;
}

std::optional<BoundaryPoint> NearestBoundaryPoint(const std::vector<Segment>& segments, Point2D pos,
                                                  double tolerance,
                                                  const std::vector<SegmentId>& skip)
{
  std::optional<BoundaryPoint> best;
  for (const Segment& seg : segments)
  {
    if (std::find(skip.begin(), skip.end(), seg.id) != skip.end())
    {
      continue;
    }
    const auto hit = NearestBoundaryPoint(seg, pos, tolerance);
    if (hit && (!best || (IsVertex(*hit) && !IsVertex(*best)) ||
                (IsVertex(*hit) == IsVertex(*best) && hit->distance < best->distance)))
    {
      best = hit;
    }
  }
  return best;
}

std::vector<Point2D> BoundaryPath(const std::vector<Point2D>& outline, const BoundaryPoint& from,
                                  const BoundaryPoint& to, bool longer)
{
  if (outline.empty() || from.pos == to.pos)
  {
    return {};
  }
  double forward_length = 0.0;
  double backward_length = 0.0;
  std::vector<Point2D> forward = ForwardPath(outline, from, to, &forward_length);
  std::vector<Point2D> backward = ForwardPath(outline, to, from, &backward_length);
  std::reverse(backward.begin(), backward.end());
  return (forward_length <= backward_length) != longer ? forward : backward;
}

std::vector<SegmentId> SegmentsSharingVertex(const std::vector<Segment>& segments, SegmentId id,
                                             Point2D pos)
{
  std::vector<SegmentId> ids;
  for (const Segment& seg : segments)
  {
    if (seg.id != id && std::any_of(seg.points.begin(), seg.points.end(), [pos](const Point2D& p)
                                    { return Distance(p, pos) < kSharedVertexDistance; }))
    {
      ids.push_back(seg.id);
    }
  }
  return ids;
}

std::vector<PointsUpdate> SharedVertexMove(const std::vector<Segment>& segments, SegmentId id,
                                           int index, Point2D target)
{
  const auto moved = std::find_if(segments.begin(), segments.end(),
                                  [id](const Segment& seg) { return seg.id == id; });
  if (moved == segments.end() || index < 0 || index >= static_cast<int>(moved->points.size()))
  {
    return {};
  }
  const Point2D origin = moved->points[static_cast<size_t>(index)];
  std::vector<PointsUpdate> updates{{id, moved->points}};
  updates[0].points = WithMovedVertex(moved->points, index, target);
  for (const Segment& seg : segments)
  {
    if (seg.id == id)
    {
      continue;
    }
    PointsUpdate update{seg.id, seg.points};
    bool shared = false;
    for (Point2D& p : update.points)
    {
      if (Distance(p, origin) < kSharedVertexDistance)
      {
        p = target;
        shared = true;
      }
    }
    if (shared)
    {
      updates.push_back(std::move(update));
    }
  }
  return updates;
}

}  // namespace segcore
