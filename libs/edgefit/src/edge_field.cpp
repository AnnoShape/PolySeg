#include <edgefit/edge_field.h>

#include <algorithm>
#include <cmath>
#include <limits>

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

namespace
{

// Largest blur radius in pixels (sigma about 21). Larger kernels cost seconds on big
// matrices and blur thermal edges away anyway.
constexpr int MAX_BLUR_RADIUS = 64;
// Robust gradient scale: this percentile of |grad| (falls back to the maximum).
constexpr double MAG_REF_PERCENTILE = 0.99;
// Gradient magnitudes below this count as zero when choosing mag_ref.
constexpr float MIN_MAG_REF = 1e-6f;

}  // namespace

std::vector<float> GaussianBlur(const std::vector<float>& data, int width, int height,
                                float sigma)
{
  if (sigma <= 0.0f || width <= 0 || height <= 0 ||
      data.size() != static_cast<size_t>(width) * static_cast<size_t>(height))
  {
    return data;
  }

  const int radius =
      std::min(MAX_BLUR_RADIUS, std::max(1, static_cast<int>(std::ceil(3.0f * sigma))));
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
  std::vector<float> out(data.size(), 0.0f);
  const size_t w = static_cast<size_t>(width);

  // Horizontal pass: clamp only near the borders.
  for (int y = 0; y < height; ++y)
  {
    const float* row = data.data() + static_cast<size_t>(y) * w;
    float* dst = tmp.data() + static_cast<size_t>(y) * w;
    for (int x = 0; x < width; ++x)
    {
      float acc = 0.0f;
      if (x >= radius && x + radius < width)
      {
        const float* src = row + (x - radius);
        for (int i = 0; i <= 2 * radius; ++i) acc += kernel[static_cast<size_t>(i)] * src[i];
      }
      else
      {
        for (int i = -radius; i <= radius; ++i)
        {
          const int sx = std::clamp(x + i, 0, width - 1);
          acc += kernel[static_cast<size_t>(i + radius)] * row[sx];
        }
      }
      dst[x] = acc;
    }
  }

  // Vertical pass: accumulate whole rows so memory is read sequentially.
  for (int y = 0; y < height; ++y)
  {
    float* dst = out.data() + static_cast<size_t>(y) * w;
    for (int i = -radius; i <= radius; ++i)
    {
      const int sy = std::clamp(y + i, 0, height - 1);
      const float k = kernel[static_cast<size_t>(i + radius)];
      const float* src = tmp.data() + static_cast<size_t>(sy) * w;
      for (size_t x = 0; x < w; ++x) dst[x] += k * src[x];
    }
  }
  return out;
}

std::vector<float> SmoothValid(const std::vector<float>& data, int width, int height, float sigma)
{
  const auto finite = [](float v) { return std::isfinite(v); };
  if (std::all_of(data.begin(), data.end(), finite))
    return GaussianBlur(data, width, height, sigma);

  // Normalised convolution: blur the data with zeros in the gaps and divide by the blurred mask.
  // The mean is taken out first, so a large offset (kelvin, raw counts) costs no precision.
  double sum = 0.0;
  size_t count = 0;
  for (const float v : data)
  {
    if (!finite(v))
      continue;
    sum += static_cast<double>(v);
    ++count;
  }
  const auto mean = static_cast<float>(count > 0 ? sum / static_cast<double>(count) : 0.0);
  std::vector<float> filled(data.size(), 0.0f);
  std::vector<float> weight(data.size(), 0.0f);
  for (size_t i = 0; i < data.size(); ++i)
  {
    if (!finite(data[i]))
      continue;
    filled[i] = data[i] - mean;
    weight[i] = 1.0f;
  }
  filled = GaussianBlur(filled, width, height, sigma);
  weight = GaussianBlur(weight, width, height, sigma);
  for (size_t i = 0; i < data.size(); ++i)
  {
    // The own weight of a valid sample is part of the sum, so it is never 0
    filled[i] =
        finite(data[i]) ? filled[i] / weight[i] + mean : std::numeric_limits<float>::quiet_NaN();
  }
  return filled;
}

EdgeField BuildEdgeField(const std::vector<float>& data, int width, int height, float sigma)
{
  EdgeField f;
  if (width <= 0 || height <= 0 || data.size() != static_cast<size_t>(width) * height) return f;

  f.width = width;
  f.height = height;
  f.value = SmoothValid(data, width, height, sigma);
  const size_t n = f.value.size();
  f.gx.assign(n, 0.0f);
  f.gy.assign(n, 0.0f);
  f.mag.assign(n, 0.0f);

  auto v = [&](int x, int y) { return f.value[static_cast<size_t>(y) * width + x]; };

  for (int y = 0; y < height; ++y)
  {
    for (int x = 0; x < width; ++x)
    {
      if (!std::isfinite(v(x, y)))
        continue;
      int xl = std::max(x - 1, 0);
      int xr = std::min(x + 1, width - 1);
      int yu = std::max(y - 1, 0);
      int yd = std::min(y + 1, height - 1);
      // A missing neighbour is replaced by the sample itself, like the image border
      if (!std::isfinite(v(xl, y)))
        xl = x;
      if (!std::isfinite(v(xr, y)))
        xr = x;
      if (!std::isfinite(v(x, yu)))
        yu = y;
      if (!std::isfinite(v(x, yd)))
        yd = y;
      const float dx = (xr > xl) ? (v(xr, y) - v(xl, y)) / static_cast<float>(xr - xl) : 0.0f;
      const float dy = (yd > yu) ? (v(x, yd) - v(x, yu)) / static_cast<float>(yd - yu) : 0.0f;
      const size_t i = static_cast<size_t>(y) * width + x;
      f.gx[i] = dx;
      f.gy[i] = dy;
      f.mag[i] = std::sqrt(dx * dx + dy * dy);
    }
  }

  // High percentile as robust scale; fall back to max for very sparse edges. Non-finite
  // magnitudes are excluded: NaN breaks the strict weak ordering nth_element needs.
  std::vector<float> sorted;
  sorted.reserve(n);
  for (size_t i = 0; i < n; ++i)
  {
    // The zeros of missing samples would lower the percentile
    if (std::isfinite(f.mag[i]) && std::isfinite(f.value[i]))
      sorted.push_back(f.mag[i]);
  }
  float ref = 0.0f;
  if (!sorted.empty())
  {
    const size_t k = std::min(sorted.size() - 1,
                              static_cast<size_t>(MAG_REF_PERCENTILE *
                                                  static_cast<double>(sorted.size())));
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(k),
                     sorted.end());
    ref = sorted[k];
    if (ref < MIN_MAG_REF) ref = *std::max_element(sorted.begin(), sorted.end());
  }
  f.mag_ref = ref > MIN_MAG_REF ? ref : 1.0f;
  return f;
}

}  // namespace edgefit
