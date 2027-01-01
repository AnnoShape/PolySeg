#include <gtest/gtest.h>
#include <segcore/geometry.h>

#include <cmath>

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

TEST(HitTestSegmentTest, OverlapPicksLastSegmentDrawnOnTop)
{
  Segment bottom;
  bottom.id = 1;
  bottom.points = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};
  Segment top;
  top.id = 2;
  top.points = {{50, 50}, {150, 50}, {150, 150}, {50, 150}};
  const std::vector<Segment> segs = {bottom, top};
  EXPECT_EQ(HitTestSegment(segs, {75, 75}), 2u);   // inside both
  EXPECT_EQ(HitTestSegment(segs, {25, 25}), 1u);   // bottom only
  EXPECT_EQ(HitTestSegment(segs, {125, 125}), 2u);  // top only
  EXPECT_EQ(HitTestSegment({top, bottom}, {75, 75}), 1u);
}

TEST(InsertionIndexTest, ReturnsValidIndex)
{
  Segment s = MakeSquare(1);
  int idx = InsertionIndex(s, {50, 0});
  EXPECT_GE(idx, 0);
  EXPECT_LE(idx, static_cast<int>(s.points.size()));
}

TEST(FindDetourEndsTest, CoarseOutlineKeepsTheEdge)
{
  const std::vector<Point2D> square{{0, 0}, {100, 0}, {100, 100}, {0, 100}};
  const DetourEnds top = FindDetourEnds(square, 1, {50, -10});
  EXPECT_EQ(top.from, 0);
  EXPECT_EQ(top.to, 1);
  // The edge from the last vertex back to the first
  const DetourEnds left = FindDetourEnds(square, 4, {-10, 50});
  EXPECT_EQ(left.from, 3);
  EXPECT_EQ(left.to, 0);
}

TEST(FindDetourEndsTest, DenseOutlineIsOpenedByTheDistanceOfThePoint)
{
  std::vector<Point2D> outline;
  for (int x = 0; x <= 100; x += 2)
  {
    outline.push_back({static_cast<double>(x), 0});
  }
  outline.push_back({100, 100});
  outline.push_back({0, 100});
  const DetourEnds ends = FindDetourEnds(outline, 26, {51, -10});
  EXPECT_EQ(outline[static_cast<size_t>(ends.from)].x, 42);
  EXPECT_EQ(outline[static_cast<size_t>(ends.to)].x, 60);
}

TEST(FindDetourEndsTest, FarPointNeverTakesTheWholeOutline)
{
  std::vector<Point2D> outline;
  for (int i = 0; i < 40; ++i)
  {
    const double angle = i * 3.14159265358979 / 20.0;
    outline.push_back({10 * std::cos(angle), 10 * std::sin(angle)});
  }
  const DetourEnds ends = FindDetourEnds(outline, 1, {500, 40});
  const int replaced = (ends.to - ends.from + 40) % 40;
  EXPECT_GT(replaced, 10);
  EXPECT_LE(replaced, 21);
}

TEST(FindDetourEndsTest, DegenerateOutlines)
{
  EXPECT_EQ(FindDetourEnds({}, 0, {1, 1}).to, 0);
  const DetourEnds same = FindDetourEnds({{5, 5}, {5, 5}, {5, 5}}, 1, {9, 9});
  EXPECT_NE(same.from, same.to);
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

// ---------------------------------------------------------------------------
// Continuous (double) coordinates
// ---------------------------------------------------------------------------

TEST(PointInPolygonTest, SubPixelBoundaryOfUnitPixel)
{
  // Pixel (3, 4) as a polygon in the pixel-edge convention: [3, 4] x [4, 5]
  const std::vector<Point2D> pixel = {{3, 4}, {4, 4}, {4, 5}, {3, 5}};
  EXPECT_TRUE(PointInPolygon(pixel, {3.5, 4.5}));
  EXPECT_TRUE(PointInPolygon(pixel, {3.01, 4.99}));
  EXPECT_FALSE(PointInPolygon(pixel, {4.01, 4.5}));
  EXPECT_FALSE(PointInPolygon(pixel, {3.5, 5.01}));
}

TEST(PointInPolygonTest, ThinSubPixelTriangle)
{
  // A triangle narrower than one pixel: integer coordinates could not represent it
  const std::vector<Point2D> tri = {{10.0, 10.0}, {10.4, 10.0}, {10.2, 20.0}};
  EXPECT_TRUE(PointInPolygon(tri, {10.2, 12.0}));
  EXPECT_FALSE(PointInPolygon(tri, {10.45, 12.0}));
}

TEST(HitTestPointTest, FractionalTolerance)
{
  // Tolerance of 8 screen pixels at zoom 4 is 2 image pixels
  std::vector<Segment> segs = {MakeSquare(1)};
  EXPECT_EQ(HitTestPoint(segs, {101.9, 100.0}, 8.0 / 4.0).point_index, 2);
  EXPECT_EQ(HitTestPoint(segs, {102.1, 100.0}, 8.0 / 4.0).point_index, -1);
  EXPECT_EQ(HitTestPoint(segs, {100.3, 100.3}, 0.5).point_index, 2);
  EXPECT_EQ(HitTestPoint(segs, {100.4, 100.4}, 0.5).point_index, -1);
}

TEST(InsertionIndexTest, UsesExactProjectionForSubPixelEdges)
{
  // Two nearly parallel edges 0.4 px apart: the projection onto each edge must not be truncated
  // to integers, otherwise both distances collapse and the wrong edge wins.
  Segment s;
  s.id = 1;
  s.points = {{0.0, 0.0}, {10.0, 0.0}, {10.0, 0.4}, {0.0, 0.4}};
  EXPECT_EQ(InsertionIndex(s, {5.3, 0.35}), 3);  // closer to edge 2 -> 3 (y = 0.4)
  EXPECT_EQ(InsertionIndex(s, {5.3, 0.05}), 1);  // closer to edge 0 -> 1 (y = 0)
}

TEST(PolygonBoundingBoxTest, SubPixelVertices)
{
  BoundingBox box = PolygonBoundingBox({{10.25, 20.5}, {30.75, 20.5}, {10.25, 50.0}});
  EXPECT_DOUBLE_EQ(box.x, 10.25);
  EXPECT_DOUBLE_EQ(box.y, 20.5);
  EXPECT_DOUBLE_EQ(box.width, 20.5);
  EXPECT_DOUBLE_EQ(box.height, 29.5);
}

TEST(PolygonDoubleAreaTest, SubPixelVerticesAreNotTruncated)
{
  // Legs 20 and 30.05: area 300.5, an integer shoelace would give 300.
  EXPECT_NEAR(PolygonDoubleArea({{0, 0}, {20, 0}, {0, 30.05}}), 601.0, 1e-9);
}

TEST(HitTestSegmentTest, SubPixelPositions)
{
  std::vector<Segment> segs = {MakeSquare(1)};
  EXPECT_EQ(HitTestSegment(segs, {99.75, 0.25}), 1u);
  EXPECT_EQ(HitTestSegment(segs, {100.25, 50.0}), kInvalidSegmentId);
}

TEST(TranslationTest, StopsAtTheImageBorder)
{
  const std::vector<Point2D> square = {{10, 20}, {30, 20}, {30, 40}, {10, 40}};
  EXPECT_EQ(ClampTranslation(square, {5, -5}, 100, 50), (Point2D{5, -5}));
  EXPECT_EQ(ClampTranslation(square, {-25, 25}, 100, 50), (Point2D{-10, 10}));
  EXPECT_EQ(ClampTranslation(square, {500, -500}, 100, 50), (Point2D{70, -20}));
}

TEST(TranslationTest, VerticesOutsideTheImageDoNotGoFurtherOut)
{
  const std::vector<Point2D> outside = {{-5, 0}, {10, 0}, {10, 10}};
  EXPECT_EQ(ClampTranslation(outside, {-3, 0}, 100, 50), (Point2D{0, 0}));
  EXPECT_EQ(ClampTranslation(outside, {3, 0}, 100, 50), (Point2D{3, 0}));
}

TEST(TranslationTest, MovesEveryPoint)
{
  EXPECT_EQ(Translated({{1, 2}, {3.5, 4}}, {0.5, -1}), (std::vector<Point2D>{{1.5, 1}, {4, 3}}));
  EXPECT_TRUE(Translated({}, {1, 1}).empty());
}
