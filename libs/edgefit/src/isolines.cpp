#include <edgefit/isolines.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace edgefit
{

namespace
{

struct Pt
{
  float x;
  float y;
};

// Interpolated crossing on one of the four cell edges.
// Edge 0: v0-v1 (top), 1: v1-v2 (right), 2: v2-v3 (bottom), 3: v3-v0 (left).
Pt EdgePoint(int edge, int x, int y, const float v[4], float level)
{
  auto lerp = [level](float a, float b)
  {
    const float d = b - a;
    if (std::abs(d) < 1e-12f)
      return 0.5f;
    return std::clamp((level - a) / d, 0.0f, 1.0f);
  };
  const float fx = static_cast<float>(x);
  const float fy = static_cast<float>(y);
  switch (edge)
  {
    case 0:
      return {fx + lerp(v[0], v[1]), fy};
    case 1:
      return {fx + 1.0f, fy + lerp(v[1], v[2])};
    case 2:
      return {fx + 1.0f - lerp(v[2], v[3]), fy + 1.0f};
    default:
      return {fx, fy + 1.0f - lerp(v[3], v[0])};
  }
}

}  // namespace

std::vector<IsoSegment> ComputeIsolines(const std::vector<float>& data, int width, int height,
                                        float step, float origin, size_t max_segments,
                                        IsolineStats* stats)
{
  std::vector<IsoSegment> out;
  IsolineStats local_stats;
  IsolineStats& st = stats ? *stats : local_stats;
  st = IsolineStats{};
  if (!std::isfinite(step) || !std::isfinite(origin) || step <= 0.0f || width < 2 || height < 2)
    return out;
  if (data.size() != static_cast<size_t>(width) * height)
    return out;

  // Typical fields produce about one segment per cell or fewer; growth beyond that is
  // amortised and the cap bounds it.
  out.reserve(std::min(max_segments, static_cast<size_t>(width - 1) * (height - 1)));

  const double origin_d = static_cast<double>(origin);
  const double step_d = static_cast<double>(step);

  // Edge pairs per case; saddles (5, 10) handled separately.
  static const int kTable[16][4] = {
      {-1, -1, -1, -1}, {3, 0, -1, -1},   {0, 1, -1, -1},   {3, 1, -1, -1},
      {1, 2, -1, -1},   {-1, -1, -1, -1}, {0, 2, -1, -1},   {3, 2, -1, -1},
      {2, 3, -1, -1},   {0, 2, -1, -1},   {-1, -1, -1, -1}, {1, 2, -1, -1},
      {1, 3, -1, -1},   {0, 1, -1, -1},   {3, 0, -1, -1},   {-1, -1, -1, -1}};

  for (int y = 0; y + 1 < height; ++y)
  {
    for (int x = 0; x + 1 < width; ++x)
    {
      const float v[4] = {data[static_cast<size_t>(y) * width + x],
                          data[static_cast<size_t>(y) * width + x + 1],
                          data[static_cast<size_t>(y + 1) * width + x + 1],
                          data[static_cast<size_t>(y + 1) * width + x]};
      if (!std::all_of(v, v + 4, [](float c) { return std::isfinite(c); }))
        continue;
      const float lo = std::min(std::min(v[0], v[1]), std::min(v[2], v[3]));
      const float hi = std::max(std::max(v[0], v[1]), std::max(v[2], v[3]));
      // Level range in double: (value - origin) / step may exceed the int range.
      const double k_lo = std::ceil((static_cast<double>(lo) - origin_d) / step_d);
      const double k_hi = std::floor((static_cast<double>(hi) - origin_d) / step_d);
      if (k_hi < k_lo)
        continue;
      if (k_hi - k_lo >= static_cast<double>(kMaxIsoLevelsPerCell) ||
          k_lo < static_cast<double>(std::numeric_limits<int>::min()) ||
          k_hi >= static_cast<double>(std::numeric_limits<int>::max()))
      {
        ++st.skipped_cells;
        continue;
      }
      const int k_begin = static_cast<int>(k_lo);
      const int k_end = static_cast<int>(k_hi);
      for (int k = k_begin; k <= k_end; ++k)
      {
        const float level = static_cast<float>(origin_d + static_cast<double>(k) * step_d);
        int code = 0;
        for (int c = 0; c < 4; ++c)
          if (v[c] >= level)
            code |= (1 << c);
        if (code == 0 || code == 15)
          continue;

        int pairs[4];
        std::copy(kTable[code], kTable[code] + 4, pairs);
        if (code == 5 || code == 10)
        {
          const bool centre_in = (v[0] + v[1] + v[2] + v[3]) * 0.25f >= level;
          // code 5: v0, v2 inside. code 10: v1, v3 inside.
          const bool cut_v0_v2 = (code == 5) ? !centre_in : centre_in;
          if (cut_v0_v2)
          {
            const int p[4] = {3, 0, 1, 2};  // around v0 and around v2
            std::copy(p, p + 4, pairs);
          }
          else
          {
            const int p[4] = {0, 1, 2, 3};  // around v1 and around v3
            std::copy(p, p + 4, pairs);
          }
        }
        for (int s = 0; s < 4 && pairs[s] >= 0; s += 2)
        {
          const Pt a = EdgePoint(pairs[s], x, y, v, level);
          const Pt b = EdgePoint(pairs[s + 1], x, y, v, level);
          if (out.size() >= max_segments)
          {
            st.truncated = true;
            return out;
          }
          out.push_back({a.x, a.y, b.x, b.y, k});
        }
      }
    }
  }
  return out;
}

}  // namespace edgefit
