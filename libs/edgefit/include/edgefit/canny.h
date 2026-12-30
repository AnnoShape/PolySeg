#ifndef POLYSEG_EDGEFIT_CANNY_H
#define POLYSEG_EDGEFIT_CANNY_H

#include <cstdint>
#include <vector>

namespace edgefit
{

// Parameters of the Canny edge detector. Manual thresholds are fractions of the strongest
// gradient magnitude of the image, so the same values work on grey levels and on temperatures.
struct CannyParams
{
  float sigma = 1.4f;  // Gaussian blur before the gradient, px; <= 0 skips the blur
  // Thresholds from the image itself: high = Otsu threshold of the thinned (non-maximum
  // suppressed) gradient magnitudes, low = kAutoLowRatio * high; when false, low and high
  // are used.
  bool auto_thresholds = true;
  float low = 0.1f;   // weak edge threshold, fraction of the maximum magnitude (0..1)
  float high = 0.3f;  // strong edge threshold, fraction of the maximum magnitude (0..1)
};

struct CannyResult
{
  int width = 0;
  int height = 0;
  std::vector<uint8_t> edges;  // 1 = edge pixel, row-major, width x height
  // Thresholds actually used, as fractions of max_magnitude (0 when there is no gradient)
  float low = 0.0f;
  float high = 0.0f;
  float max_magnitude = 0.0f;  // strongest Sobel magnitude after the blur

  bool IsValid() const { return width > 0 && height > 0 && !edges.empty(); }
};

// Low threshold of the automatic mode, as a fraction of the automatic high threshold.
constexpr float kAutoLowRatio = 0.4f;

// Canny edge detector: Gaussian blur, Sobel gradient, non-maximum suppression along the
// quantised gradient direction and hysteresis (8-connected) between the low and high
// thresholds. Borders are replicated. An edge is one pixel wide; on a plateau of equal
// magnitudes (sharp step between two pixels, flat-topped ramp) the first pixel along the
// gradient is kept. Returns an all-zero map for a uniform image and an invalid result when
// the data size does not match width x height. A manual low above high is lowered to high.
// Missing (non-finite) samples are left out of the blur and the gradient: they are not edges, and
// neither is the border of a missing area.
CannyResult Canny(const std::vector<float>& data, int width, int height, const CannyParams& params);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_CANNY_H
