#include <edgefit/livewire.h>
#include <edgefit/value_region.h>
#include <segcore/geometry.h>
#include <segcore/mask_polygons.h>
#include <segcore/rings.h>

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

using segcore::Point2D;

constexpr int kBins = 4096;
// Follows the pixel steps of a slanted edge as one line (pixels).
constexpr float kOutlineTolerance = 0.75f;
// Joining parts takes time that grows with the square of the number of vertices.
constexpr size_t kMaxJoinedVertices = 5000;

PixelRect Clipped(PixelRect rect, int width, int height)
{
  return {std::max(0, rect.x0), std::max(0, rect.y0), std::min(width, rect.x1),
          std::min(height, rect.y1)};
}

bool IsValid(const std::vector<float>& values, int width, int height, const PixelRect& rect)
{
  return width > 0 && height > 0 &&
         values.size() == static_cast<size_t>(width) * static_cast<size_t>(height) &&
         rect.x0 < rect.x1 && rect.y0 < rect.y1;
}

// The pixels of `rect` that are on one side of the threshold, one connected region at a time.
class RegionFinder
{
 public:
  RegionFinder(const std::vector<float>& values, int width, PixelRect rect, double threshold)
      : values_(values),
        width_(width),
        rect_(rect),
        threshold_(threshold),
        columns_(rect.x1 - rect.x0),
        rows_(rect.y1 - rect.y0),
        label_(static_cast<size_t>(columns_) * static_cast<size_t>(rows_), 0)
  {
  }

  int Columns() const { return columns_; }
  int Rows() const { return rows_; }
  int LabelAt(int x, int y) const { return label_[Index(x, y)]; }
  PixelRect EmptyBox() const { return {columns_, rows_, 0, 0}; }

  // Position relative to the rect; std::nullopt for a pixel without a value.
  std::optional<bool> IsAbove(int x, int y) const
  {
    const float value = values_[static_cast<size_t>(y + rect_.y0) * static_cast<size_t>(width_) +
                                static_cast<size_t>(x + rect_.x0)];
    if (!std::isfinite(value))
    {
      return std::nullopt;
    }
    return static_cast<double>(value) > threshold_;
  }

  // Gives `label` to the region of the pixel and extends `box` (relative to the rect) to it;
  // returns its number of pixels.
  int Fill(int x, int y, int label, PixelRect* box)
  {
    const std::optional<bool> side = IsAbove(x, y);
    if (!side.has_value())
    {
      return 0;
    }
    const auto take = [&](int px, int py)
    {
      if (px < 0 || py < 0 || px >= columns_ || py >= rows_ || label_[Index(px, py)] != 0 ||
          IsAbove(px, py) != side)
      {
        return;
      }
      label_[Index(px, py)] = label;
      stack_.push_back({px, py});
    };
    int count = 0;
    take(x, y);
    while (!stack_.empty())
    {
      const Pixel p = stack_.back();
      stack_.pop_back();
      ++count;
      box->x0 = std::min(box->x0, p.x);
      box->y0 = std::min(box->y0, p.y);
      box->x1 = std::max(box->x1, p.x + 1);
      box->y1 = std::max(box->y1, p.y + 1);
      take(p.x - 1, p.y);
      take(p.x + 1, p.y);
      take(p.x, p.y - 1);
      take(p.x, p.y + 1);
    }
    return count;
  }

 private:
  size_t Index(int x, int y) const
  {
    return static_cast<size_t>(y) * static_cast<size_t>(columns_) + static_cast<size_t>(x);
  }

  const std::vector<float>& values_;
  int width_;
  PixelRect rect_;
  double threshold_;
  int columns_;
  int rows_;
  std::vector<int> label_;
  std::vector<Pixel> stack_;
};

// The regions with this label as outlines along the pixel edges, holes filled, in image
// coordinates.
std::vector<std::vector<Point2D>> TraceLabel(const RegionFinder& finder, int label,
                                             const PixelRect& box, const PixelRect& rect)
{
  const int columns = box.x1 - box.x0;
  const int rows = box.y1 - box.y0;
  std::vector<uint8_t> mask;
  mask.reserve(static_cast<size_t>(columns) * static_cast<size_t>(rows));
  for (int y = box.y0; y < box.y1; ++y)
  {
    for (int x = box.x0; x < box.x1; ++x)
    {
      mask.push_back(finder.LabelAt(x, y) == label ? 1 : 0);
    }
  }
  std::vector<std::vector<Point2D>> rings = segcore::TraceMask(mask, columns, rows).outer;
  for (std::vector<Point2D>& ring : rings)
  {
    for (Point2D& p : ring)
    {
      p.x += rect.x0 + box.x0;
      p.y += rect.y0 + box.y0;
    }
  }
  return rings;
}

// The centre of the top-left pixel of a region, which lies on no outline.
Point2D InnerPoint(const std::vector<Point2D>& ring)
{
  const Point2D corner =
      *std::min_element(ring.begin(), ring.end(), [](const Point2D& a, const Point2D& b)
                        { return a.y != b.y ? a.y < b.y : a.x < b.x; });
  return {corner.x + 0.5, corner.y + 0.5};
}

// Removes the regions that lie in a filled hole of another one.
void RemoveNested(std::vector<std::vector<Point2D>>* rings)
{
  std::vector<std::vector<Point2D>> kept;
  for (size_t i = 0; i < rings->size(); ++i)
  {
    const Point2D inner = InnerPoint((*rings)[i]);
    bool nested = false;
    for (size_t j = 0; j < rings->size(); ++j)
    {
      nested = nested || (i != j && segcore::PointInPolygon((*rings)[j], inner));
    }
    if (!nested)
    {
      kept.push_back((*rings)[i]);
    }
  }
  *rings = std::move(kept);
}

bool CanJoin(const std::vector<std::vector<Point2D>>& rings)
{
  size_t vertices = 0;
  for (const std::vector<Point2D>& ring : rings)
  {
    vertices += ring.size();
  }
  if (vertices > kMaxJoinedVertices)
  {
    return false;
  }
  for (size_t i = 0; i < rings.size(); ++i)
  {
    for (size_t j = i + 1; j < rings.size(); ++j)
    {
      if (segcore::OutlinesCross(rings[i], rings[j]))
      {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

std::optional<double> OtsuThreshold(const std::vector<float>& values, int width, int height,
                                    PixelRect rect)
{
  rect = Clipped(rect, width, height);
  if (!IsValid(values, width, height, rect))
  {
    return std::nullopt;
  }
  const auto for_each = [&](const auto& visit)
  {
    for (int y = rect.y0; y < rect.y1; ++y)
    {
      for (int x = rect.x0; x < rect.x1; ++x)
      {
        const float value =
            values[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
        if (std::isfinite(value))
        {
          visit(static_cast<double>(value));
        }
      }
    }
  };
  double low = std::numeric_limits<double>::infinity();
  double high = -low;
  for_each(
      [&](double value)
      {
        low = std::min(low, value);
        high = std::max(high, value);
      });
  if (!(low < high))
  {
    return std::nullopt;
  }

  const double bin_width = (high - low) / kBins;
  std::vector<int64_t> histogram(kBins, 0);
  int64_t total = 0;
  for_each(
      [&](double value)
      {
        const int bin = static_cast<int>((value - low) / bin_width);
        ++histogram[static_cast<size_t>(std::min(bin, kBins - 1))];
        ++total;
      });
  // In bins: the scale does not change where the maximum is
  double sum_all = 0.0;
  for (int k = 0; k < kBins; ++k)
  {
    sum_all += static_cast<double>(histogram[static_cast<size_t>(k)]) * k;
  }
  double best = -1.0;
  int best_first = 0;
  int best_last = 0;
  int64_t count = 0;
  double sum = 0.0;
  for (int k = 0; k + 1 < kBins; ++k)
  {
    count += histogram[static_cast<size_t>(k)];
    sum += static_cast<double>(histogram[static_cast<size_t>(k)]) * k;
    if (count == 0 || count == total)
    {
      continue;
    }
    const double lower = static_cast<double>(count);
    const double upper = static_cast<double>(total - count);
    const double difference = sum / lower - (sum_all - sum) / upper;
    const double variance = lower * upper * difference * difference;
    if (variance > best * (1.0 + 1e-12))
    {
      best = variance;
      best_first = k;
      best_last = k;
    }
    else if (histogram[static_cast<size_t>(k)] == 0 && best_last == k - 1)
    {
      best_last = k;  // empty bins after the best one separate the same classes
    }
  }
  // The middle of the gap between the classes
  return low + ((best_first + best_last) / 2.0 + 1.0) * bin_width;
}

ValueRegion FindValueRegion(const std::vector<float>& values, int width, int height, PixelRect rect,
                            const std::vector<Pixel>& seeds, double threshold)
{
  ValueRegion result;
  rect = Clipped(rect, width, height);
  if (!IsValid(values, width, height, rect))
  {
    return result;
  }
  RegionFinder finder(values, width, rect, threshold);
  int wanted = 1;
  PixelRect box = finder.EmptyBox();
  if (seeds.empty())
  {
    int label = 0;
    for (int y = 0; y < finder.Rows(); ++y)
    {
      for (int x = 0; x < finder.Columns(); ++x)
      {
        if (finder.LabelAt(x, y) != 0 || finder.IsAbove(x, y) != std::optional<bool>(true))
        {
          continue;
        }
        PixelRect region_box = finder.EmptyBox();
        const int pixels = finder.Fill(x, y, ++label, &region_box);
        if (pixels > result.pixels)
        {
          result.pixels = pixels;
          wanted = label;
          box = region_box;
        }
      }
    }
  }
  for (const Pixel& seed : seeds)
  {
    if (seed.x >= rect.x0 && seed.y >= rect.y0 && seed.x < rect.x1 && seed.y < rect.y1)
    {
      result.pixels += finder.Fill(seed.x - rect.x0, seed.y - rect.y0, wanted, &box);
    }
  }
  if (result.pixels == 0)
  {
    return result;
  }

  std::vector<std::vector<Point2D>> traced = TraceLabel(finder, wanted, box, rect);
  RemoveNested(&traced);
  std::vector<std::vector<Point2D>> rings;
  for (const std::vector<Point2D>& ring : traced)
  {
    rings.push_back(SimplifyClosedOutline(ring, kOutlineTolerance));
  }
  if (rings.size() == 1)
  {
    result.outline = std::move(rings.front());
  }
  else if (CanJoin(rings))
  {
    result.outline = segcore::JoinRings(std::move(rings));
  }
  else if (CanJoin(traced))  // simplified over a thin gap
  {
    result.outline = segcore::JoinRings(std::move(traced));
  }
  else
  {
    result.outline = *std::max_element(
        rings.begin(), rings.end(), [](const auto& a, const auto& b)
        { return segcore::PolygonDoubleArea(a) < segcore::PolygonDoubleArea(b); });
    result.parts_left_out = true;
  }
  return result;
}

std::vector<Point2D> SimplifyClosedOutline(const std::vector<Point2D>& outline, float tolerance)
{
  if (outline.size() < static_cast<size_t>(segcore::kMinPolygonPoints))
  {
    return outline;
  }
  size_t far = 0;
  double best = -1.0;
  for (size_t i = 0; i < outline.size(); ++i)
  {
    const double distance = std::hypot(outline[i].x - outline[0].x, outline[i].y - outline[0].y);
    if (distance > best)
    {
      best = distance;
      far = i;
    }
  }
  const auto split = outline.begin() + static_cast<std::ptrdiff_t>(far);
  std::vector<Point2D> simplified = SimplifyDouglasPeucker({outline.begin(), split + 1}, tolerance);
  std::vector<Point2D> second(split, outline.end());
  second.push_back(outline.front());
  second = SimplifyDouglasPeucker(second, tolerance);
  if (second.size() > 2)
  {
    simplified.insert(simplified.end(), second.begin() + 1, second.end() - 1);
  }
  // Thin objects lose their width: keep at least half of the area
  if (simplified.size() < static_cast<size_t>(segcore::kMinPolygonPoints) ||
      segcore::PolygonDoubleArea(simplified) < 0.5 * segcore::PolygonDoubleArea(outline))
  {
    return outline;
  }
  return simplified;
}

}  // namespace edgefit
