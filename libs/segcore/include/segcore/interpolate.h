#ifndef POLYSEG_SEGCORE_INTERPOLATE_H
#define POLYSEG_SEGCORE_INTERPOLATE_H

#include <segcore/rings.h>
#include <segcore/segment.h>
#include <segcore/types.h>

#include <optional>
#include <utility>
#include <vector>

// Shapes between two outlines of the same object, for the frames of a sequence between two
// annotated ones.
namespace segcore
{

class OutlineMorph
{
 public:
  // std::nullopt when the outlines cannot be related: too few points, no area, or a different
  // number of rings (holes and parts, see rings.h).
  static std::optional<OutlineMorph> Create(const Outline& from, const Outline& to);

  // The outline at t in [0, 1]: 0 has the shape of `from`, 1 of `to`. An outline that was
  // copied and edited keeps its vertices; otherwise the vertices of both outlines are used.
  // std::nullopt when the moving rings of one object would cross each other.
  std::optional<Outline> At(double t) const;

 private:
  // Corresponding points: from[i] moves to to[i].
  struct RingPair
  {
    Outline from;
    Outline to;
  };

  static RingPair PairPoints(Outline from, Outline to);

  std::vector<RingPair> rings_;
};

// Pairs of indices (a, b) of segments of the same class that are most likely the same object:
// the nearest in place and size first, each segment at most once. In the order of `a`.
std::vector<std::pair<int, int>> MatchSegments(const std::vector<Segment>& a,
                                               const std::vector<Segment>& b);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_INTERPOLATE_H
