#ifndef POLYSEG_SEGCORE_RASTERIZE_H
#define POLYSEG_SEGCORE_RASTERIZE_H

#include <segcore/types.h>

#include <cstdint>
#include <vector>

namespace segcore
{

// The pixels begin_x .. end_x - 1 of row y.
struct PixelSpan
{
  int y = 0;
  int begin_x = 0;
  int end_x = 0;

  bool operator==(const PixelSpan& other) const
  {
    return y == other.y && begin_x == other.begin_x && end_x == other.end_x;
  }
};

// The pixels of a width x height image whose centre (x + 0.5, y + 0.5) lies inside the outline
// (even-odd rule, so holes and parts connected by bridges are respected; see rings.h). Ordered by
// row, then column; spans are not empty and do not overlap.
//
// A centre exactly on an edge belongs to the polygon on its right, or below it for a horizontal
// edge: polygons with a common border neither share a pixel nor leave one out. The opposite of
// TraceMask(): the outlines of a mask give the same pixels again.
//
// The outline may reach beyond the image. Empty with fewer than kMinPolygonPoints vertices and
// with a coordinate that is not finite or larger than 1e12.
std::vector<PixelSpan> RasterizeOutline(const std::vector<Point2D>& outline, int width, int height);

// Number of pixels in the spans.
int64_t PixelCount(const std::vector<PixelSpan>& spans);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_RASTERIZE_H
