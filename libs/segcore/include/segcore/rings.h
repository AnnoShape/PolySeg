#ifndef POLYSEG_SEGCORE_RINGS_H
#define POLYSEG_SEGCORE_RINGS_H

#include <segcore/types.h>

#include <optional>
#include <vector>

// Objects with holes and with several parts.
//
// Such an object is still one closed outline, so it stays one line of the label file: its rings
// are connected by bridges, edges that are passed once in each direction. With an outer ring
// a b c d and a hole h i j the outline is, for example,
//
//   a b h i j h b c d
//
// A bridge has no width. It changes neither the even-odd inside of the outline nor its area, for
// which holes run in the opposite direction. Its ends are repeated exactly, which is how
// SplitRings() finds the rings again, also after the outline was written to a file.
namespace segcore
{

using Outline = std::vector<Point2D>;

// The rings of an outline as vertex indices. Of a repeated bridge end only the first copy is
// listed. An outline without bridges is one ring with every vertex.
std::vector<std::vector<int>> RingIndices(const Outline& outline);

// For every edge of the outline, from vertex i to the next one, whether it is a bridge. `rings`
// is RingIndices(outline).
std::vector<bool> BridgeEdges(const Outline& outline, const std::vector<std::vector<int>>& rings);

// The rings as separate outlines.
std::vector<Outline> SplitRings(const Outline& outline);

// One outline from rings that do not cross each other. Rings inside an odd number of others are
// holes. Rings with fewer than kMinPolygonPoints vertices are left out.
Outline JoinRings(std::vector<Outline> rings);

// Outer rings with their holes, each joined into an outline of its own: the parts of the object.
std::vector<Outline> SplitParts(const Outline& outline);

// True when an edge of a crosses an edge of b. Outlines that only touch do not cross.
bool OutlinesCross(const Outline& a, const Outline& b);

// Joins two outlines into one object; the one that lies inside the other becomes a hole.
// std::nullopt when they cross or are the same.
std::optional<Outline> JoinOutlines(const Outline& a, const Outline& b);

// Edits of one vertex that keep the bridges intact.
Outline WithMovedVertex(const Outline& outline, int index, Point2D target);
// Removes a ring that would be left with fewer than kMinPolygonPoints vertices. The outline is
// unchanged when it is the last ring.
Outline WithoutVertex(const Outline& outline, int index);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_RINGS_H
