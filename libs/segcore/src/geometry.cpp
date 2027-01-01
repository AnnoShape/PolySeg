#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace segcore
{

namespace
{

double Distance(Point2D a, Point2D b)
{
  double dx = a.x - b.x;
  double dy = a.y - b.y;
  return std::sqrt(dx * dx + dy * dy);
}

double DistanceFromPointToSegment(Point2D p, Point2D a, Point2D b)
{
  double dx = b.x - a.x;
  double dy = b.y - a.y;
  double len_sq = dx * dx + dy * dy;
  if (len_sq < 1e-10)
  {
    return Distance(p, a);
  }
  double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq;
  t = std::max(0.0, std::min(1.0, t));
  Point2D proj{a.x + t * dx, a.y + t * dy};
  return Distance(p, proj);
}

}  // namespace

PointHit HitTestPoint(const std::vector<Segment>& segments, Point2D pos, double tolerance)
{
  for (const auto& seg : segments)
  {
    for (int i = 0; i < static_cast<int>(seg.points.size()); ++i)
    {
      if (Distance(seg.points[i], pos) <= tolerance)
      {
        return {seg.id, i};
      }
    }
  }
  return {kInvalidSegmentId, -1};
}

SegmentId HitTestSegment(const std::vector<Segment>& segments, Point2D pos)
{
  // Later segments are drawn over earlier ones: search from the end so that a click where
  // polygons overlap picks the one visible on top
  for (auto it = segments.rbegin(); it != segments.rend(); ++it)
  {
    if (PointInPolygon(it->points, pos))
    {
      return it->id;
    }
  }
  return kInvalidSegmentId;
}

int InsertionIndex(const Segment& seg, Point2D pos)
{
  if (seg.points.size() < 2)
  {
    return static_cast<int>(seg.points.size());
  }
  int best_index = 1;
  double best_dist = std::numeric_limits<double>::max();
  int n = static_cast<int>(seg.points.size());
  // Bridges between the rings of an object are not edges of it
  std::vector<bool> bridge(seg.points.size(), false);
  if (const auto rings = RingIndices(seg.points); rings.size() > 1)
  {
    bridge = BridgeEdges(seg.points, rings);
  }
  for (int i = 0; i < n; ++i)
  {
    if (bridge[static_cast<size_t>(i)])
    {
      continue;
    }
    int j = (i + 1) % n;
    double d = DistanceFromPointToSegment(pos, seg.points[i], seg.points[j]);
    if (d < best_dist)
    {
      best_dist = d;
      best_index = j == 0 ? n : j;
    }
  }
  return best_index;
}

DetourEnds FindDetourEnds(const std::vector<Point2D>& outline, int insertion_index, Point2D pos)
{
  const int n = static_cast<int>(outline.size());
  if (n < 2)
  {
    return {};
  }
  const auto at = [&](int i) { return outline[static_cast<size_t>(i)]; };
  DetourEnds ends{(insertion_index - 1 + n) % n, insertion_index % n};
  if (RingIndices(outline).size() > 1)
  {
    return ends;
  }
  double perimeter = 0.0;
  for (int i = 0; i < n; ++i)
  {
    perimeter += Distance(at(i), at((i + 1) % n));
  }
  const Point2D a = at(ends.from);
  const Point2D b = at(ends.to);
  const double distance = DistanceFromPointToSegment(pos, a, b);
  const double reach = std::min(distance, perimeter / 4.0);
  // Along the outline from the point of the edge nearest to pos
  const auto along = [&](Point2D end)
  {
    const double to_end = Distance(pos, end);
    return std::sqrt(std::max(0.0, to_end * to_end - distance * distance));
  };
  double walked = along(a);
  for (int next = (ends.from - 1 + n) % n; next != ends.to; next = (next - 1 + n) % n)
  {
    walked += Distance(at(ends.from), at(next));
    if (walked > reach)
    {
      break;
    }
    ends.from = next;
  }
  walked = along(b);
  for (int next = (ends.to + 1) % n; next != ends.from; next = (next + 1) % n)
  {
    walked += Distance(at(ends.to), at(next));
    if (walked > reach)
    {
      break;
    }
    ends.to = next;
  }
  return ends;
}

bool PointInPolygon(const std::vector<Point2D>& pts, Point2D pos)
{
  int n = static_cast<int>(pts.size());
  if (n < 3)
  {
    return false;
  }
  bool inside = false;
  for (int i = 0, j = n - 1; i < n; j = i++)
  {
    const double xi = pts[i].x;
    const double yi = pts[i].y;
    const double xj = pts[j].x;
    const double yj = pts[j].y;
    bool intersects =
        ((yi > pos.y) != (yj > pos.y)) && (pos.x < (xj - xi) * (pos.y - yi) / (yj - yi) + xi);
    if (intersects)
    {
      inside = !inside;
    }
  }
  return inside;
}

BoundingBox PolygonBoundingBox(const std::vector<Point2D>& pts)
{
  if (pts.empty())
  {
    return {};
  }
  double min_x = pts[0].x;
  double max_x = pts[0].x;
  double min_y = pts[0].y;
  double max_y = pts[0].y;
  for (const auto& p : pts)
  {
    min_x = std::min(min_x, p.x);
    max_x = std::max(max_x, p.x);
    min_y = std::min(min_y, p.y);
    max_y = std::max(max_y, p.y);
  }
  return {min_x, min_y, max_x - min_x, max_y - min_y};
}

double PolygonDoubleArea(const std::vector<Point2D>& pts)
{
  const size_t n = pts.size();
  if (n < static_cast<size_t>(kMinPolygonPoints))
  {
    return 0.0;
  }
  double sum = 0.0;
  for (size_t i = 0, j = n - 1; i < n; j = i++)
  {
    sum += pts[j].x * pts[i].y - pts[i].x * pts[j].y;
  }
  return std::abs(sum);
}

Point2D ClampTranslation(const std::vector<Point2D>& pts, Point2D delta, double width,
                         double height)
{
  const BoundingBox box = PolygonBoundingBox(pts);
  return {std::clamp(delta.x, std::min(0.0, -box.x), std::max(0.0, width - (box.x + box.width))),
          std::clamp(delta.y, std::min(0.0, -box.y), std::max(0.0, height - (box.y + box.height)))};
}

std::vector<Point2D> Translated(const std::vector<Point2D>& pts, Point2D delta)
{
  std::vector<Point2D> moved = pts;
  for (Point2D& p : moved)
  {
    p.x += delta.x;
    p.y += delta.y;
  }
  return moved;
}

}  // namespace segcore
