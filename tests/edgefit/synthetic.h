#ifndef POLYSEG_TESTS_EDGEFIT_SYNTHETIC_H
#define POLYSEG_TESTS_EDGEFIT_SYNTHETIC_H

#include <cmath>
#include <vector>

namespace synthetic
{

constexpr float kBackground = 22.0f;  // degrees C
constexpr float kWarmRegion = 32.0f;

// Hot disc on a cold background, with a sharp temperature step at the boundary.
// The boundary between the hot and the cold pixel lies at distance `radius`.
inline std::vector<float> Circle(int w, int h, float cx, float cy, float radius)
{
  std::vector<float> t(static_cast<size_t>(w) * h, kBackground);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
    {
      const float d = std::hypot(static_cast<float>(x) - cx, static_cast<float>(y) - cy);
      if (d < radius)
        t[static_cast<size_t>(y) * w + x] = kWarmRegion;
    }
  return t;
}

// Hot axis-aligned rectangle [x0, x1] x [y0, y1] (inclusive).
inline std::vector<float> Rectangle(int w, int h, int x0, int y0, int x1, int y1)
{
  std::vector<float> t(static_cast<size_t>(w) * h, kBackground);
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x)
      t[static_cast<size_t>(y) * w + x] = kWarmRegion;
  return t;
}

}  // namespace synthetic

#endif  // POLYSEG_TESTS_EDGEFIT_SYNTHETIC_H
