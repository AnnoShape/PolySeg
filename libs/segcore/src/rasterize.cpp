#include <segcore/rasterize.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace segcore
{

namespace
{

// Keeps the arithmetic below finite and far from losing whole pixels.
constexpr double kMaxCoordinate = 1e12;

// A non-horizontal edge, from its upper to its lower end whatever its direction in the outline:
// the two passes of a bridge and the common edge of two polygons give identical crossings.
struct Edge
{
  Point2D top;
  Point2D bottom;
  int begin_y = 0;  // rows whose centre line the edge crosses
  int end_y = 0;
};

// First pixel whose centre is at or after `position`, in [0, limit].
int FirstCentre(double position, int limit)
{
  return static_cast<int>(std::clamp(std::ceil(position - 0.5), 0.0, static_cast<double>(limit)));
}

// Edges that cross at least one row, by first row.
std::vector<Edge> CrossingEdges(const std::vector<Point2D>& outline, int height)
{
  std::vector<Edge> edges;
  for (size_t i = 0; i < outline.size(); ++i)
  {
    Edge edge;
    edge.top = outline[i];
    edge.bottom = outline[(i + 1) % outline.size()];
    if (edge.top.y > edge.bottom.y)
    {
      std::swap(edge.top, edge.bottom);
    }
    edge.begin_y = FirstCentre(edge.top.y, height);
    edge.end_y = FirstCentre(edge.bottom.y, height);
    if (edge.begin_y < edge.end_y)
    {
      edges.push_back(edge);
    }
  }
  std::sort(edges.begin(), edges.end(),
            [](const Edge& a, const Edge& b) { return a.begin_y < b.begin_y; });
  return edges;
}

}  // namespace

std::vector<PixelSpan> RasterizeOutline(const std::vector<Point2D>& outline, int width, int height)
{
  std::vector<PixelSpan> spans;
  const bool usable = std::all_of(outline.begin(), outline.end(),
                                  [](Point2D p) {
                                    return IsFinite(p) && std::abs(p.x) <= kMaxCoordinate &&
                                           std::abs(p.y) <= kMaxCoordinate;
                                  });
  if (!usable || width <= 0 || height <= 0 ||
      outline.size() < static_cast<size_t>(kMinPolygonPoints))
  {
    return spans;
  }

  const std::vector<Edge> edges = CrossingEdges(outline, height);
  std::vector<Edge> active;
  std::vector<double> crossings;
  size_t next = 0;
  for (int y = 0; next < edges.size() || !active.empty(); ++y)
  {
    if (active.empty())
    {
      y = edges[next].begin_y;
    }
    while (next < edges.size() && edges[next].begin_y == y)
    {
      active.push_back(edges[next]);
      ++next;
    }
    crossings.clear();
    for (const Edge& edge : active)
    {
      crossings.push_back(edge.top.x + (y + 0.5 - edge.top.y) * (edge.bottom.x - edge.top.x) /
                                           (edge.bottom.y - edge.top.y));
    }
    std::sort(crossings.begin(), crossings.end());
    for (size_t i = 0; i + 1 < crossings.size(); i += 2)
    {
      const int begin_x = FirstCentre(crossings[i], width);
      const int end_x = FirstCentre(crossings[i + 1], width);
      if (begin_x < end_x)
      {
        spans.push_back({y, begin_x, end_x});
      }
    }
    active.erase(std::remove_if(active.begin(), active.end(),
                                [y](const Edge& edge) { return edge.end_y <= y + 1; }),
                 active.end());
  }
  return spans;
}

int64_t PixelCount(const std::vector<PixelSpan>& spans)
{
  int64_t count = 0;
  for (const PixelSpan& span : spans)
  {
    count += span.end_x - span.begin_x;
  }
  return count;
}

}  // namespace segcore
