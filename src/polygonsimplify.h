#ifndef POLYGONSIMPLIFY_H
#define POLYGONSIMPLIFY_H

#include <segcore/segment.h>
#include <segcore/types.h>

#include <vector>

// Fewer points for finished polygons.
namespace polygonsimplify
{

// The outline without the points that lie within `tolerance` pixels of the line between the points
// kept (Douglas-Peucker). `fixed` points always stay. Holes and parts stay what they are; the
// outline is returned as it is when simplified rings would cross or become degenerate.
std::vector<segcore::Point2D> Simplify(const std::vector<segcore::Point2D>& outline,
                                       double tolerance,
                                       const std::vector<segcore::Point2D>& fixed);

// Points of `segment` that another segment has at the same place. Without them a gap or an overlap
// would open between touching objects.
std::vector<segcore::Point2D> SharedPoints(const segcore::Segment& segment,
                                           const std::vector<segcore::Segment>& all);

}  // namespace polygonsimplify

#endif  // POLYGONSIMPLIFY_H
