#include <gtest/gtest.h>
#include <segcore/geometry.h>
#include <segcore/mask_polygons.h>
#include <segcore/rasterize.h>
#include <segcore/rings.h>

#include <limits>
#include <random>
#include <string>
#include <vector>

using segcore::Outline;
using segcore::PixelSpan;
using segcore::Point2D;
using segcore::RasterizeOutline;

namespace
{

// Inverts the covered pixels, so that outlines and holes drawn one by one follow the even-odd rule.
void Toggle(const Outline& outline, int width, int height, std::vector<uint8_t>* mask)
{
  for (const PixelSpan& span : RasterizeOutline(outline, width, height))
  {
    for (int x = span.begin_x; x < span.end_x; ++x)
    {
      (*mask)[static_cast<size_t>(span.y) * width + x] ^= 1;
    }
  }
}

std::vector<std::string> Rows(const Outline& outline, int width, int height)
{
  std::vector<uint8_t> mask(static_cast<size_t>(width) * height, 0);
  Toggle(outline, width, height, &mask);
  std::vector<std::string> rows;
  for (int y = 0; y < height; ++y)
  {
    std::string row;
    for (int x = 0; x < width; ++x)
    {
      row += mask[static_cast<size_t>(y) * width + x] != 0 ? '#' : '.';
    }
    rows.push_back(row);
  }
  return rows;
}

Outline Square(double x0, double y0, double x1, double y1)
{
  return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}

using Mask = std::vector<std::string>;

}  // namespace

TEST(RasterizeTest, PixelEdgesGiveExactPixels)
{
  EXPECT_EQ(RasterizeOutline(Square(1, 1, 3, 2), 4, 3), (std::vector<PixelSpan>{{1, 1, 3}}));
  EXPECT_EQ(Rows(Square(0, 0, 4, 3), 4, 3), (Mask{"####", "####", "####"}));
}

TEST(RasterizeTest, PixelBelongsWhenItsCentreIsInside)
{
  EXPECT_EQ(Rows(Square(0.4, 0.4, 2.6, 1.6), 4, 3), (Mask{"###.", "###.", "...."}));
  EXPECT_EQ(Rows(Square(0.6, 0.6, 2.4, 1.4), 4, 3), (Mask{"....", "....", "...."}));
  EXPECT_EQ(Rows({{0, 0}, {4, 0}, {0, 4}}, 4, 4), (Mask{"###.", "##..", "#...", "...."}));
}

// Centres on the left and top edge belong to the polygon, those on the right and bottom edge to
// its neighbour.
TEST(RasterizeTest, CentreOnCommonEdgeBelongsToOnePolygon)
{
  EXPECT_EQ(Rows(Square(0.5, 0.5, 2.5, 1.5), 4, 3), (Mask{"##..", "....", "...."}));
  EXPECT_EQ(Rows(Square(2.5, 0.5, 3.5, 1.5), 4, 3), (Mask{"..#.", "....", "...."}));
  EXPECT_EQ(Rows(Square(0.5, 1.5, 2.5, 2.5), 4, 3), (Mask{"....", "##..", "...."}));
}

TEST(RasterizeTest, NeighboursNeitherOverlapNorLeaveGaps)
{
  std::mt19937 random(7);
  std::uniform_real_distribution<double> position(0.0, 40.0);
  for (int i = 0; i < 200; ++i)
  {
    // A fan around one point covers the image exactly once
    const Point2D centre{position(random), position(random)};
    const std::vector<Point2D> corners{{0, 0}, {40, 0}, {40, 40}, {0, 40}};
    std::vector<int> hits(40 * 40, 0);
    for (size_t k = 0; k < corners.size(); ++k)
    {
      for (const PixelSpan& span :
           RasterizeOutline({centre, corners[k], corners[(k + 1) % 4]}, 40, 40))
      {
        for (int x = span.begin_x; x < span.end_x; ++x)
        {
          ++hits[static_cast<size_t>(span.y) * 40 + x];
        }
      }
    }
    EXPECT_EQ(hits, std::vector<int>(40 * 40, 1));
  }
}

TEST(RasterizeTest, HolesAndPartsAreRespected)
{
  const Outline with_hole = segcore::JoinRings({Square(0, 0, 5, 5), Square(1, 1, 4, 4)});
  EXPECT_EQ(Rows(with_hole, 6, 5), (Mask{"#####.", "#...#.", "#...#.", "#...#.", "#####."}));
  const Outline parts = segcore::JoinRings({Square(0, 0, 1, 2), Square(4, 3, 6, 5)});
  EXPECT_EQ(Rows(parts, 6, 5), (Mask{"#.....", "#.....", "......", "....##", "....##"}));
}

TEST(RasterizeTest, SelfIntersectionFollowsEvenOddRule)
{
  // Two overlapping squares in one outline: the common part is outside
  const Outline outline{{0, 0}, {3, 0}, {3, 3}, {1, 3}, {1, 1}, {4, 1}, {4, 2}, {0, 2}};
  for (int y = 0; y < 3; ++y)
  {
    for (int x = 0; x < 4; ++x)
    {
      EXPECT_EQ(Rows(outline, 4, 3)[static_cast<size_t>(y)][static_cast<size_t>(x)] == '#',
                segcore::PointInPolygon(outline, {x + 0.5, y + 0.5}));
    }
  }
}

TEST(RasterizeTest, OutlineBeyondTheImageIsClipped)
{
  EXPECT_EQ(Rows(Square(-5, -5, 2, 1), 4, 3), (Mask{"##..", "....", "...."}));
  EXPECT_EQ(Rows(Square(2, 1, 1e9, 1e9), 4, 3), (Mask{"....", "..##", "..##"}));
  // Clipped, not clamped vertex by vertex: the slanted edge keeps its direction
  EXPECT_EQ(Rows({{-4, 0}, {4, 0}, {-4, 8}}, 4, 4), (Mask{"###.", "##..", "#...", "...."}));
  EXPECT_TRUE(RasterizeOutline(Square(10, 0, 20, 3), 4, 3).empty());
  EXPECT_TRUE(RasterizeOutline(Square(0, -9, 4, -1), 4, 3).empty());
}

TEST(RasterizeTest, DegenerateInputCoversNothing)
{
  EXPECT_TRUE(RasterizeOutline({}, 4, 4).empty());
  EXPECT_TRUE(RasterizeOutline({{0, 0}, {4, 4}}, 4, 4).empty());
  EXPECT_TRUE(RasterizeOutline({{0, 0}, {2, 2}, {4, 4}}, 4, 4).empty());
  EXPECT_TRUE(RasterizeOutline({{0, 1.5}, {2, 1.5}, {4, 1.5}}, 4, 4).empty());
  EXPECT_TRUE(RasterizeOutline(Square(0, 0, 4, 4), 0, 4).empty());
  EXPECT_TRUE(RasterizeOutline(Square(0, 0, 4, 4), 4, -1).empty());
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double infinity = std::numeric_limits<double>::infinity();
  EXPECT_TRUE(RasterizeOutline({{0, 0}, {nan, 0}, {4, 4}}, 4, 4).empty());
  EXPECT_TRUE(RasterizeOutline({{0, 0}, {infinity, 0}, {4, 4}}, 4, 4).empty());
  EXPECT_TRUE(RasterizeOutline({{0, 0}, {1e300, 0}, {4, 1e300}}, 4, 4).empty());
}

TEST(RasterizeTest, MatchesPointInPolygon)
{
  std::mt19937 random(42);
  std::uniform_real_distribution<double> position(-10.0, 40.0);
  for (int i = 0; i < 200; ++i)
  {
    Outline outline;
    for (int k = 0; k < 3 + i % 12; ++k)
    {
      outline.push_back({position(random), position(random)});
    }
    const std::vector<PixelSpan> spans = RasterizeOutline(outline, 30, 25);
    std::vector<uint8_t> mask(30 * 25, 0);
    Toggle(outline, 30, 25, &mask);
    int64_t inside = 0;
    for (int y = 0; y < 25; ++y)
    {
      for (int x = 0; x < 30; ++x)
      {
        const bool expected = segcore::PointInPolygon(outline, {x + 0.5, y + 0.5});
        inside += expected ? 1 : 0;
        ASSERT_EQ(mask[static_cast<size_t>(y) * 30 + x] != 0, expected)
            << i << " " << x << "," << y;
      }
    }
    EXPECT_EQ(segcore::PixelCount(spans), inside);
  }
}

TEST(RasterizeTest, TracedMaskGivesTheSamePixels)
{
  std::mt19937 random(3);
  for (int i = 0; i < 100; ++i)
  {
    const int width = 1 + i % 17;
    const int height = 1 + i % 11;
    std::vector<uint8_t> mask(static_cast<size_t>(width) * height);
    for (uint8_t& pixel : mask)
    {
      pixel = random() % 3 != 0 ? 1 : 0;
    }
    const segcore::MaskPolygons traced = segcore::TraceMask(mask, width, height);
    std::vector<uint8_t> drawn(mask.size(), 0);
    for (const auto* outlines : {&traced.outer, &traced.holes})
    {
      for (const Outline& outline : *outlines)
      {
        Toggle(outline, width, height, &drawn);
      }
    }
    EXPECT_EQ(drawn, mask);
  }
}
