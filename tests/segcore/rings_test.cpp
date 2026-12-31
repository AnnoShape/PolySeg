#include <gtest/gtest.h>
#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <algorithm>
#include <random>

using namespace segcore;

namespace
{

Outline Square(double x, double y, double side)
{
  return {{x, y}, {x + side, y}, {x + side, y + side}, {x, y + side}};
}

double Area(const Outline& outline)
{
  return PolygonDoubleArea(outline) / 2.0;
}

// The rings as sorted lists of positions, so that start and direction do not matter.
std::vector<std::vector<std::pair<double, double>>> Shapes(const std::vector<Outline>& rings)
{
  std::vector<std::vector<std::pair<double, double>>> shapes;
  for (const Outline& ring : rings)
  {
    auto& shape = shapes.emplace_back();
    for (const Point2D& p : ring)
      shape.emplace_back(p.x, p.y);
    std::sort(shape.begin(), shape.end());
  }
  std::sort(shapes.begin(), shapes.end());
  return shapes;
}

}  // namespace

TEST(RingsTest, OrdinaryOutlinesAreOneRing)
{
  const Outline square = Square(0, 0, 10);
  EXPECT_EQ(SplitRings(square), std::vector<Outline>{square});
  EXPECT_EQ(JoinRings({square}), square);
  EXPECT_EQ(SplitParts(square), std::vector<Outline>{square});
  EXPECT_TRUE(JoinRings({}).empty());
  EXPECT_EQ(RingIndices({}).size(), 1u);

  // A figure of eight through one vertex, and an edge drawn back and forth, have no bridge
  const Outline eight = {{0, 0}, {5, 5}, {0, 10}, {10, 10}, {5, 5}, {10, 0}};
  EXPECT_EQ(SplitRings(eight), std::vector<Outline>{eight});
  const Outline spike = {{0, 0},  {10, 0}, {15, 0}, {20, 0},  {25, 1},
                         {20, 0}, {15, 0}, {10, 0}, {10, 10}, {0, 10}};
  EXPECT_EQ(SplitRings(spike).size(), 1u);
}

TEST(RingsTest, HoleIsSubtracted)
{
  const Outline outer = Square(0, 0, 10);
  const Outline hole = Square(3, 3, 4);
  const auto joined = JoinOutlines(outer, hole);
  ASSERT_TRUE(joined.has_value());
  EXPECT_EQ(joined->size(), 10u);  // both bridge ends twice
  EXPECT_DOUBLE_EQ(Area(*joined), 84.0);
  EXPECT_TRUE(PointInPolygon(*joined, {1, 5}));
  EXPECT_FALSE(PointInPolygon(*joined, {5, 5}));
  EXPECT_EQ(Shapes(SplitRings(*joined)), Shapes({outer, hole}));
  EXPECT_EQ(SplitParts(*joined).size(), 1u);

  // The order of the two does not matter
  const auto reversed = JoinOutlines(hole, outer);
  ASSERT_TRUE(reversed.has_value());
  EXPECT_DOUBLE_EQ(Area(*reversed), 84.0);
}

TEST(RingsTest, PartsAreAdded)
{
  const auto joined = JoinOutlines(Square(0, 0, 10), Square(20, 0, 5));
  ASSERT_TRUE(joined.has_value());
  EXPECT_DOUBLE_EQ(Area(*joined), 125.0);
  EXPECT_FALSE(PointInPolygon(*joined, {15, 2}));
  EXPECT_EQ(SplitParts(*joined).size(), 2u);

  // A part inside a hole
  const auto ring = JoinOutlines(Square(0, 0, 30), Square(5, 5, 20));
  const auto target = JoinOutlines(*ring, Square(10, 10, 10));
  ASSERT_TRUE(target.has_value());
  EXPECT_DOUBLE_EQ(Area(*target), 900.0 - 400.0 + 100.0);
  const std::vector<Outline> parts = SplitParts(*target);
  ASSERT_EQ(parts.size(), 2u);
  EXPECT_DOUBLE_EQ(Area(parts[0]) + Area(parts[1]), 600.0);

  // Neighbours with a common edge
  const auto touching = JoinOutlines(Square(0, 0, 10), Square(10, 0, 10));
  ASSERT_TRUE(touching.has_value());
  EXPECT_DOUBLE_EQ(Area(*touching), 200.0);
  EXPECT_EQ(SplitRings(*touching).size(), 2u);
}

TEST(RingsTest, CrossingAndEqualOutlinesAreRefused)
{
  EXPECT_FALSE(JoinOutlines(Square(0, 0, 10), Square(5, 5, 10)).has_value());
  EXPECT_FALSE(JoinOutlines(Square(0, 0, 10), Square(0, 0, 10)).has_value());
}

TEST(RingsTest, ManyRingsComeBackUnchanged)
{
  std::mt19937 random(7);
  std::uniform_real_distribution<double> offset(0.0, 3.0);
  std::vector<Outline> rings{Square(0, 0, 100)};
  double area = 10000.0;
  for (int y = 0; y < 9; ++y)
  {
    for (int x = 0; x < 9; ++x)
    {
      const double side = 2.0 + offset(random);
      rings.push_back(Square(5 + 10 * x + offset(random), 5 + 10 * y + offset(random), side));
      area -= side * side;
    }
  }
  rings.push_back(Square(200, 0, 10));
  area += 100.0;
  const Outline joined = JoinRings(rings);
  EXPECT_NEAR(Area(joined), area, 1e-6);
  EXPECT_EQ(Shapes(SplitRings(joined)), Shapes(rings));
  EXPECT_EQ(SplitParts(joined).size(), 2u);
}

TEST(RingsTest, VertexEditsKeepTheRings)
{
  const Outline joined = *JoinOutlines(Square(0, 0, 10), Square(3, 3, 4));
  for (int i = 0; i < static_cast<int>(joined.size()); ++i)
  {
    const Outline moved = WithMovedVertex(joined, i, {joined[i].x + 0.25, joined[i].y - 0.25});
    EXPECT_EQ(SplitRings(moved).size(), 2u) << i;
    const auto rings = SplitRings(WithoutVertex(joined, i));
    ASSERT_EQ(rings.size(), 2u) << i;
    EXPECT_EQ(rings[0].size() + rings[1].size(), 7u) << i;
  }
  // A ring that gets too small goes away; the last one stays
  Outline outline = joined;
  for (int i = 0; i < 2; ++i)
  {
    const auto at = std::find_if(outline.begin(), outline.end(),
                                 [](const Point2D& p) { return p.x >= 3 && p.x <= 7; });
    ASSERT_NE(at, outline.end());
    outline = WithoutVertex(outline, static_cast<int>(at - outline.begin()));
  }
  EXPECT_EQ(outline, Square(0, 0, 10));
  outline = WithoutVertex(WithoutVertex(outline, 0), 0);
  EXPECT_EQ(outline.size(), 3u);
  EXPECT_EQ(WithoutVertex(outline, 9), outline);
}

TEST(RingsTest, NewVerticesDoNotGoIntoABridge)
{
  Segment seg;
  seg.points = *JoinOutlines(Square(0, 0, 10), Square(3, 3, 4));
  // The bridge runs from (0, 0) to (3, 3); the nearest real edge is a side of the hole
  const Point2D pos{2.5, 2.6};
  const int index = InsertionIndex(seg, pos);
  seg.points.insert(seg.points.begin() + index, pos);
  const auto rings = SplitRings(seg.points);
  ASSERT_EQ(rings.size(), 2u);
  EXPECT_EQ(rings[0].size() + rings[1].size(), 9u);
}
