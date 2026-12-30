#include "edgefit/canny.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "edgefit/edge_field.h"

namespace edgefit
{
namespace
{

// Magnitudes closer than this (fraction of the maximum) count as equal in the non-maximum
// suppression, so the rounding noise of the blur cannot split a plateau into many maxima.
constexpr float kTieTolerance = 1e-4f;
// Thinned magnitudes at or below this fraction of the maximum are not edge candidates.
constexpr float kMinCandidate = 1e-3f;
// A gradient below this fraction of the largest absolute input value (times the Sobel gain of
// 8) is rounding noise of the blur: such an image is flat and has no edges.
constexpr float kFlatTolerance = 1e-5f;
constexpr float kSobelGain = 8.0f;
// Histogram resolution of the automatic threshold
constexpr int kAutoBins = 256;
// tan(22.5 deg) and tan(67.5 deg): borders of the four gradient direction sectors
constexpr float kTan22 = 0.41421356f;
constexpr float kTan67 = 2.41421356f;

struct Gradient
{
  std::vector<float> gx;
  std::vector<float> gy;
  std::vector<float> mag;
  float max_mag = 0.0f;
};

Gradient Sobel(const std::vector<float>& v, int width, int height)
{
  Gradient g;
  const size_t n = v.size();
  g.gx.assign(n, 0.0f);
  g.gy.assign(n, 0.0f);
  g.mag.assign(n, 0.0f);
  auto at = [&](int x, int y)
  {
    x = std::clamp(x, 0, width - 1);
    y = std::clamp(y, 0, height - 1);
    return v[static_cast<size_t>(y) * width + x];
  };
  for (int y = 0; y < height; ++y)
  {
    for (int x = 0; x < width; ++x)
    {
      const size_t i = static_cast<size_t>(y) * width + x;
      const float centre = v[i];
      if (!std::isfinite(centre))
        continue;
      float gx = (at(x + 1, y - 1) + 2.0f * at(x + 1, y) + at(x + 1, y + 1)) -
                 (at(x - 1, y - 1) + 2.0f * at(x - 1, y) + at(x - 1, y + 1));
      float gy = (at(x - 1, y + 1) + 2.0f * at(x, y + 1) + at(x + 1, y + 1)) -
                 (at(x - 1, y - 1) + 2.0f * at(x, y - 1) + at(x + 1, y - 1));
      // Next to a missing sample only the pairs of valid samples count
      const auto difference = [&at](int x1, int y1, int x0, int y0)
      {
        const float d = at(x1, y1) - at(x0, y0);
        return std::isfinite(d) ? d : 0.0f;
      };
      if (!std::isfinite(gx))
        gx = difference(x + 1, y - 1, x - 1, y - 1) + 2.0f * difference(x + 1, y, x - 1, y) +
             difference(x + 1, y + 1, x - 1, y + 1);
      if (!std::isfinite(gy))
        gy = difference(x - 1, y + 1, x - 1, y - 1) + 2.0f * difference(x, y + 1, x, y - 1) +
             difference(x + 1, y + 1, x + 1, y - 1);
      g.gx[i] = gx;
      g.gy[i] = gy;
      g.mag[i] = std::hypot(gx, gy);
      g.max_mag = std::max(g.max_mag, g.mag[i]);
    }
  }
  return g;
}

// Thinned magnitude: the gradient magnitude where the pixel is a local maximum along the
// gradient direction, 0 elsewhere.
std::vector<float> SuppressNonMaxima(const Gradient& g, int width, int height)
{
  std::vector<float> thin(g.mag.size(), 0.0f);
  const float tol = kTieTolerance * g.max_mag;
  auto mag = [&](int x, int y)
  {
    if (x < 0 || x >= width || y < 0 || y >= height)
      return 0.0f;
    return g.mag[static_cast<size_t>(y) * width + x];
  };
  for (int y = 0; y < height; ++y)
  {
    for (int x = 0; x < width; ++x)
    {
      const size_t i = static_cast<size_t>(y) * width + x;
      const float m = g.mag[i];
      if (m <= tol)
        continue;
      const float ax = std::abs(g.gx[i]);
      const float ay = std::abs(g.gy[i]);
      // Step towards the neighbour along the gradient ("forward"); the opposite one is "back"
      int dx = 0;
      int dy = 0;
      if (ay <= kTan22 * ax)
      {
        dx = 1;
      }
      else if (ay >= kTan67 * ax)
      {
        dy = 1;
      }
      else
      {
        dx = 1;
        dy = (g.gx[i] > 0.0f) == (g.gy[i] > 0.0f) ? 1 : -1;
      }
      const float forward = mag(x + dx, y + dy);
      const float back = mag(x - dx, y - dy);
      // Strictly above the back neighbour, not below the forward one: one pixel of a plateau
      if (m > back + tol && m >= forward - tol)
        thin[i] = m;
    }
  }
  return thin;
}

// Otsu threshold of the thinned magnitudes (as a fraction of max_mag): splits the candidates
// into the weak ridges of noise and texture and the strong ridges of real edges.
float AutoHigh(const std::vector<float>& thin, float max_mag)
{
  std::vector<int> hist(kAutoBins, 0);
  int total = 0;
  for (float m : thin)
  {
    if (m <= kMinCandidate * max_mag)
      continue;
    const int bin = std::min(kAutoBins - 1, static_cast<int>(m / max_mag * kAutoBins));
    ++hist[static_cast<size_t>(bin)];
    ++total;
  }
  if (total == 0)
    return 1.0f;
  double sum_all = 0.0;
  for (int b = 0; b < kAutoBins; ++b)
    sum_all += static_cast<double>(b) * hist[static_cast<size_t>(b)];
  double sum_low = 0.0;
  int count_low = 0;
  double best_var = -1.0;
  int best_bin = 0;
  for (int b = 0; b < kAutoBins; ++b)
  {
    count_low += hist[static_cast<size_t>(b)];
    sum_low += static_cast<double>(b) * hist[static_cast<size_t>(b)];
    if (count_low == 0 || count_low == total)
      continue;
    const double mean_low = sum_low / count_low;
    const double mean_high = (sum_all - sum_low) / (total - count_low);
    const double diff = mean_high - mean_low;
    const double var = static_cast<double>(count_low) * (total - count_low) * diff * diff;
    if (var > best_var)
    {
      best_var = var;
      best_bin = b;
    }
  }
  // All candidates in one bin (a clean step): every one of them is a strong edge
  if (best_var < 0.0)
    return kMinCandidate;
  return static_cast<float>(best_bin + 1) / kAutoBins;
}

void Hysteresis(const std::vector<float>& thin, int width, int height, float low, float high,
                std::vector<uint8_t>* edges)
{
  std::vector<int> stack;
  for (size_t i = 0; i < thin.size(); ++i)
  {
    if (thin[i] <= 0.0f || thin[i] < high || (*edges)[i])
      continue;
    (*edges)[i] = 1;
    stack.push_back(static_cast<int>(i));
    while (!stack.empty())
    {
      const int j = stack.back();
      stack.pop_back();
      const int x = j % width;
      const int y = j / width;
      for (int ny = std::max(0, y - 1); ny <= std::min(height - 1, y + 1); ++ny)
      {
        for (int nx = std::max(0, x - 1); nx <= std::min(width - 1, x + 1); ++nx)
        {
          const size_t k = static_cast<size_t>(ny) * width + nx;
          if ((*edges)[k] || thin[k] <= 0.0f || thin[k] < low)
            continue;
          (*edges)[k] = 1;
          stack.push_back(static_cast<int>(k));
        }
      }
    }
  }
}

}  // namespace

CannyResult Canny(const std::vector<float>& data, int width, int height, const CannyParams& params)
{
  CannyResult result;
  if (width <= 0 || height <= 0 ||
      data.size() != static_cast<size_t>(width) * static_cast<size_t>(height))
    return result;

  result.width = width;
  result.height = height;
  result.edges.assign(data.size(), 0);

  const std::vector<float> blurred = SmoothValid(data, width, height, params.sigma);
  const Gradient g = Sobel(blurred, width, height);
  result.max_magnitude = g.max_mag;
  float max_abs = 0.0f;
  for (float v : data)
  {
    if (std::isfinite(v))
      max_abs = std::max(max_abs, std::abs(v));
  }
  if (!std::isfinite(g.max_mag) || g.max_mag <= kFlatTolerance * kSobelGain * max_abs ||
      !(g.max_mag > 0.0f))
    return result;

  const std::vector<float> thin = SuppressNonMaxima(g, width, height);
  float high = 0.0f;
  float low = 0.0f;
  if (params.auto_thresholds)
  {
    high = AutoHigh(thin, g.max_mag);
    low = kAutoLowRatio * high;
  }
  else
  {
    high = std::clamp(params.high, 0.0f, 1.0f);
    low = std::clamp(params.low, 0.0f, high);
  }
  result.high = high;
  result.low = low;
  // Never accept the rounding noise of a (nearly) flat image as edges
  const float floor = kMinCandidate * g.max_mag;
  Hysteresis(thin, width, height, std::max(low * g.max_mag, floor),
             std::max(high * g.max_mag, floor), &result.edges);
  return result;
}

}  // namespace edgefit
