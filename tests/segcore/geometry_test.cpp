#include <gtest/gtest.h>
#include <segcore/geometry.h>

using namespace segcore;

static Segment MakeSquare(SegmentId id)
{
  Segment s;
  s.id = id;
  s.points = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};
  return s;
}

TEST(PointInPolygonTest, InsideSquare)
{
  auto square = MakeSquare(1);
  EXPECT_TRUE(PointInPolygon(square.points, {50, 50}));
}

TEST(PointInPolygonTest, OutsideSquare)
{
  auto square = MakeSquare(1);
  EXPECT_FALSE(PointInPolygon(square.points, {200, 200}));
}

TEST(PointInPolygonTest, TooFewPoints)
{
  std::vector<Point2D> pts = {{0, 0}, {10, 0}};
  EXPECT_FALSE(PointInPolygon(pts, {5, 0}));
}

TEST(HitTestPointTest, HitsVertex)
{
  std::vector<Segment> segs = {MakeSquare(1)};
  PointHit hit = HitTestPoint(segs, {2, 2}, 5);
  EXPECT_EQ(hit.segment_id, 1u);
  EXPECT_EQ(hit.point_index, 0);
}

TEST(HitTestPointTest, MissesVertex)
{
  std::vector<Segment> segs = {MakeSquare(1)};
  PointHit hit = HitTestPoint(segs, {50, 50}, 5);
  EXPECT_EQ(hit.segment_id, kInvalidSegmentId);
  EXPECT_EQ(hit.point_index, -1);
}

TEST(HitTestSegmentTest, InsidePolygon)
{
  std::vector<Segment> segs = {MakeSquare(1)};
  EXPECT_EQ(HitTestSegment(segs, {50, 50}), 1u);
}

TEST(HitTestSegmentTest, OutsidePolygon)
{
  std::vector<Segment> segs = {MakeSquare(1)};
  EXPECT_EQ(HitTestSegment(segs, {200, 200}), kInvalidSegmentId);
}

TEST(InsertionIndexTest, ReturnsValidIndex)
{
  Segment s = MakeSquare(1);
  int idx = InsertionIndex(s, {50, 0});
  EXPECT_GE(idx, 0);
  EXPECT_LE(idx, static_cast<int>(s.points.size()));
}

TEST(InsertionIndexTest, TopEdgeInsertsAt1)
{
  Segment s = MakeSquare(1);
  // Point on top edge (between points[0]={0,0} and points[1]={100,0})
  int idx = InsertionIndex(s, {50, 0});
  EXPECT_EQ(idx, 1);
}

TEST(PolygonBoundingBoxTest, EmptyIsZero)
{
  BoundingBox box = PolygonBoundingBox({});
  EXPECT_EQ(box.x, 0);
  EXPECT_EQ(box.y, 0);
  EXPECT_EQ(box.width, 0);
  EXPECT_EQ(box.height, 0);
}

TEST(PolygonBoundingBoxTest, SpansMinToMax)
{
  BoundingBox box = PolygonBoundingBox({{30, 40}, {10, 90}, {50, 20}});
  EXPECT_EQ(box.x, 10);
  EXPECT_EQ(box.y, 20);
  EXPECT_EQ(box.width, 40);
  EXPECT_EQ(box.height, 70);
}

TEST(PolygonDoubleAreaTest, SquareIndependentOfOrientation)
{
  std::vector<Point2D> cw = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
  std::vector<Point2D> ccw = {{0, 0}, {0, 10}, {10, 10}, {10, 0}};
  EXPECT_EQ(PolygonDoubleArea(cw), 200);
  EXPECT_EQ(PolygonDoubleArea(ccw), 200);
}

TEST(PolygonDoubleAreaTest, OddDoubleAreaForHalfPixelTriangle)
{
  // Right triangle with legs 1 and 3: area 1.5.
  EXPECT_EQ(PolygonDoubleArea({{0, 0}, {1, 0}, {0, 3}}), 3);
}

TEST(PolygonDoubleAreaTest, DegenerateIsZero)
{
  EXPECT_EQ(PolygonDoubleArea({{0, 0}, {5, 5}}), 0);
  EXPECT_EQ(PolygonDoubleArea({{0, 0}, {5, 5}, {10, 10}}), 0);
}

TEST(PolygonDoubleAreaTest, LargeCoordinatesDoNotOverflow)
{
  const int big = 100000;
  EXPECT_EQ(PolygonDoubleArea({{0, 0}, {big, 0}, {big, big}, {0, big}}), 2LL * big * big);
}
