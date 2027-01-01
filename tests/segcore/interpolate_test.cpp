#include <gtest/gtest.h>
#include <segcore/geometry.h>
#include <segcore/interpolate.h>

#include <algorithm>
#include <cmath>
#include <vector>

using segcore::MatchSegments;
using segcore::Outline;
using segcore::OutlineMorph;
using segcore::Point2D;
using segcore::Segment;

namespace
{

Outline Square(double x, double y, double size)
{
  return {{x, y}, {x + size, y}, {x + size, y + size}, {x, y + size}};
}

Outline Circle(Point2D center, double radius, int points, double phase = 0.0)
{
  Outline ring;
  for (int i = 0; i < points; ++i)
  {
    const double angle = phase + 2.0 * 3.14159265358979323846 * i / points;
    ring.push_back({center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)});
  }
  return ring;
}

double Area(const Outline& outline)
{
  return segcore::PolygonDoubleArea(outline) / 2.0;
}

Segment MakeSegment(int class_id, Outline points)
{
  Segment segment;
  segment.class_id = class_id;
  segment.points = std::move(points);
  return segment;
}

void ExpectNear(const Outline& actual, const Outline& expected)
{
  ASSERT_EQ(actual.size(), expected.size());
  for (size_t i = 0; i < actual.size(); ++i)
  {
    EXPECT_NEAR(actual[i].x, expected[i].x, 1e-9) << i;
    EXPECT_NEAR(actual[i].y, expected[i].y, 1e-9) << i;
  }
}

}  // namespace

TEST(InterpolateTest, MovedCopyKeepsItsVertices)
{
  const auto morph = OutlineMorph::Create(Square(0, 0, 10), Square(20, 8, 10));
  ASSERT_TRUE(morph.has_value());
  ExpectNear(*morph->At(0.0), Square(0, 0, 10));
  ExpectNear(*morph->At(0.25), Square(5, 2, 10));
  ExpectNear(*morph->At(1.0), Square(20, 8, 10));
}

TEST(InterpolateTest, EditedCopyMovesOnlyTheEditedVertex)
{
  Outline edited = Square(0, 0, 10);
  edited[2] = {14, 12};
  Outline expected = Square(0, 0, 10);
  expected[2] = {12, 11};
  ExpectNear(*OutlineMorph::Create(Square(0, 0, 10), edited)->At(0.5), expected);
}

TEST(InterpolateTest, StartVertexAndDirectionDoNotMatter)
{
  Outline other = Square(4, 0, 10);
  std::rotate(other.begin(), other.begin() + 3, other.end());
  std::reverse(other.begin(), other.end());
  ExpectNear(*OutlineMorph::Create(Square(0, 0, 10), other)->At(0.5), Square(2, 0, 10));
}

TEST(InterpolateTest, IndependentlyDrawnOutlinesGiveTheShapeInBetween)
{
  const Outline from = Circle({50, 50}, 20, 24);
  const Outline to = Circle({90, 50}, 30, 41, 1.0);
  const auto morph = OutlineMorph::Create(from, to);
  ASSERT_TRUE(morph.has_value());
  const Outline half = *morph->At(0.5);
  for (const Point2D p : half)
  {
    EXPECT_NEAR(std::hypot(p.x - 70, p.y - 50), 25.0, 0.5);
  }
  EXPECT_NEAR(Area(*morph->At(0.0)), Area(from), 1e-6);
  EXPECT_NEAR(Area(*morph->At(1.0)), Area(to), 1e-6);
  EXPECT_LE(half.size(), from.size() + to.size());
}

TEST(InterpolateTest, SameVertexCountButOtherShapeUsesTheWholeOutline)
{
  // Four vertices each, but close together on one side of the second outline
  const Outline thin = {{0, 0}, {1, 0}, {2, 0}, {1, 40}};
  const auto morph = OutlineMorph::Create(Square(0, 0, 40), thin);
  ASSERT_TRUE(morph.has_value());
  EXPECT_NEAR(Area(*morph->At(0.0)), 1600.0, 1e-6);
  EXPECT_NEAR(Area(*morph->At(1.0)), 40.0, 1e-6);
  const double half = Area(*morph->At(0.5));
  EXPECT_GT(half, 40.0);
  EXPECT_LT(half, 1600.0);
}

TEST(InterpolateTest, HolesMoveWithTheObject)
{
  const Outline from = segcore::JoinRings({Square(0, 0, 30), Square(10, 10, 10)});
  const Outline to = segcore::JoinRings({Square(20, 0, 30), Square(34, 10, 10)});
  const auto morph = OutlineMorph::Create(from, to);
  ASSERT_TRUE(morph.has_value());
  const auto half = morph->At(0.5);
  ASSERT_TRUE(half.has_value());
  EXPECT_EQ(segcore::SplitRings(*half).size(), 2u);
  EXPECT_NEAR(Area(*half), 800.0, 1e-6);
  EXPECT_FALSE(segcore::PointInPolygon(*half, {27, 15}));
  EXPECT_TRUE(segcore::PointInPolygon(*half, {12, 15}));
}

TEST(InterpolateTest, UnrelatedOutlinesAreRefused)
{
  const Outline with_hole = segcore::JoinRings({Square(0, 0, 30), Square(10, 10, 10)});
  EXPECT_FALSE(OutlineMorph::Create(Square(0, 0, 30), with_hole).has_value());
  EXPECT_FALSE(OutlineMorph::Create({}, Square(0, 0, 30)).has_value());
  EXPECT_FALSE(OutlineMorph::Create({{0, 0}, {5, 5}}, Square(0, 0, 30)).has_value());
  EXPECT_FALSE(OutlineMorph::Create({{0, 0}, {5, 5}, {10, 10}}, Square(0, 0, 30)).has_value());
}

TEST(InterpolateTest, MatchingNeedsTheSameClassAndTakesTheNearest)
{
  const std::vector<Segment> a = {MakeSegment(0, Square(0, 0, 10)),
                                  MakeSegment(0, Square(100, 0, 10)),
                                  MakeSegment(1, Square(50, 50, 10))};
  const std::vector<Segment> b = {MakeSegment(0, Square(104, 0, 10)),
                                  MakeSegment(0, Square(4, 0, 10)),
                                  MakeSegment(2, Square(50, 50, 10))};
  const std::vector<std::pair<int, int>> expected = {{0, 1}, {1, 0}};
  EXPECT_EQ(MatchSegments(a, b), expected);
  EXPECT_TRUE(MatchSegments(a, {}).empty());
}

TEST(InterpolateTest, MatchingTellsNestedObjectsApartBySize)
{
  const std::vector<Segment> a = {MakeSegment(0, Square(0, 0, 40)),
                                  MakeSegment(0, Square(15, 15, 10))};
  const std::vector<Segment> b = {MakeSegment(0, Square(16, 15, 10)),
                                  MakeSegment(0, Square(1, 0, 40))};
  const std::vector<std::pair<int, int>> expected = {{0, 1}, {1, 0}};
  EXPECT_EQ(MatchSegments(a, b), expected);
}
