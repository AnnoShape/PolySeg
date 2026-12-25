#include <edgefit/livewire.h>

#include <queue>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace edgefit
{

namespace
{

segcore::Point2D ClampToField(const EdgeField& f, int x, int y)
{
  return {std::clamp(x, 0, f.width - 1), std::clamp(y, 0, f.height - 1)};
}

segcore::Point2D SnapAlongNormal(const EdgeField& field, segcore::Point2D p,
                                 const SnapParams& params, Vec2 n)
{
  const float len = std::sqrt(n.x * n.x + n.y * n.y);
  if (len < 1e-6f)
    return p;
  n.x /= len;
  n.y /= len;

  constexpr float kStep = 0.5f;
  // Sample one pixel beyond the radius so that a maximum lying exactly at
  // distance R is still recognised as a local maximum.
  const int accept = static_cast<int>(std::floor(params.radius / kStep));
  const int half = accept + static_cast<int>(1.0f / kStep);
  const int count = 2 * half + 1;
  std::vector<float> profile(static_cast<size_t>(count));
  float max_val = 0.0f;
  for (int i = 0; i < count; ++i)
  {
    const float t = static_cast<float>(i - half) * kStep;
    const float v =
        field.SampleMag(static_cast<float>(p.x) + t * n.x, static_cast<float>(p.y) + t * n.y);
    profile[static_cast<size_t>(i)] = v;
    max_val = std::max(max_val, v);
  }
  if (max_val < params.min_absolute_strength * field.mag_ref)
    return p;

  const float threshold = params.min_relative_strength * max_val;
  int best = -1;
  for (int i = 1; i + 1 < count; ++i)
  {
    if (std::abs(i - half) > accept)
      continue;
    const float v = profile[static_cast<size_t>(i)];
    if (v < threshold)
      continue;
    if (!(v >= profile[static_cast<size_t>(i - 1)] && v > profile[static_cast<size_t>(i + 1)]))
      continue;
    if (best < 0 || std::abs(i - half) < std::abs(best - half) ||
        (std::abs(i - half) == std::abs(best - half) && v > profile[static_cast<size_t>(best)]))
      best = i;
  }
  if (best < 0)
    return p;
  const float t = static_cast<float>(best - half) * kStep;
  return ClampToField(field, static_cast<int>(std::lround(static_cast<float>(p.x) + t * n.x)),
                      static_cast<int>(std::lround(static_cast<float>(p.y) + t * n.y)));
}

segcore::Point2D SnapInDisk(const EdgeField& field, segcore::Point2D p, const SnapParams& params)
{
  const int r = static_cast<int>(std::ceil(params.radius));
  const float r2 = params.radius * params.radius;
  float max_val = 0.0f;
  for (int dy = -r; dy <= r; ++dy)
    for (int dx = -r; dx <= r; ++dx)
    {
      const int x = p.x + dx;
      const int y = p.y + dy;
      if (x < 0 || y < 0 || x >= field.width || y >= field.height)
        continue;
      if (static_cast<float>(dx * dx + dy * dy) > r2)
        continue;
      max_val = std::max(max_val, field.MagAt(x, y));
    }
  if (max_val < params.min_absolute_strength * field.mag_ref)
    return p;

  const float threshold = params.min_relative_strength * max_val;
  segcore::Point2D best = p;
  int best_d2 = std::numeric_limits<int>::max();
  float best_v = -1.0f;
  for (int dy = -r; dy <= r; ++dy)
    for (int dx = -r; dx <= r; ++dx)
    {
      const int x = p.x + dx;
      const int y = p.y + dy;
      if (x < 0 || y < 0 || x >= field.width || y >= field.height)
        continue;
      const int d2 = dx * dx + dy * dy;
      if (static_cast<float>(d2) > r2)
        continue;
      const float v = field.MagAt(x, y);
      if (v < threshold)
        continue;
      bool is_max = true;
      for (int ny = -1; ny <= 1 && is_max; ++ny)
        for (int nx = -1; nx <= 1; ++nx)
        {
          if (nx == 0 && ny == 0)
            continue;
          const int qx = x + nx;
          const int qy = y + ny;
          if (qx < 0 || qy < 0 || qx >= field.width || qy >= field.height)
            continue;
          if (field.MagAt(qx, qy) > v)
          {
            is_max = false;
            break;
          }
        }
      if (!is_max)
        continue;
      if (d2 < best_d2 || (d2 == best_d2 && v > best_v))
      {
        best = {x, y};
        best_d2 = d2;
        best_v = v;
      }
    }
  return best;
}

}  // namespace

float DistanceToSegment(Vec2 p, Vec2 a, Vec2 b)
{
  const float abx = b.x - a.x;
  const float aby = b.y - a.y;
  const float len2 = abx * abx + aby * aby;
  float t = 0.0f;
  if (len2 > 1e-12f)
    t = std::clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / len2, 0.0f, 1.0f);
  const float dx = p.x - (a.x + t * abx);
  const float dy = p.y - (a.y + t * aby);
  return std::sqrt(dx * dx + dy * dy);
}

segcore::Point2D SnapToGradientMaximum(const EdgeField& field, segcore::Point2D p,
                                       const SnapParams& params, std::optional<Vec2> normal)
{
  if (!field.IsValid() || params.radius <= 0.0f)
    return p;
  p = ClampToField(field, p.x, p.y);
  if (normal.has_value())
    return SnapAlongNormal(field, p, params, *normal);
  return SnapInDisk(field, p, params);
}

std::vector<segcore::Point2D> LiveWirePath(const EdgeField& field, segcore::Point2D a,
                                           segcore::Point2D b, const LiveWireParams& params)
{
  if (!field.IsValid())
    return {a, b};
  a = ClampToField(field, a.x, a.y);
  b = ClampToField(field, b.x, b.y);
  if (a == b)
    return {a};

  if (params.keep_image_border_straight)
  {
    const bool same_border = (a.x == 0 && b.x == 0) || (a.y == 0 && b.y == 0) ||
                             (a.x == field.width - 1 && b.x == field.width - 1) ||
                             (a.y == field.height - 1 && b.y == field.height - 1);
    if (same_border)
      return {a, b};
  }

  const int margin = std::max(1, params.margin);
  const int x0 = std::max(0, std::min(a.x, b.x) - margin);
  const int y0 = std::max(0, std::min(a.y, b.y) - margin);
  const int x1 = std::min(field.width - 1, std::max(a.x, b.x) + margin);
  const int y1 = std::min(field.height - 1, std::max(a.y, b.y) + margin);
  const int rw = x1 - x0 + 1;
  const int rh = y1 - y0 + 1;
  const size_t n = static_cast<size_t>(rw) * static_cast<size_t>(rh);

  const float eps = std::max(params.epsilon, 1e-4f);
  const float inv_ref = 1.0f / field.mag_ref;
  const Vec2 fa{static_cast<float>(a.x), static_cast<float>(a.y)};
  const Vec2 fb{static_cast<float>(b.x), static_cast<float>(b.y)};

  // Per-pixel cost and corridor mask.
  std::vector<float> cost(n, std::numeric_limits<float>::infinity());
  float min_unit = std::numeric_limits<float>::infinity();
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x)
    {
      const size_t li = static_cast<size_t>(y - y0) * rw + static_cast<size_t>(x - x0);
      if (params.max_offset > 0.0f &&
          DistanceToSegment({static_cast<float>(x), static_cast<float>(y)}, fa, fb) >
              params.max_offset)
      {
        const bool endpoint = (x == a.x && y == a.y) || (x == b.x && y == b.y);
        if (!endpoint)
          continue;
      }
      const float c = 1.0f / (eps + field.MagAt(x, y) * inv_ref) + params.length_penalty;
      cost[li] = c;
      min_unit = std::min(min_unit, c);
    }

  auto local = [&](int x, int y)
  { return static_cast<size_t>(y - y0) * rw + static_cast<size_t>(x - x0); };
  const size_t start = local(a.x, a.y);
  const size_t goal = local(b.x, b.y);

  constexpr float kSqrt2 = 1.41421356f;
  auto heuristic = [&](int x, int y)
  {
    const int dx = std::abs(x - b.x);
    const int dy = std::abs(y - b.y);
    const int mn = std::min(dx, dy);
    const int mx = std::max(dx, dy);
    return (static_cast<float>(mx - mn) + kSqrt2 * static_cast<float>(mn)) * min_unit;
  };

  std::vector<float> g(n, std::numeric_limits<float>::infinity());
  std::vector<int> parent(n, -1);
  std::vector<uint8_t> closed(n, 0);
  using Entry = std::pair<float, size_t>;
  std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
  g[start] = 0.0f;
  open.push({heuristic(a.x, a.y), start});

  static const int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
  static const int kDy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

  bool found = false;
  while (!open.empty())
  {
    const size_t cur = open.top().second;
    open.pop();
    if (closed[cur])
      continue;
    closed[cur] = 1;
    if (cur == goal)
    {
      found = true;
      break;
    }
    const int cx = static_cast<int>(cur % static_cast<size_t>(rw)) + x0;
    const int cy = static_cast<int>(cur / static_cast<size_t>(rw)) + y0;
    for (int k = 0; k < 8; ++k)
    {
      const int nx = cx + kDx[k];
      const int ny = cy + kDy[k];
      if (nx < x0 || nx > x1 || ny < y0 || ny > y1)
        continue;
      const size_t ni = local(nx, ny);
      if (closed[ni] || !std::isfinite(cost[ni]))
        continue;
      // Average of both pixel costs keeps the path on the ridge, not beside it.
      const float step = (k < 4) ? 1.0f : kSqrt2;
      const float ng = g[cur] + step * 0.5f * (cost[cur] + cost[ni]);
      if (ng < g[ni])
      {
        g[ni] = ng;
        parent[ni] = static_cast<int>(cur);
        open.push({ng + heuristic(nx, ny), ni});
      }
    }
  }

  if (!found)
    return {a, b};

  std::vector<segcore::Point2D> path;
  for (int i = static_cast<int>(goal); i >= 0; i = parent[static_cast<size_t>(i)])
  {
    path.push_back({i % rw + x0, i / rw + y0});
    if (static_cast<size_t>(i) == start)
      break;
  }
  std::reverse(path.begin(), path.end());

  if (params.min_mean_strength > 0.0f)
  {
    float sum = 0.0f;
    for (const auto& p : path)
      sum += field.MagAt(p.x, p.y) * inv_ref;
    if (sum / static_cast<float>(path.size()) < params.min_mean_strength)
      return {a, b};
  }
  return path;
}

std::vector<segcore::Point2D> SimplifyDouglasPeucker(const std::vector<segcore::Point2D>& pts,
                                                     float tolerance)
{
  if (pts.size() <= 2)
    return pts;
  std::vector<uint8_t> keep(pts.size(), 0);
  keep.front() = 1;
  keep.back() = 1;
  std::vector<std::pair<size_t, size_t>> stack;
  stack.push_back({0, pts.size() - 1});
  auto vec = [](segcore::Point2D p)
  { return Vec2{static_cast<float>(p.x), static_cast<float>(p.y)}; };
  while (!stack.empty())
  {
    const auto [first, last] = stack.back();
    stack.pop_back();
    if (last <= first + 1)
      continue;
    float max_d = -1.0f;
    size_t idx = first;
    for (size_t i = first + 1; i < last; ++i)
    {
      const float d = DistanceToSegment(vec(pts[i]), vec(pts[first]), vec(pts[last]));
      if (d > max_d)
      {
        max_d = d;
        idx = i;
      }
    }
    if (max_d > tolerance)
    {
      keep[idx] = 1;
      stack.push_back({first, idx});
      stack.push_back({idx, last});
    }
  }
  std::vector<segcore::Point2D> out;
  for (size_t i = 0; i < pts.size(); ++i)
    if (keep[i])
      out.push_back(pts[i]);
  return out;
}

std::vector<segcore::Point2D> FitPolygonToEdges(const EdgeField& field,
                                                const std::vector<segcore::Point2D>& polygon,
                                                const FitParams& params)
{
  if (!field.IsValid() || polygon.size() < 3)
    return polygon;

  std::vector<segcore::Point2D> verts = polygon;
  const size_t n = verts.size();
  if (params.snap_vertices)
  {
    std::vector<segcore::Point2D> snapped(n);
    for (size_t i = 0; i < n; ++i)
    {
      const auto& prev = polygon[(i + n - 1) % n];
      const auto& next = polygon[(i + 1) % n];
      const Vec2 normal{-static_cast<float>(next.y - prev.y), static_cast<float>(next.x - prev.x)};
      snapped[i] = SnapToGradientMaximum(field, polygon[i], params.snap, normal);
    }
    verts = std::move(snapped);
  }

  LiveWireParams lw = params.livewire;
  lw.max_offset = params.max_offset;
  lw.margin = static_cast<int>(std::ceil(params.max_offset)) + 1;

  std::vector<segcore::Point2D> out;
  for (size_t i = 0; i < n; ++i)
  {
    const auto& a = verts[i];
    const auto& b = verts[(i + 1) % n];
    if (a == b)
      continue;
    auto path = SimplifyDouglasPeucker(LiveWirePath(field, a, b, lw), params.simplify_tolerance);
    // Append all but the last point (it starts the next edge).
    for (size_t k = 0; k + 1 < path.size(); ++k)
    {
      if (!out.empty() && out.back() == path[k])
        continue;
      out.push_back(path[k]);
    }
  }
  if (out.size() > 1 && out.front() == out.back())
    out.pop_back();
  if (out.size() < 3)
    return polygon;
  return out;
}

}  // namespace edgefit
