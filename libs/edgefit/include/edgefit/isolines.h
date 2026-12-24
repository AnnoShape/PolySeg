#ifndef POLYSEG_EDGEFIT_ISOLINES_H
#define POLYSEG_EDGEFIT_ISOLINES_H

#include <cstddef>
#include <vector>

namespace edgefit
{

struct IsoSegment
{
  float x1 = 0.0f;
  float y1 = 0.0f;
  float x2 = 0.0f;
  float y2 = 0.0f;
  int level_index = 0;  // level value = origin + level_index * step
};

// Levels a single cell may cross. A cell spanning more levels is a discontinuity
// (e.g. a NODATA pixel next to valid data), not a set of meaningful isolines, and is
// skipped.
constexpr int kMaxIsoLevelsPerCell = 1000;

// Upper bound on the number of segments returned (500 k segments = 10 MB). Normal
// thermal frames stay far below it; it guards against fields with many finite
// outliers or a step far too small for the value range.
constexpr size_t kMaxIsoSegments = 500'000;

// What ComputeIsolines left out. Both mean the isolines are incomplete, typically
// because the step is too small for the value range.
struct IsolineStats
{
  bool truncated = false;  // stopped at max_segments
  int skipped_cells = 0;   // cells over kMaxIsoLevelsPerCell or outside the int level range
};

// Marching squares over all levels origin + k * step that cross the field.
// Coordinates are in pixel-index space (sample (x, y) at integer coordinates).
// Saddle cells are disambiguated with the cell-centre average.
// Cells with a non-finite corner, cells crossing more than kMaxIsoLevelsPerCell levels
// and cells whose level index does not fit in an int are skipped (the latter two are
// counted in stats->skipped_cells). Computation stops once max_segments segments have
// been produced (stats->truncated). stats may be null.
std::vector<IsoSegment> ComputeIsolines(const std::vector<float>& data, int width, int height,
                                        float step, float origin = 0.0f,
                                        size_t max_segments = kMaxIsoSegments,
                                        IsolineStats* stats = nullptr);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_ISOLINES_H
