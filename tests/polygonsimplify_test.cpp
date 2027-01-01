#include "polygonsimplify.h"

#include <gtest/gtest.h>
#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{

using polygonsimplify::SharedPoints;
using polygonsimplify::Simplify;
using segcore::Point2D;
using Ring = std::vector<Point2D>;

Ring Circle(Point2D center, double radius, int points)
{
  Ring ring;
  for (int i = 0; i < points; ++i)
  {
    const double angle = 2.0 * 3.14159265358979 * i / points;
    ring.push_back({center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)});
  }
  return ring;
}

double DistanceToEdge(Point2D p, Point2D a, Point2D b)
{
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double squared = dx * dx + dy * dy;
  const double part =
      squared > 0.0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / squared, 0.0, 1.0) : 0.0;
  return std::hypot(p.x - a.x - part * dx, p.y - a.y - part * dy);
}

double LargestDistance(const Ring& points, const Ring& outline)
{
  double largest = 0.0;
  for (const Point2D p : points)
  {
    double nearest = std::numeric_limits<double>::max();
    for (size_t i = 0; i < outline.size(); ++i)
      nearest = std::min(nearest, DistanceToEdge(p, outline[i], outline[(i + 1) % outline.size()]));
    largest = std::max(largest, nearest);
  }
  return largest;
}

bool Has(const Ring& ring, Point2D p)
{
  return std::find(ring.begin(), ring.end(), p) != ring.end();
}

TEST(PolygonSimplifyTest, FewerPointsWithinTheTolerance)
{
  const Ring circle = Circle({50, 50}, 40, 200);
  size_t previous = circle.size();
  for (const double tolerance : {0.5, 1.5, 4.0})
  {
    const Ring simple = Simplify(circle, tolerance, {});
    EXPECT_LT(simple.size(), previous);
    EXPECT_LE(LargestDistance(circle, simple), tolerance + 1e-3);
    previous = simple.size();
  }
  EXPECT_EQ(Simplify(circle, 0.0, {}), circle);
}

TEST(PolygonSimplifyTest, SmallAndThinOutlinesStay)
{
  const Ring triangle{{0, 0}, {2, 0}, {0, 2}};
  EXPECT_EQ(Simplify(triangle, 5.0, {}), triangle);
  const Ring thin{{0, 0}, {50, 0}, {100, 0}, {100, 1}, {50, 1}, {0, 1}};
  EXPECT_GE(Simplify(thin, 5.0, {}).size(), 3u);
}

TEST(PolygonSimplifyTest, FixedPointsStay)
{
  const Ring circle = Circle({50, 50}, 40, 200);
  const Ring one{circle[37]};
  EXPECT_TRUE(Has(Simplify(circle, 3.0, one), one[0]));
  const Ring several(circle.begin() + 20, circle.begin() + 40);
  const Ring simple = Simplify(circle, 3.0, several);
  for (const Point2D p : several)
    EXPECT_TRUE(Has(simple, p));
  EXPECT_LT(simple.size(), 60u);
  EXPECT_LE(LargestDistance(circle, simple), 3.001);
}

TEST(PolygonSimplifyTest, HoleStaysAHole)
{
  const Ring ring = segcore::JoinRings({Circle({50, 50}, 40, 120), Circle({50, 50}, 15, 60)});
  const Ring simple = Simplify(ring, 1.0, {});
  EXPECT_LT(simple.size(), 60u);
  EXPECT_EQ(segcore::SplitRings(simple).size(), 2u);
  EXPECT_FALSE(segcore::PointInPolygon(simple, {50, 50}));
}

TEST(PolygonSimplifyTest, CrossingRingsKeepTheOutline)
{
  // The wall between the circles is thinner than the tolerance
  const Ring ring = segcore::JoinRings({Circle({50, 50}, 40, 120), Circle({50, 50}, 39.5, 110)});
  const Ring simple = Simplify(ring, 4.0, {});
  const std::vector<Ring> rings = segcore::SplitRings(simple);
  ASSERT_EQ(rings.size(), 2u);
  EXPECT_FALSE(segcore::OutlinesCross(rings[0], rings[1]));
}

TEST(PolygonSimplifyTest, SharedPointsAreThoseOfOtherSegments)
{
  segcore::Segment a;
  a.id = 1;
  a.points = {{0, 0}, {10, 0}, {10, 10}};
  segcore::Segment b;
  b.id = 2;
  b.points = {{10, 0}, {20, 0}, {10, 10}};
  EXPECT_EQ(SharedPoints(a, {a, b}), (Ring{{10, 0}, {10, 10}}));
  EXPECT_TRUE(SharedPoints(a, {a}).empty());
}

}  // namespace
