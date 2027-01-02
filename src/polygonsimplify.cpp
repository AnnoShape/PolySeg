#include "polygonsimplify.h"

#include <edgefit/livewire.h>
#include <edgefit/value_region.h>
#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace polygonsimplify
{
namespace
{

using segcore::Point2D;
using Ring = std::vector<Point2D>;

bool Contains(const Ring& points, Point2D p)
{
  return std::find(points.begin(), points.end(), p) != points.end();
}

Ring SimplifyRing(const Ring& ring, float tolerance, const Ring& fixed)
{
  std::vector<size_t> anchors;
  for (size_t i = 0; i < ring.size(); ++i)
  {
    if (Contains(fixed, ring[i]))
      anchors.push_back(i);
  }
  if (anchors.empty())
    return edgefit::SimplifyClosedOutline(ring, tolerance);

  // Start at a fixed point, so that no stretch runs over the end of the list
  Ring turned = ring;
  const auto first = static_cast<std::ptrdiff_t>(anchors.front());
  std::rotate(turned.begin(), turned.begin() + first, turned.end());
  if (anchors.size() == 1)
    return edgefit::SimplifyClosedOutline(turned, tolerance);  // keeps the first point

  Ring result;
  for (size_t k = 0; k < anchors.size(); ++k)
  {
    const size_t from = anchors[k] - anchors.front();
    const size_t to = k + 1 < anchors.size() ? anchors[k + 1] - anchors.front() : turned.size();
    Ring stretch(turned.begin() + static_cast<std::ptrdiff_t>(from),
                 turned.begin() + static_cast<std::ptrdiff_t>(to));
    stretch.push_back(turned[to % turned.size()]);
    stretch = edgefit::SimplifyDouglasPeucker(stretch, tolerance);
    result.insert(result.end(), stretch.begin(), stretch.end() - 1);
  }
  const bool degenerate =
      result.size() < static_cast<size_t>(segcore::kMinPolygonPoints) ||
      segcore::PolygonDoubleArea(result) < 0.5 * segcore::PolygonDoubleArea(ring);
  return degenerate ? ring : result;
}

}  // namespace

Ring Simplify(const Ring& outline, double tolerance, const Ring& fixed)
{
  if (tolerance <= 0.0 || outline.size() <= static_cast<size_t>(segcore::kMinPolygonPoints))
    return outline;
  const std::vector<Ring> rings = segcore::SplitRings(outline);
  std::vector<Ring> simplified;
  size_t count = 0;
  size_t count_before = 0;
  for (const Ring& ring : rings)
  {
    simplified.push_back(SimplifyRing(ring, static_cast<float>(tolerance), fixed));
    count += simplified.back().size();
    count_before += ring.size();
  }
  if (count >= count_before)
    return outline;
  if (simplified.size() == 1)
    return simplified.front();
  for (size_t i = 0; i < simplified.size(); ++i)
  {
    for (size_t j = i + 1; j < simplified.size(); ++j)
    {
      if (segcore::OutlinesCross(simplified[i], simplified[j]))
        return outline;
    }
  }
  return segcore::JoinRings(std::move(simplified));
}

Ring SharedPoints(const segcore::Segment& segment, const std::vector<segcore::Segment>& all)
{
  Ring others;
  for (const segcore::Segment& other : all)
  {
    if (other.id != segment.id)
      others.insert(others.end(), other.points.begin(), other.points.end());
  }
  const auto less = [](Point2D a, Point2D b) { return a.x < b.x || (a.x == b.x && a.y < b.y); };
  std::sort(others.begin(), others.end(), less);
  Ring shared;
  for (const Point2D p : segment.points)
  {
    if (std::binary_search(others.begin(), others.end(), p, less))
      shared.push_back(p);
  }
  return shared;
}

}  // namespace polygonsimplify
