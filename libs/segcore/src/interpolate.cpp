#include <segcore/geometry.h>
#include <segcore/interpolate.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace segcore
{

namespace
{

// Points at equal distances on which two outlines are aligned.
constexpr int kAlignmentSamples = 128;
// Outlines with equally many vertices are taken for edited copies when corresponding vertices
// are on average closer than this part of the size (square root of the area).
constexpr double kCopyTolerance = 0.25;
// Positions along the outline (0 to 1) closer than this are one vertex.
constexpr double kSamePosition = 1e-6;

Point2D Lerp(Point2D a, Point2D b, double t)
{
  return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

double Distance(Point2D a, Point2D b)
{
  return std::hypot(a.x - b.x, a.y - b.y);
}

double SignedArea(const Outline& ring)
{
  double sum = 0.0;
  for (size_t i = 1; i + 1 < ring.size(); ++i)
  {
    sum += (ring[i].x - ring[0].x) * (ring[i + 1].y - ring[0].y) -
           (ring[i + 1].x - ring[0].x) * (ring[i].y - ring[0].y);
  }
  return sum / 2.0;
}

Point2D Center(const Outline& ring)
{
  const BoundingBox box = PolygonBoundingBox(ring);
  return {box.x + box.width / 2.0, box.y + box.height / 2.0};
}

double Size(const Outline& ring)
{
  return std::sqrt(PolygonDoubleArea(ring) / 2.0);
}

// Smaller for outlines that are more likely the same object.
double Difference(const Outline& a, const Outline& b)
{
  return Distance(Center(a), Center(b)) + std::abs(Size(a) - Size(b));
}

// Pairs the closest first; `cost` is infinite for pairs that are not allowed.
template <typename Cost>
std::vector<std::pair<int, int>> MatchGreedy(size_t count_a, size_t count_b, Cost cost)
{
  std::vector<std::tuple<double, int, int>> candidates;
  for (size_t a = 0; a < count_a; ++a)
  {
    for (size_t b = 0; b < count_b; ++b)
    {
      const double value = cost(a, b);
      if (std::isfinite(value))
      {
        candidates.emplace_back(value, static_cast<int>(a), static_cast<int>(b));
      }
    }
  }
  std::sort(candidates.begin(), candidates.end());
  std::vector<bool> used_a(count_a, false);
  std::vector<bool> used_b(count_b, false);
  std::vector<std::pair<int, int>> pairs;
  for (const auto& [value, a, b] : candidates)
  {
    if (!used_a[static_cast<size_t>(a)] && !used_b[static_cast<size_t>(b)])
    {
      used_a[static_cast<size_t>(a)] = true;
      used_b[static_cast<size_t>(b)] = true;
      pairs.emplace_back(a, b);
    }
  }
  std::sort(pairs.begin(), pairs.end());
  return pairs;
}

// Position of every vertex along the closed outline, from 0 to below 1.
std::vector<double> Positions(const Outline& ring)
{
  std::vector<double> positions(ring.size());
  double length = 0.0;
  for (size_t i = 0; i < ring.size(); ++i)
  {
    positions[i] = length;
    length += Distance(ring[i], ring[(i + 1) % ring.size()]);
  }
  for (double& position : positions)
  {
    position /= length;
  }
  return positions;
}

// The point at `position`, which may be any number: the outline is closed.
Point2D PointAt(const Outline& ring, const std::vector<double>& positions, double position)
{
  position -= std::floor(position);
  const auto next = std::upper_bound(positions.begin(), positions.end(), position);
  const size_t i = static_cast<size_t>(next - positions.begin()) - 1;
  const double end = next == positions.end() ? 1.0 : *next;
  const double span = end - positions[i];
  const double t = span > 0.0 ? (position - positions[i]) / span : 0.0;
  return Lerp(ring[i], ring[(i + 1) % ring.size()], t);
}

// The shift with the smallest mean square distance between a[i] and b[i + shift], both relative
// to their centers; the distance is written to `mean`. `a` and `b` have the same size.
size_t BestShift(const Outline& a, const Outline& b, double* mean)
{
  const Point2D center_a = Center(a);
  const Point2D center_b = Center(b);
  const size_t n = a.size();
  size_t best = 0;
  double best_sum = std::numeric_limits<double>::infinity();
  for (size_t shift = 0; shift < n; ++shift)
  {
    double sum = 0.0;
    for (size_t i = 0; i < n && sum < best_sum; ++i)
    {
      const Point2D q = b[(i + shift) % n];
      const double dx = (a[i].x - center_a.x) - (q.x - center_b.x);
      const double dy = (a[i].y - center_a.y) - (q.y - center_b.y);
      sum += dx * dx + dy * dy;
    }
    if (sum < best_sum)
    {
      best_sum = sum;
      best = shift;
    }
  }
  *mean = std::sqrt(best_sum / static_cast<double>(n));
  return best;
}

Outline Sampled(const Outline& ring, const std::vector<double>& positions)
{
  Outline samples;
  samples.reserve(kAlignmentSamples);
  for (int i = 0; i < kAlignmentSamples; ++i)
  {
    samples.push_back(PointAt(ring, positions, static_cast<double>(i) / kAlignmentSamples));
  }
  return samples;
}

}  // namespace

OutlineMorph::RingPair OutlineMorph::PairPoints(Outline from, Outline to)
{
  // Both in the same direction
  if ((SignedArea(from) < 0.0) != (SignedArea(to) < 0.0))
  {
    std::reverse(to.begin(), to.end());
  }

  double mean = 0.0;
  if (from.size() == to.size())
  {
    const size_t shift = BestShift(from, to, &mean);
    if (mean <= kCopyTolerance * std::min(Size(from), Size(to)))
    {
      std::rotate(to.begin(), to.begin() + static_cast<std::ptrdiff_t>(shift), to.end());
      return {std::move(from), std::move(to)};
    }
  }

  // Drawn independently: points at the same part of the way around correspond.
  const std::vector<double> from_positions = Positions(from);
  const std::vector<double> to_positions = Positions(to);
  const size_t shift = BestShift(Sampled(from, from_positions), Sampled(to, to_positions), &mean);
  const double offset = static_cast<double>(shift) / kAlignmentSamples;
  std::vector<double> positions = from_positions;
  for (const double position : to_positions)
  {
    const double relative = position - offset;
    positions.push_back(relative - std::floor(relative));
  }
  std::sort(positions.begin(), positions.end());

  RingPair pair;
  double previous = -1.0;
  for (const double position : positions)
  {
    if (position - previous > kSamePosition)
    {
      pair.from.push_back(PointAt(from, from_positions, position));
      pair.to.push_back(PointAt(to, to_positions, position + offset));
      previous = position;
    }
  }
  return pair;
}

std::optional<OutlineMorph> OutlineMorph::Create(const Outline& from, const Outline& to)
{
  const std::vector<Outline> from_rings = SplitRings(from);
  const std::vector<Outline> to_rings = SplitRings(to);
  if (from_rings.empty() || from_rings.size() != to_rings.size())
  {
    return std::nullopt;
  }
  for (const std::vector<Outline>* rings : {&from_rings, &to_rings})
  {
    for (const Outline& ring : *rings)
    {
      if (ring.size() < static_cast<size_t>(kMinPolygonPoints) || !(Size(ring) > 0.0))
      {
        return std::nullopt;
      }
    }
  }

  OutlineMorph morph;
  const auto cost = [&](size_t a, size_t b) { return Difference(from_rings[a], to_rings[b]); };
  for (const auto& [a, b] : MatchGreedy(from_rings.size(), to_rings.size(), cost))
  {
    morph.rings_.push_back(
        PairPoints(from_rings[static_cast<size_t>(a)], to_rings[static_cast<size_t>(b)]));
  }
  return morph;
}

std::optional<Outline> OutlineMorph::At(double t) const
{
  std::vector<Outline> rings;
  for (const RingPair& pair : rings_)
  {
    Outline ring;
    ring.reserve(pair.from.size());
    for (size_t i = 0; i < pair.from.size(); ++i)
    {
      ring.push_back(Lerp(pair.from[i], pair.to[i], t));
    }
    for (const Outline& other : rings)
    {
      if (OutlinesCross(ring, other))
      {
        return std::nullopt;
      }
    }
    rings.push_back(std::move(ring));
  }
  if (rings.size() == 1)
  {
    return rings.front();
  }
  return JoinRings(std::move(rings));
}

std::vector<std::pair<int, int>> MatchSegments(const std::vector<Segment>& a,
                                               const std::vector<Segment>& b)
{
  return MatchGreedy(a.size(), b.size(),
                     [&](size_t i, size_t j)
                     {
                       return a[i].class_id == b[j].class_id
                                  ? Difference(a[i].points, b[j].points)
                                  : std::numeric_limits<double>::infinity();
                     });
}

}  // namespace segcore
