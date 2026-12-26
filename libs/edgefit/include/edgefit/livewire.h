#ifndef POLYSEG_EDGEFIT_LIVEWIRE_H
#define POLYSEG_EDGEFIT_LIVEWIRE_H

#include <edgefit/edge_field.h>
#include <segcore/types.h>

#include <optional>
#include <vector>

namespace edgefit
{

// Coordinates: edgefit works in field sample coordinates, where sample (i, j) of the EdgeField
// lies at position (i, j). Positions at the interface are continuous (segcore::Point2D holds
// doubles); the searches run on the integer sample grid. Inputs are mapped to the nearest sample
// (clamped to the field) and found edge positions are returned as whole-sample doubles. Callers
// using image coordinates in the pixel-edge convention (pixel i spans [i, i + 1), its centre is
// i + 0.5) convert with sample = image - 0.5 and image = sample + 0.5.

struct Vec2
{
  float x = 0.0f;
  float y = 0.0f;
};

struct SnapParams
{
  float radius = 4.0f;  // search radius in pixels
  // Candidate maxima weaker than this fraction of the strongest response in the
  // search window are ignored (suppresses noise ridges).
  float min_relative_strength = 0.5f;
  // If the strongest response is below this fraction of EdgeField::mag_ref the
  // point is left unchanged (no edge nearby).
  float min_absolute_strength = 0.1f;
};

// Moves `p` to the nearest local maximum of |grad| within `radius`.
// With `normal` (need not be unit length) the search is a 1-D profile along the
// normal; otherwise a 2-D disk search over pixel neighbourhood maxima.
// Returns the maximum as a whole-sample position, or `p` unchanged (not rounded, not clamped)
// when no edge is found or `p` / `normal` is not finite.
segcore::Point2D SnapToGradientMaximum(const EdgeField& field, segcore::Point2D p,
                                       const SnapParams& params,
                                       std::optional<Vec2> normal = std::nullopt);

struct LiveWireParams
{
  float epsilon = 0.05f;         // cost = 1 / (epsilon + |grad| / mag_ref) + length_penalty
  float length_penalty = 0.05f;  // per-pixel penalty, discourages long detours
  int margin = 10;               // ROI = bbox(a, b) expanded by margin (pixels)
  float max_offset = -1.0f;      // if > 0: only pixels within this distance of segment ab
  // Keep the straight segment if both endpoints lie on the same image border
  // (object cut by the frame: there is no thermal edge to follow).
  bool keep_image_border_straight = true;
  // Keep the straight segment if the mean |grad| / mag_ref along the found path is
  // below this value (no edge between the endpoints; avoids wandering in noise).
  float min_mean_strength = 0.2f;
};

// Minimum-cost 8-connected pixel path from a to b (A* on the ROI).
// Returns the full pixel path including both endpoints, or {a, b} when the
// straight segment is kept (no path, image border, no edge along the path, both
// endpoints in the same sample, or a non-finite endpoint); {a} when a == b. Endpoints outside
// the field are clamped to it (a valid field only); otherwise the first and last points are the
// exact inputs a and b. Interior points are whole samples.
std::vector<segcore::Point2D> LiveWirePath(const EdgeField& field, segcore::Point2D a,
                                           segcore::Point2D b, const LiveWireParams& params);

// Douglas-Peucker simplification of an open polyline; endpoints always kept.
std::vector<segcore::Point2D> SimplifyDouglasPeucker(const std::vector<segcore::Point2D>& pts,
                                                     float tolerance);

struct FitParams
{
  // Cost parameters for each edge trace. FitPolygonToEdges overrides
  // livewire.max_offset and livewire.margin from max_offset below; setting them
  // here has no effect.
  LiveWireParams livewire;
  float simplify_tolerance = 0.5f;
  float max_offset = 6.0f;     // corridor half-width around each original edge
  bool snap_vertices = false;  // snap original vertices before tracing edges
  SnapParams snap;
};

// Re-traces every edge of a closed polygon along the minimum-cost path between its
// endpoints (constrained to max_offset from the original edge) and simplifies it.
// Original vertices are kept exactly (unless snap_vertices), also outside the field,
// so the result is a densified version of the input. A polygon with a non-finite vertex is returned
// unchanged.
std::vector<segcore::Point2D> FitPolygonToEdges(const EdgeField& field,
                                                const std::vector<segcore::Point2D>& polygon,
                                                const FitParams& params);

// Distance from point p to segment ab.
float DistanceToSegment(Vec2 p, Vec2 a, Vec2 b);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_LIVEWIRE_H
