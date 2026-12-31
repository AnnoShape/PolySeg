#include <gtest/gtest.h>
#include <segcore/shared_edges.h>

using namespace segcore;

namespace
{

using Points = std::vector<Point2D>;

Segment Make(SegmentId id, Points points)
{
  Segment seg;
  seg.id = id;
  seg.points = std::move(points);
  return seg;
}

const Points kSquare = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};

BoundaryPoint At(Point2D pos)
{
  return NearestBoundaryPoint(Make(1, kSquare), pos, 1.0).value();
}

}  // namespace

TEST(NearestBoundaryPointTest, PrefersAVertexToANearerEdge)
{
  const Segment square = Make(1, kSquare);
  const auto vertex = NearestBoundaryPoint(square, {96, 1}, 5.0);
  ASSERT_TRUE(vertex.has_value());
  EXPECT_EQ(vertex->pos, (Point2D{100, 0}));
  EXPECT_EQ(vertex->edge, 1);
  const auto edge = NearestBoundaryPoint(square, {50, 3}, 5.0);
  ASSERT_TRUE(edge.has_value());
  EXPECT_EQ(edge->pos, (Point2D{50, 0}));
  EXPECT_DOUBLE_EQ(edge->fraction, 0.5);
  EXPECT_DOUBLE_EQ(edge->distance, 3.0);
  EXPECT_FALSE(NearestBoundaryPoint(square, {50, 6}, 5.0).has_value());
  EXPECT_FALSE(NearestBoundaryPoint(Make(1, {}), {0, 0}, 5.0).has_value());
}

TEST(NearestBoundaryPointTest, SearchesAllSegmentsButTheSkippedOnes)
{
  const std::vector<Segment> segments = {Make(1, kSquare),
                                         Make(2, {{104, 50}, {200, 0}, {200, 99}})};
  // The vertex of 2 is further away than the edge of 1 and still wins
  EXPECT_EQ(NearestBoundaryPoint(segments, {101, 50}, 5.0, {})->id, 2u);
  EXPECT_EQ(NearestBoundaryPoint(segments, {101, 50}, 5.0, {2})->id, 1u);
  EXPECT_FALSE(NearestBoundaryPoint(segments, {101, 50}, 5.0, {1, 2}).has_value());
}

TEST(BoundaryPathTest, ShorterAndLongerWay)
{
  EXPECT_EQ(BoundaryPath(kSquare, At({50, 0}), At({100, 50}), false), (Points{{100, 0}}));
  EXPECT_EQ(BoundaryPath(kSquare, At({50, 0}), At({100, 50}), true),
            (Points{{0, 0}, {0, 100}, {100, 100}}));
  // The other direction across the first vertex of the list
  EXPECT_EQ(BoundaryPath(kSquare, At({30, 0}), At({0, 30}), false), (Points{{0, 0}}));
}

TEST(BoundaryPathTest, EndsAtVerticesAreNotRepeated)
{
  EXPECT_EQ(BoundaryPath(kSquare, At({0, 0}), At({100, 100}), false), (Points{{100, 0}}));
  EXPECT_TRUE(BoundaryPath(kSquare, At({0, 0}), At({100, 0}), false).empty());
  EXPECT_EQ(BoundaryPath(kSquare, At({0, 0}), At({100, 0}), true), (Points{{0, 100}, {100, 100}}));
}

TEST(BoundaryPathTest, BothPointsOnOneEdge)
{
  EXPECT_TRUE(BoundaryPath(kSquare, At({20, 0}), At({60, 0}), false).empty());
  EXPECT_TRUE(BoundaryPath(kSquare, At({60, 0}), At({20, 0}), false).empty());
  EXPECT_EQ(BoundaryPath(kSquare, At({60, 0}), At({20, 0}), true),
            (Points{{100, 0}, {100, 100}, {0, 100}, {0, 0}}));
  EXPECT_TRUE(BoundaryPath(kSquare, At({60, 0}), At({60, 0}), true).empty());
}

TEST(SharedVertexMoveTest, MovesTheVertexInEveryPolygonThatHasIt)
{
  const std::vector<Segment> segments = {Make(1, kSquare),
                                         Make(2, {{100, 0}, {200, 0}, {200, 100}, {100, 100}}),
                                         Make(3, {{300, 0}, {400, 0}, {400, 100}})};
  EXPECT_EQ(SegmentsSharingVertex(segments, 1, {100, 0}), (std::vector<SegmentId>{2}));
  const auto updates = SharedVertexMove(segments, 1, 1, {110, 5});
  ASSERT_EQ(updates.size(), 2u);
  EXPECT_EQ(updates[0].id, 1u);
  EXPECT_EQ(updates[0].points[1], (Point2D{110, 5}));
  EXPECT_EQ(updates[1].id, 2u);
  EXPECT_EQ(updates[1].points, (Points{{110, 5}, {200, 0}, {200, 100}, {100, 100}}));
  EXPECT_EQ(SharedVertexMove(segments, 1, 0, {1, 1}).size(), 1u);
  EXPECT_TRUE(SharedVertexMove(segments, 9, 0, {1, 1}).empty());
  EXPECT_TRUE(SharedVertexMove(segments, 1, 4, {1, 1}).empty());
}
