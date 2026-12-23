#ifndef POLYSEG_EDGEFIT_ISOLINES_H
#define POLYSEG_EDGEFIT_ISOLINES_H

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

// Marching squares over all levels origin + k * step that cross the field.
// Coordinates are in pixel-index space (sample (x, y) at integer coordinates).
// Saddle cells are disambiguated with the cell-centre average.
std::vector<IsoSegment> ComputeIsolines(const std::vector<float>& data, int width, int height,
                                        float step, float origin = 0.0f);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_ISOLINES_H
