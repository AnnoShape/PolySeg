#include "edgefit/temperature_stats.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <locale>
#include <numeric>
#include <sstream>

namespace edgefit
{

namespace
{

constexpr double kFar = 1e20;  // "no feature" for the squared distance transform

// Rectangular region of the image; masks over a region are row-major, w x h.
struct Region
{
  int x0 = 0;
  int y0 = 0;
  int w = 0;
  int h = 0;

  size_t Index(int x, int y) const { return static_cast<size_t>(y - y0) * w + (x - x0); }
};

// Marks the pixels of `region` covered by `polygon` (see RasterizePolygon) in `mask`.
void RasterizeInto(const std::vector<segcore::Point2D>& polygon, const Region& region,
                   std::vector<unsigned char>& mask)
{
  const size_t n = polygon.size();
  if (n == 0 || region.w <= 0 || region.h <= 0)
    return;
  const int rx1 = region.x0 + region.w - 1;
  const int ry1 = region.y0 + region.h - 1;

  // Interior: even-odd scanline through pixel centres. The half-open rule
  // (y0 <= y < y1) counts a vertex shared by two edges exactly once. Covers
  // every pixel centre inside or on a non-horizontal edge, except on the last
  // (largest y) row of each edge and on horizontal edges: the boundary pass adds those.
  if (n >= 3)
  {
    int y_min = polygon[0].y;
    int y_max = polygon[0].y;
    for (const auto& p : polygon)
    {
      y_min = std::min(y_min, p.y);
      y_max = std::max(y_max, p.y);
    }
    y_min = std::max(y_min, region.y0);
    y_max = std::min(y_max, ry1);
    std::vector<double> xs;
    for (int y = y_min; y <= y_max; ++y)
    {
      xs.clear();
      for (size_t i = 0; i < n; ++i)
      {
        const auto& a = polygon[i];
        const auto& b = polygon[(i + 1) % n];
        if ((a.y <= y && y < b.y) || (b.y <= y && y < a.y))
          xs.push_back(a.x + static_cast<double>(y - a.y) * (b.x - a.x) / (b.y - a.y));
      }
      std::sort(xs.begin(), xs.end());
      for (size_t k = 0; k + 1 < xs.size(); k += 2)
      {
        const double lo = std::max(std::ceil(xs[k]), static_cast<double>(region.x0));
        const double hi = std::min(std::floor(xs[k + 1]), static_cast<double>(rx1));
        for (int x = static_cast<int>(lo); x <= static_cast<int>(hi); ++x)
          mask[region.Index(x, y)] = 1;
      }
    }
  }

  // Boundary: exactly the pixel centres (lattice points) on each edge.
  const size_t edges = n == 1 ? 1 : n;
  for (size_t i = 0; i < edges; ++i)
  {
    const auto& a = polygon[i];
    const auto& b = polygon[(i + 1) % n];
    if (std::max(a.x, b.x) < region.x0 || std::min(a.x, b.x) > rx1 ||
        std::max(a.y, b.y) < region.y0 || std::min(a.y, b.y) > ry1)
      continue;
    const std::int64_t dx = static_cast<std::int64_t>(b.x) - a.x;
    const std::int64_t dy = static_cast<std::int64_t>(b.y) - a.y;
    const std::int64_t steps = std::gcd(std::llabs(dx), std::llabs(dy));
    const std::int64_t sx = steps == 0 ? 0 : dx / steps;
    const std::int64_t sy = steps == 0 ? 0 : dy / steps;
    for (std::int64_t s = 0; s <= steps; ++s)
    {
      const std::int64_t x = a.x + s * sx;
      const std::int64_t y = a.y + s * sy;
      if (x >= region.x0 && y >= region.y0 && x <= rx1 && y <= ry1)
        mask[region.Index(static_cast<int>(x), static_cast<int>(y))] = 1;
    }
  }
}

// 1-D squared Euclidean distance transform of a sampled function
// (Felzenszwalb & Huttenlocher, "Distance Transforms of Sampled Functions", 2012):
// d[q] = min_p ((q - p)^2 + f[p]). v, z are scratch buffers of size n and n + 1.
void DistanceTransform1d(const std::vector<double>& f, int n, std::vector<double>& d,
                         std::vector<int>& v, std::vector<double>& z)
{
  // Abscissa where the parabolas rooted at q and p intersect.
  const auto intersection = [&f](int q, int p)
  {
    const double fq = f[q] + static_cast<double>(q) * q;
    const double fp = f[p] + static_cast<double>(p) * p;
    return (fq - fp) / (2.0 * (q - p));
  };
  int k = 0;
  v[0] = 0;
  z[0] = -kFar;
  z[1] = kFar;
  for (int q = 1; q < n; ++q)
  {
    double s = intersection(q, v[k]);
    while (s <= z[k])
    {
      --k;
      s = intersection(q, v[k]);
    }
    ++k;
    v[k] = q;
    z[k] = s;
    z[k + 1] = kFar;
  }
  k = 0;
  for (int q = 0; q < n; ++q)
  {
    while (z[k + 1] < q)
      ++k;
    const double diff = q - v[k];
    d[q] = diff * diff + f[v[k]];
  }
}

class StatsAccumulator
{
 public:
  void Add(float value)
  {
    if (!std::isfinite(value))
      return;
    if (count_ == 0)
    {
      min_ = max_ = value;
    }
    else
    {
      min_ = std::min(min_, value);
      max_ = std::max(max_, value);
    }
    // Welford's online algorithm: numerically stable mean and variance.
    ++count_;
    const double delta = static_cast<double>(value) - mean_;
    mean_ += delta / count_;
    m2_ += delta * (static_cast<double>(value) - mean_);
  }

  ValueStats Result() const
  {
    ValueStats s;
    s.count = count_;
    if (count_ == 0)
      return s;
    s.min = min_;
    s.max = max_;
    s.mean = static_cast<float>(mean_);
    s.stddev = static_cast<float>(std::sqrt(m2_ / count_));
    return s;
  }

 private:
  int count_ = 0;
  float min_ = 0.0f;
  float max_ = 0.0f;
  double mean_ = 0.0;
  double m2_ = 0.0;
};

std::string CsvField(const std::string& text)
{
  if (text.find_first_of(",\"\r\n") == std::string::npos)
    return text;
  std::string out = "\"";
  for (char c : text)
  {
    if (c == '"')
      out += '"';
    out += c;
  }
  out += '"';
  return out;
}

// Statistics of polygons[0 .. compute_count); every polygon of `polygons`
// other than the current one is excluded from the ring.
std::vector<PolygonTemperatureStats> Compute(
    const std::vector<float>& field, int width, int height,
    const std::vector<std::vector<segcore::Point2D>>& polygons, size_t compute_count,
    const RingParams& ring)
{
  if (width <= 0 || height <= 0 || field.size() != static_cast<size_t>(width) * height)
    return std::vector<PolygonTemperatureStats>(compute_count);
  std::vector<PolygonTemperatureStats> result(compute_count);

  // Ring radii, sanitized: NaN / negative -> 0, everything clamped to the image
  // diagonal (no pixel of the image is farther away).
  const double diagonal = std::hypot(static_cast<double>(width), static_cast<double>(height));
  const double inner = ring.gap > 0.0f ? std::min(static_cast<double>(ring.gap), diagonal) : 0.0;
  const double ring_width =
      ring.width > 0.0f ? std::min(static_cast<double>(ring.width), diagonal) : 0.0;
  const double outer = std::min(inner + ring_width, diagonal);
  const bool has_ring = ring_width > 0.0 && outer > inner;
  const int margin = has_ring ? static_cast<int>(std::ceil(outer)) : 0;

  const Region image{0, 0, width, height};
  std::vector<unsigned char> any_polygon;  // union of all polygons, for ring exclusion
  if (has_ring && polygons.size() > 1)
  {
    any_polygon.assign(static_cast<size_t>(width) * height, 0);
    for (const auto& polygon : polygons)
      RasterizeInto(polygon, image, any_polygon);
  }

  std::vector<unsigned char> mask;
  std::vector<double> dist;
  std::vector<double> f;
  std::vector<double> d;
  std::vector<int> v;
  std::vector<double> z;
  for (size_t p = 0; p < compute_count; ++p)
  {
    const auto& polygon = polygons[p];
    if (polygon.empty())
      continue;
    int bx0 = polygon[0].x;
    int bx1 = polygon[0].x;
    int by0 = polygon[0].y;
    int by1 = polygon[0].y;
    for (const auto& pt : polygon)
    {
      bx0 = std::min(bx0, pt.x);
      bx1 = std::max(bx1, pt.x);
      by0 = std::min(by0, pt.y);
      by1 = std::max(by1, pt.y);
    }
    if (bx1 < 0 || by1 < 0 || bx0 >= width || by0 >= height)
      continue;  // outside the image

    // Region of interest: polygon bounding box grown by the outer ring radius.
    Region roi;
    roi.x0 = std::max(0, bx0 - margin);
    roi.y0 = std::max(0, by0 - margin);
    roi.w = std::min(width - 1, bx1 + margin) - roi.x0 + 1;
    roi.h = std::min(height - 1, by1 + margin) - roi.y0 + 1;
    mask.assign(static_cast<size_t>(roi.w) * roi.h, 0);
    RasterizeInto(polygon, roi, mask);

    StatsAccumulator inside;
    int covered = 0;
    for (int y = roi.y0; y < roi.y0 + roi.h; ++y)
      for (int x = roi.x0; x < roi.x0 + roi.w; ++x)
      {
        if (!mask[roi.Index(x, y)])
          continue;
        ++covered;
        inside.Add(field[static_cast<size_t>(y) * width + x]);
      }
    result[p].covered_pixels = covered;
    result[p].inside = inside.Result();
    if (!has_ring || covered == 0)
      continue;

    // Exact squared Euclidean distance to the nearest polygon pixel: column
    // pass, then row pass (separable transform).
    dist.assign(mask.size(), 0.0);
    const int n_max = std::max(roi.w, roi.h);
    f.resize(n_max);
    d.resize(n_max);
    v.resize(n_max);
    z.resize(n_max + 1);
    for (int x = 0; x < roi.w; ++x)
    {
      for (int y = 0; y < roi.h; ++y)
        f[y] = mask[static_cast<size_t>(y) * roi.w + x] ? 0.0 : kFar;
      DistanceTransform1d(f, roi.h, d, v, z);
      for (int y = 0; y < roi.h; ++y)
        dist[static_cast<size_t>(y) * roi.w + x] = d[y];
    }
    for (int y = 0; y < roi.h; ++y)
    {
      for (int x = 0; x < roi.w; ++x)
        f[x] = dist[static_cast<size_t>(y) * roi.w + x];
      DistanceTransform1d(f, roi.w, d, v, z);
      for (int x = 0; x < roi.w; ++x)
        dist[static_cast<size_t>(y) * roi.w + x] = d[x];
    }

    StatsAccumulator background;
    const double inner2 = inner * inner;
    const double outer2 = outer * outer;
    for (int y = roi.y0; y < roi.y0 + roi.h; ++y)
      for (int x = roi.x0; x < roi.x0 + roi.w; ++x)
      {
        const size_t local = roi.Index(x, y);
        const double d2 = dist[local];
        if (mask[local] || d2 <= inner2 || d2 > outer2)
          continue;
        const size_t global = static_cast<size_t>(y) * width + x;
        if (!any_polygon.empty() && any_polygon[global])
          continue;  // another polygon
        background.Add(field[global]);
      }
    result[p].ring = background.Result();
  }
  return result;
}

}  // namespace

std::vector<unsigned char> RasterizePolygon(const std::vector<segcore::Point2D>& polygon, int width,
                                            int height)
{
  if (width <= 0 || height <= 0)
    return {};
  std::vector<unsigned char> mask(static_cast<size_t>(width) * height, 0);
  RasterizeInto(polygon, Region{0, 0, width, height}, mask);
  return mask;
}

std::vector<PolygonTemperatureStats> ComputeTemperatureStats(
    const std::vector<float>& field, int width, int height,
    const std::vector<std::vector<segcore::Point2D>>& polygons, const RingParams& ring)
{
  return Compute(field, width, height, polygons, polygons.size(), ring);
}

PolygonTemperatureStats ComputePolygonTemperatureStats(
    const std::vector<float>& field, int width, int height,
    const std::vector<segcore::Point2D>& polygon, const RingParams& ring,
    const std::vector<std::vector<segcore::Point2D>>& exclude)
{
  std::vector<std::vector<segcore::Point2D>> polygons;
  polygons.reserve(exclude.size() + 1);
  polygons.push_back(polygon);
  polygons.insert(polygons.end(), exclude.begin(), exclude.end());
  return Compute(field, width, height, polygons, 1, ring).front();
}

std::string FormatTemperatureStatsCsv(const std::vector<TemperatureStatsRow>& rows,
                                      const TemperatureStatsCsvContext& context)
{
  std::ostringstream out;
  out.imbue(std::locale::classic());  // '.' decimal point regardless of the UI locale
  out.setf(std::ios::fixed);
  out.precision(3);
  out << "image,polygon_index,class_id,class_name,covered_pixels,valid_pixels,t_min,t_max,"
         "t_mean,t_std,ring_pixels,ring_mean,delta_t,temperature_source,ring_gap_px,"
         "ring_width_px\n";
  const std::string image = CsvField(context.image);
  const std::string source = CsvField(context.temperature_source);
  for (const auto& row : rows)
  {
    const auto& in = row.stats.inside;
    const auto& bg = row.stats.ring;
    out << image << ',' << row.polygon_index << ',' << row.class_id << ','
        << CsvField(row.class_name) << ',' << row.stats.covered_pixels << ',' << in.count << ',';
    if (in.IsValid())
      out << in.min << ',' << in.max << ',' << in.mean << ',' << in.stddev << ',';
    else
      out << ",,,,";
    out << bg.count << ',';
    // ring_mean needs only the ring; delta_t needs the inside too
    if (bg.IsValid())
      out << bg.mean;
    out << ',';
    if (row.stats.HasDeltaT())
      out << row.stats.DeltaT();
    out << ',';
    out << source << ',' << context.ring_gap_px << ',' << context.ring_width_px << '\n';
  }
  return out.str();
}

}  // namespace edgefit
