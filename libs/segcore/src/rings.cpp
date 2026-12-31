#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <unordered_map>
#include <utility>

namespace segcore
{

namespace
{

// Twice the area (square pixels) below which a loop is a line passed back and forth.
constexpr double kMinDoubleArea = 1e-6;

double Cross(Point2D a, Point2D b)
{
  return a.x * b.y - b.x * a.y;
}

// Twice the signed area; relative to the first vertex, which keeps the rounding error small.
double SignedDoubleArea(const Outline& ring)
{
  double sum = 0.0;
  for (size_t i = 1; i + 1 < ring.size(); ++i)
  {
    sum += Cross({ring[i].x - ring[0].x, ring[i].y - ring[0].y},
                 {ring[i + 1].x - ring[0].x, ring[i + 1].y - ring[0].y});
  }
  return sum;
}

// For every vertex the index of the first one at the same position. Empty when all differ, which
// is the usual case and has to be cheap: this runs for every polygon that is painted.
std::vector<int> FirstCopies(const Outline& outline)
{
  size_t capacity = 16;
  while (capacity < outline.size() * 2)
  {
    capacity *= 2;
  }
  std::vector<int> table(capacity, -1);
  std::vector<int> first(outline.size());
  bool repeated = false;
  const std::hash<double> hash;
  for (size_t i = 0; i < outline.size(); ++i)
  {
    const size_t mixed = hash(outline[i].x) * 31 + hash(outline[i].y);
    size_t slot = (mixed ^ (mixed >> 32)) & (capacity - 1);
    while (table[slot] >= 0 && outline[static_cast<size_t>(table[slot])] != outline[i])
    {
      slot = (slot + 1) & (capacity - 1);
    }
    if (table[slot] < 0)
    {
      table[slot] = static_cast<int>(i);
    }
    else
    {
      repeated = true;
    }
    first[i] = table[slot];
  }
  return repeated ? first : std::vector<int>();
}

// Cuts a loop at one bridge into two loops; false when it has none.
bool CutBridge(const Outline& outline, const std::vector<int>& first, const std::vector<int>& loop,
               std::vector<int>* outer, std::vector<int>* inner)
{
  const size_t n = loop.size();
  if (n < 2 * static_cast<size_t>(kMinPolygonPoints) + 2)
  {
    return false;
  }
  const auto key = [&](size_t k) { return first[static_cast<size_t>(loop[k % n])]; };
  const Point2D origin = outline[static_cast<size_t>(loop[0])];
  const auto at = [&](size_t k)
  {
    const Point2D& p = outline[static_cast<size_t>(loop[k % n])];
    return Point2D{p.x - origin.x, p.y - origin.y};
  };
  // area[k]: twice the signed area swept by the edges before k
  std::vector<double> area(n + 1, 0.0);
  for (size_t k = 0; k < n; ++k)
  {
    area[k + 1] = area[k] + Cross(at(k), at(k + 1));
  }
  std::unordered_map<int64_t, size_t> edges;
  const auto edge_key = [](int from, int to)
  { return (static_cast<int64_t>(from) << 32) | static_cast<int64_t>(to); };
  for (size_t k = 0; k < n; ++k)
  {
    const auto back = edges.find(edge_key(key(k + 1), key(k)));
    if (back != edges.end())
    {
      // Edge i leads to the inner loop i+1 .. k and edge k returns from it
      const size_t i = back->second;
      const double inner_area = area[k] - area[i + 1];
      const double outer_area = area[n] - inner_area;
      if (k - i - 1 >= static_cast<size_t>(kMinPolygonPoints) &&
          n - (k - i) - 1 >= static_cast<size_t>(kMinPolygonPoints) &&
          std::abs(inner_area) > kMinDoubleArea && std::abs(outer_area) > kMinDoubleArea)
      {
        outer->clear();
        for (size_t m = 0; m <= i; ++m)
        {
          outer->push_back(loop[m]);
        }
        for (size_t m = k + 2; m < n; ++m)
        {
          outer->push_back(loop[m]);
        }
        inner->assign(loop.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                      loop.begin() + static_cast<std::ptrdiff_t>(k));
        return true;
      }
    }
    edges.emplace(edge_key(key(k), key(k + 1)), k);
  }
  return false;
}

// A position strictly inside the ring, half way between two neighbouring crossings of a line
// that passes through no vertex. The first vertex for a ring without area.
Point2D InteriorPoint(const Outline& ring)
{
  if (ring.empty())
  {
    return {};
  }
  std::vector<double> ys;
  for (const Point2D& p : ring)
  {
    ys.push_back(p.y);
  }
  std::sort(ys.begin(), ys.end());
  // The widest strip between two vertex heights
  double y = ys.front();
  double height = 0.0;
  for (size_t i = 1; i < ys.size(); ++i)
  {
    if (ys[i] - ys[i - 1] > height)
    {
      height = ys[i] - ys[i - 1];
      y = (ys[i] + ys[i - 1]) / 2.0;
    }
  }
  std::vector<double> xs;
  for (size_t i = 0; i < ring.size(); ++i)
  {
    const Point2D& a = ring[i];
    const Point2D& b = ring[(i + 1) % ring.size()];
    if ((a.y > y) != (b.y > y))
    {
      xs.push_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x));
    }
  }
  if (xs.size() < 2)
  {
    return ring.front();
  }
  std::sort(xs.begin(), xs.end());
  size_t widest = 0;
  for (size_t i = 0; i + 1 < xs.size(); i += 2)
  {
    if (xs[i + 1] - xs[i] > xs[widest + 1] - xs[widest])
    {
      widest = i;
    }
  }
  return {(xs[widest] + xs[widest + 1]) / 2.0, y};
}

// For rings that do not cross: the indices of the rings each one lies in.
std::vector<std::vector<size_t>> Containers(const std::vector<Outline>& rings)
{
  std::vector<double> areas;
  for (const Outline& ring : rings)
  {
    areas.push_back(std::abs(SignedDoubleArea(ring)));
  }
  std::vector<std::vector<size_t>> containers(rings.size());
  for (size_t i = 0; i < rings.size(); ++i)
  {
    const Point2D inside = InteriorPoint(rings[i]);
    for (size_t j = 0; j < rings.size(); ++j)
    {
      if (j != i && areas[j] > areas[i] && PointInPolygon(rings[j], inside))
      {
        containers[i].push_back(j);
      }
    }
  }
  return containers;
}

// Adds a ring to the outline, over a bridge between their nearest vertices.
void Attach(const Outline& ring, Outline* outline)
{
  size_t from = 0;
  size_t to = 0;
  double best = std::numeric_limits<double>::max();
  for (size_t i = 0; i < outline->size(); ++i)
  {
    for (size_t j = 0; j < ring.size(); ++j)
    {
      const double dx = (*outline)[i].x - ring[j].x;
      const double dy = (*outline)[i].y - ring[j].y;
      const double distance = dx * dx + dy * dy;
      // A bridge without length could not be found again
      if (distance < best && distance > 0.0)
      {
        best = distance;
        from = i;
        to = j;
      }
    }
  }
  const Point2D start = (*outline)[from];
  Outline detour(ring.begin() + static_cast<std::ptrdiff_t>(to), ring.end());
  detour.insert(detour.end(), ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(to));
  detour.push_back(ring[to]);
  detour.push_back(start);
  outline->insert(outline->begin() + static_cast<std::ptrdiff_t>(from) + 1, detour.begin(),
                  detour.end());
}

double Side(Point2D a, Point2D b, Point2D p)
{
  return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

}  // namespace

std::vector<std::vector<int>> RingIndices(const Outline& outline)
{
  std::vector<int> all(outline.size());
  for (size_t i = 0; i < all.size(); ++i)
  {
    all[i] = static_cast<int>(i);
  }
  const std::vector<int> first = FirstCopies(outline);
  if (first.empty())
  {
    return {std::move(all)};
  }
  std::vector<std::vector<int>> rings;
  std::vector<std::vector<int>> loops{std::move(all)};
  while (!loops.empty())
  {
    const std::vector<int> loop = std::move(loops.back());
    loops.pop_back();
    std::vector<int> outer;
    std::vector<int> inner;
    if (CutBridge(outline, first, loop, &outer, &inner))
    {
      loops.push_back(std::move(inner));
      loops.push_back(std::move(outer));  // next, so that the first ring stays first
    }
    else
    {
      rings.push_back(loop);
    }
  }
  return rings;
}

std::vector<bool> BridgeEdges(const Outline& outline, const std::vector<std::vector<int>>& rings)
{
  // An edge belongs to a ring when both ends are neighbours in it
  std::map<std::pair<double, double>, std::vector<Point2D>> next;
  for (const std::vector<int>& ring : rings)
  {
    for (size_t k = 0; k < ring.size(); ++k)
    {
      const Point2D& from = outline[static_cast<size_t>(ring[k])];
      next[{from.x, from.y}].push_back(outline[static_cast<size_t>(ring[(k + 1) % ring.size()])]);
    }
  }
  std::vector<bool> bridge(outline.size(), true);
  for (size_t i = 0; i < outline.size(); ++i)
  {
    const auto& targets = next[{outline[i].x, outline[i].y}];
    bridge[i] = std::find(targets.begin(), targets.end(), outline[(i + 1) % outline.size()]) ==
                targets.end();
  }
  return bridge;
}

std::vector<Outline> SplitRings(const Outline& outline)
{
  std::vector<Outline> rings;
  for (const std::vector<int>& indices : RingIndices(outline))
  {
    Outline ring;
    ring.reserve(indices.size());
    for (const int index : indices)
    {
      ring.push_back(outline[static_cast<size_t>(index)]);
    }
    rings.push_back(std::move(ring));
  }
  return rings;
}

Outline JoinRings(std::vector<Outline> rings)
{
  rings.erase(std::remove_if(rings.begin(), rings.end(), [](const Outline& ring)
                             { return ring.size() < static_cast<size_t>(kMinPolygonPoints); }),
              rings.end());
  if (rings.empty())
  {
    return {};
  }
  if (rings.size() == 1)
  {
    return std::move(rings.front());
  }
  const auto containers = Containers(rings);
  // The first ring keeps its direction
  const bool first_is_hole = containers[0].size() % 2 != 0;
  const bool outer_positive = (SignedDoubleArea(rings[0]) > 0.0) != first_is_hole;
  for (size_t i = 1; i < rings.size(); ++i)
  {
    const bool hole = containers[i].size() % 2 != 0;
    if ((SignedDoubleArea(rings[i]) > 0.0) != (outer_positive != hole))
    {
      std::reverse(rings[i].begin(), rings[i].end());
    }
  }
  Outline outline = std::move(rings.front());
  for (size_t i = 1; i < rings.size(); ++i)
  {
    Attach(rings[i], &outline);
  }
  return outline;
}

std::vector<Outline> SplitParts(const Outline& outline)
{
  const std::vector<Outline> rings = SplitRings(outline);
  if (rings.size() == 1)
  {
    return rings;
  }
  const auto containers = Containers(rings);
  std::vector<Outline> parts;
  for (size_t i = 0; i < rings.size(); ++i)
  {
    if (containers[i].size() % 2 != 0)
    {
      continue;
    }
    std::vector<Outline> part{rings[i]};
    for (size_t j = 0; j < rings.size(); ++j)
    {
      // Holes one level below this ring
      if (containers[j].size() == containers[i].size() + 1 &&
          std::find(containers[j].begin(), containers[j].end(), i) != containers[j].end())
      {
        part.push_back(rings[j]);
      }
    }
    parts.push_back(JoinRings(std::move(part)));
  }
  return parts;
}

bool OutlinesCross(const Outline& a, const Outline& b)
{
  const auto opposite = [](double u, double v)
  { return (u > 0.0 && v < 0.0) || (u < 0.0 && v > 0.0); };
  for (size_t i = 0; i < a.size(); ++i)
  {
    const Point2D& a0 = a[i];
    const Point2D& a1 = a[(i + 1) % a.size()];
    for (size_t j = 0; j < b.size(); ++j)
    {
      const Point2D& b0 = b[j];
      const Point2D& b1 = b[(j + 1) % b.size()];
      if (std::max(a0.x, a1.x) < std::min(b0.x, b1.x) ||
          std::max(b0.x, b1.x) < std::min(a0.x, a1.x) ||
          std::max(a0.y, a1.y) < std::min(b0.y, b1.y) ||
          std::max(b0.y, b1.y) < std::min(a0.y, a1.y))
      {
        continue;
      }
      if (opposite(Side(a0, a1, b0), Side(a0, a1, b1)) &&
          opposite(Side(b0, b1, a0), Side(b0, b1, a1)))
      {
        return true;
      }
    }
  }
  return false;
}

std::optional<Outline> JoinOutlines(const Outline& a, const Outline& b)
{
  std::vector<Outline> rings = SplitRings(a);
  const std::vector<Outline> added = SplitRings(b);
  for (const Outline& ring : rings)
  {
    for (const Outline& other : added)
    {
      if (OutlinesCross(ring, other))
      {
        return std::nullopt;
      }
      // Without a crossing two rings of equal area are the same one, or lie apart
      const double area = std::abs(SignedDoubleArea(ring));
      if (std::abs(area - std::abs(SignedDoubleArea(other))) <= 1e-9 * area &&
          PointInPolygon(ring, InteriorPoint(other)))
      {
        return std::nullopt;
      }
    }
  }
  rings.insert(rings.end(), added.begin(), added.end());
  return JoinRings(std::move(rings));
}

Outline WithMovedVertex(const Outline& outline, int index, Point2D target)
{
  Outline moved = outline;
  if (index < 0 || index >= static_cast<int>(outline.size()))
  {
    return moved;
  }
  if (RingIndices(outline).size() > 1)
  {
    const Point2D origin = outline[static_cast<size_t>(index)];
    std::replace(moved.begin(), moved.end(), origin, target);
  }
  moved[static_cast<size_t>(index)] = target;
  return moved;
}

Outline WithoutVertex(const Outline& outline, int index)
{
  if (index < 0 || index >= static_cast<int>(outline.size()))
  {
    return outline;
  }
  std::vector<Outline> rings = SplitRings(outline);
  if (rings.size() == 1)
  {
    Outline shorter = outline;
    if (outline.size() > static_cast<size_t>(kMinPolygonPoints))
    {
      shorter.erase(shorter.begin() + index);
    }
    return shorter;
  }
  const Point2D removed = outline[static_cast<size_t>(index)];
  for (Outline& ring : rings)
  {
    const auto at = std::find(ring.begin(), ring.end(), removed);
    if (at != ring.end())
    {
      ring.erase(at);
      break;
    }
  }
  return JoinRings(std::move(rings));
}

}  // namespace segcore
