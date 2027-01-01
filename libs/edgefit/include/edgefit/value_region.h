#ifndef POLYSEG_EDGEFIT_VALUE_REGION_H
#define POLYSEG_EDGEFIT_VALUE_REGION_H

#include <segcore/types.h>

#include <optional>
#include <vector>

// Outline of the connected pixels above (or below) a threshold, for picking an object by its
// pixel values. Meant for the threshold of Otsu's method plus a constant: the same constant then
// fits images of a different overall level.
namespace edgefit
{

// Pixels x0 <= x < x1, y0 <= y < y1.
struct PixelRect
{
  int x0 = 0;
  int y0 = 0;
  int x1 = 0;
  int y1 = 0;
};

struct Pixel
{
  int x = 0;
  int y = 0;
};

// Otsu's threshold: the value that separates the finite values of `rect` into two classes with
// the largest variance between them; values above it belong to the upper class. std::nullopt
// when there are fewer than two different values.
std::optional<double> OtsuThreshold(const std::vector<float>& values, int width, int height,
                                    PixelRect rect);

struct ValueRegion
{
  // One closed outline in image coordinates (segcore::Point2D), parts joined as in
  // segcore/rings.h. Empty when nothing was found.
  std::vector<segcore::Point2D> outline;
  int pixels = 0;  // in the regions, without the filled holes
  // The regions are too ragged to be joined: the outline is that of the largest one.
  bool parts_left_out = false;
};

// The 4-connected regions of `rect` that contain the `seeds`: for a seed above `threshold` the
// pixels above it, for any other seed the pixels up to it. Without seeds, the largest region
// above the threshold. Pixels without a finite value belong to no region. Holes are filled.
ValueRegion FindValueRegion(const std::vector<float>& values, int width, int height, PixelRect rect,
                            const std::vector<Pixel>& seeds, double threshold);

// Douglas-Peucker on a closed outline, split at the vertex farthest from the first one. The
// outline itself when the result would be degenerate (objects of a few pixels).
std::vector<segcore::Point2D> SimplifyClosedOutline(const std::vector<segcore::Point2D>& outline,
                                                    float tolerance);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_VALUE_REGION_H
