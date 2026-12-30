#ifndef POLYSEG_EDGEFIT_EDGE_FIELD_H
#define POLYSEG_EDGEFIT_EDGE_FIELD_H

#include <cstddef>
#include <vector>

namespace edgefit
{

// Smoothed scalar field (e.g. temperature in degrees Celsius) with its gradient.
// Sample (x, y) lives at integer pixel coordinates, matching the polygon vertex
// convention used by segcore (vertex = pixel index).
struct EdgeField
{
  int width = 0;
  int height = 0;
  std::vector<float> value;  // smoothed field; NaN = missing
  std::vector<float> gx;     // d(value)/dx, units per pixel
  std::vector<float> gy;     // d(value)/dy, units per pixel
  std::vector<float> mag;    // |grad(value)|
  // Robust gradient scale (high percentile of mag); used to normalise costs so
  // that parameters do not depend on the absolute temperature contrast.
  float mag_ref = 1.0f;

  bool IsValid() const { return width > 0 && height > 0 && !mag.empty(); }
  int Index(int x, int y) const { return y * width + x; }
  float MagAt(int x, int y) const { return mag[static_cast<std::size_t>(Index(x, y))]; }
  // Bilinear interpolation of |grad|, clamped to the image.
  float SampleMag(float x, float y) const;
};

// Separable Gaussian blur with replicated borders. sigma <= 0, or a data size
// that does not match width x height, returns a copy. The kernel radius is
// limited to 64 px (sigma about 21).
std::vector<float> GaussianBlur(const std::vector<float>& data, int width, int height,
                                float sigma);

// GaussianBlur() for data with missing (non-finite) samples: each valid sample is the weighted
// mean of the valid samples around it, a missing one becomes NaN. The same as GaussianBlur()
// when nothing is missing.
std::vector<float> SmoothValid(const std::vector<float>& data, int width, int height, float sigma);

// Builds the edge field: Gaussian smoothing (SmoothValid) followed by a central-difference
// gradient. Missing samples have the value NaN and no gradient, and the border of a missing
// area is not an edge: next to it the difference uses the valid side only.
EdgeField BuildEdgeField(const std::vector<float>& data, int width, int height, float sigma);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_EDGE_FIELD_H
