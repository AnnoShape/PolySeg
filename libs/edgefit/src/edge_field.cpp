#include <edgefit/edge_field.h>

#include <algorithm>
#include <cmath>

namespace edgefit
{

float EdgeField::SampleMag(float x, float y) const
{
  if (!IsValid()) return 0.0f;
  x = std::clamp(x, 0.0f, static_cast<float>(width - 1));
  y = std::clamp(y, 0.0f, static_cast<float>(height - 1));
  const int x0 = static_cast<int>(std::floor(x));
  const int y0 = static_cast<int>(std::floor(y));
  const int x1 = std::min(x0 + 1, width - 1);
  const int y1 = std::min(y0 + 1, height - 1);
  const float fx = x - static_cast<float>(x0);
  const float fy = y - static_cast<float>(y0);
  const float top = MagAt(x0, y0) * (1.0f - fx) + MagAt(x1, y0) * fx;
  const float bottom = MagAt(x0, y1) * (1.0f - fx) + MagAt(x1, y1) * fx;
  return top * (1.0f - fy) + bottom * fy;
}

std::vector<float> GaussianBlur(const std::vector<float>& data, int width, int height,
                                float sigma)
{
  if (sigma <= 0.0f || width <= 0 || height <= 0) return data;

  const int radius = std::max(1, static_cast<int>(std::ceil(3.0f * sigma)));
  std::vector<float> kernel(static_cast<size_t>(2 * radius + 1));
  float sum = 0.0f;
  for (int i = -radius; i <= radius; ++i)
  {
    const float w = std::exp(-static_cast<float>(i * i) / (2.0f * sigma * sigma));
    kernel[static_cast<size_t>(i + radius)] = w;
    sum += w;
  }
  for (float& k : kernel) k /= sum;

  std::vector<float> tmp(data.size());
  std::vector<float> out(data.size());

  for (int y = 0; y < height; ++y)
  {
    const float* row = data.data() + static_cast<size_t>(y) * width;
    float* dst = tmp.data() + static_cast<size_t>(y) * width;
    for (int x = 0; x < width; ++x)
    {
      float acc = 0.0f;
      for (int i = -radius; i <= radius; ++i)
      {
        const int sx = std::clamp(x + i, 0, width - 1);
        acc += kernel[static_cast<size_t>(i + radius)] * row[sx];
      }
      dst[x] = acc;
    }
  }

  for (int y = 0; y < height; ++y)
  {
    float* dst = out.data() + static_cast<size_t>(y) * width;
    for (int x = 0; x < width; ++x)
    {
      float acc = 0.0f;
      for (int i = -radius; i <= radius; ++i)
      {
        const int sy = std::clamp(y + i, 0, height - 1);
        acc += kernel[static_cast<size_t>(i + radius)] * tmp[static_cast<size_t>(sy) * width + x];
      }
      dst[x] = acc;
    }
  }
  return out;
}

EdgeField BuildEdgeField(const std::vector<float>& data, int width, int height, float sigma)
{
  EdgeField f;
  if (width <= 0 || height <= 0 || data.size() != static_cast<size_t>(width) * height) return f;

  f.width = width;
  f.height = height;
  f.value = GaussianBlur(data, width, height, sigma);
  const size_t n = f.value.size();
  f.gx.assign(n, 0.0f);
  f.gy.assign(n, 0.0f);
  f.mag.assign(n, 0.0f);

  auto v = [&](int x, int y) { return f.value[static_cast<size_t>(y) * width + x]; };

  for (int y = 0; y < height; ++y)
  {
    for (int x = 0; x < width; ++x)
    {
      const int xl = std::max(x - 1, 0);
      const int xr = std::min(x + 1, width - 1);
      const int yu = std::max(y - 1, 0);
      const int yd = std::min(y + 1, height - 1);
      const float dx = (xr > xl) ? (v(xr, y) - v(xl, y)) / static_cast<float>(xr - xl) : 0.0f;
      const float dy = (yd > yu) ? (v(x, yd) - v(x, yu)) / static_cast<float>(yd - yu) : 0.0f;
      const size_t i = static_cast<size_t>(y) * width + x;
      f.gx[i] = dx;
      f.gy[i] = dy;
      f.mag[i] = std::sqrt(dx * dx + dy * dy);
    }
  }

  // 99th percentile as robust scale; fall back to max for very sparse edges.
  std::vector<float> sorted = f.mag;
  const size_t k = std::min(n - 1, static_cast<size_t>(0.99 * static_cast<double>(n)));
  std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(k), sorted.end());
  float ref = sorted[k];
  if (ref < 1e-6f) ref = *std::max_element(f.mag.begin(), f.mag.end());
  f.mag_ref = ref > 1e-6f ? ref : 1.0f;
  return f;
}

}  // namespace edgefit
