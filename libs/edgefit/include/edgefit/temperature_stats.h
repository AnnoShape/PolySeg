#ifndef POLYSEG_EDGEFIT_TEMPERATURE_STATS_H
#define POLYSEG_EDGEFIT_TEMPERATURE_STATS_H

#include <segcore/types.h>

#include <optional>
#include <string>
#include <vector>

namespace edgefit
{

// Summary statistics of a set of samples. Non-finite samples are ignored, so
// count is the number of valid (finite) samples. stddev is the population
// standard deviation (divides by count).
struct ValueStats
{
  int count = 0;
  float min = 0.0f;
  float max = 0.0f;
  float mean = 0.0f;
  float stddev = 0.0f;

  bool IsValid() const { return count > 0; }
};

// Background ring around a polygon, in pixels: the ring holds the pixels outside
// the polygon whose Euclidean distance to the nearest polygon pixel is in
// (gap, gap + width]. Non-finite or negative values count as 0; a width of 0
// means no ring.
struct RingParams
{
  float gap = 2.0f;
  float width = 5.0f;
};

struct PolygonTemperatureStats
{
  int covered_pixels = 0;  // pixels covered by the polygon (see RasterizePolygon)
  ValueStats inside;       // valid samples of the covered pixels (boundary included)
  ValueStats ring;         // valid samples of the background ring

  bool HasDeltaT() const { return inside.IsValid() && ring.IsValid(); }
  // Mean inside minus mean of the background ring; 0 if !HasDeltaT().
  float DeltaT() const { return HasDeltaT() ? inside.mean - ring.mean : 0.0f; }
};

// Pixel mask (row-major, 1 = covered) of a polygon on a width x height grid.
// Vertices are image coordinates in the pixel-edge convention of
// segcore::Point2D: pixel (i, j) has its centre at (i + 0.5, j + 0.5). A pixel
// is covered when its centre lies inside the polygon (even-odd rule) or exactly
// on its boundary, so a polygon traced through the centres of the outermost
// pixels of an object covers all of them, and a polygon along pixel corners
// (e.g. a 10..20 square) covers exactly the pixels inside it (100). Fewer than
// three vertices cover only the pixel centres on the segments. A polygon with a
// non-finite vertex covers nothing.
std::vector<unsigned char> RasterizePolygon(const std::vector<segcore::Point2D>& polygon, int width,
                                            int height);

// Statistics of `field` (row-major, width x height, e.g. degrees C) for every
// polygon: inside the polygon, and in its background ring. Pixels covered by
// any other polygon of `polygons` are left out of the ring (e.g. the other leg).
// Returns one entry per polygon, in order; all empty for invalid input, empty
// for a polygon with a non-finite vertex.
std::vector<PolygonTemperatureStats> ComputeTemperatureStats(
    const std::vector<float>& field, int width, int height,
    const std::vector<std::vector<segcore::Point2D>>& polygons, const RingParams& ring = {});

// Single polygon; pixels covered by `exclude` are left out of the ring.
PolygonTemperatureStats ComputePolygonTemperatureStats(
    const std::vector<float>& field, int width, int height,
    const std::vector<segcore::Point2D>& polygon, const RingParams& ring = {},
    const std::vector<std::vector<segcore::Point2D>>& exclude = {});

// One row of the statistics export.
struct TemperatureStatsRow
{
  int polygon_index = 0;        // line of the polygon in the label file (0-based)
  unsigned int segment_id = 0;  // segcore::SegmentId of the polygon (0 = unknown)
  int class_id = 0;
  std::string class_name;
  PolygonTemperatureStats stats;
};

// Values that are the same for every row of one export.
struct TemperatureStatsCsvContext
{
  std::string image;               // image file name
  std::string temperature_source;  // "file" or "grey"
  float ring_gap_px = 0.0f;        // effective ring parameters (after image scaling)
  float ring_width_px = 0.0f;
  // Set for images whose values are not temperatures (numeric TIFF); may be empty.
  std::optional<std::string> pixel_value_unit;
};

// CSV export (comma separated, '.' decimal point regardless of the global
// locale, one header line):
// image,polygon_index,class_id,class_name,covered_pixels,valid_pixels,t_min,
// t_max,t_mean,t_std,ring_pixels,ring_mean,delta_t,temperature_source,
// ring_gap_px,ring_width_px
// Temperatures have 3 decimals; t_* are empty without valid samples, ring_mean
// is empty when the ring is empty, delta_t when the ring or the inside is.
// Text fields are quoted when they contain ',', '"' or a line break.
// With context.pixel_value_unit the same columns are called value_min, value_max, value_mean,
// value_std, delta and value_source, a column "unit" follows, and numbers have 7 significant
// digits, because the values may be of any magnitude.
std::string FormatTemperatureStatsCsv(const std::vector<TemperatureStatsRow>& rows,
                                      const TemperatureStatsCsvContext& context);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_TEMPERATURE_STATS_H
