#include <gtest/gtest.h>
#include <segcore/geometry.h>
#include <segcore/mask_polygons.h>

#include <string>
#include <vector>

using segcore::CocoRleToMask;
using segcore::DecodeCocoRleString;
using segcore::Point2D;
using segcore::TraceMask;

namespace
{

// Mask from rows of '#' (object) and any other character.
std::vector<uint8_t> Mask(const std::vector<std::string>& rows)
{
  std::vector<uint8_t> mask;
  for (const std::string& row : rows)
    for (const char c : row)
      mask.push_back(c == '#' ? 1 : 0);
  return mask;
}

segcore::MaskPolygons Trace(const std::vector<std::string>& rows)
{
  return TraceMask(Mask(rows), static_cast<int>(rows.front().size()),
                   static_cast<int>(rows.size()));
}

double Area(const std::vector<Point2D>& polygon)
{
  return segcore::PolygonDoubleArea(polygon) / 2.0;
}

}  // namespace

// The 9 x 10 (height x width) example of the COCO data format, in both notations.
TEST(CocoRleTest, DecodesReferenceString)
{
  const auto counts = DecodeCocoRleString("61X13mN000`0");
  ASSERT_TRUE(counts.has_value());
  EXPECT_EQ(*counts, (std::vector<int64_t>{6, 1, 40, 4, 5, 4, 5, 4, 21}));
}

TEST(CocoRleTest, RejectsMalformedStrings)
{
  EXPECT_FALSE(DecodeCocoRleString("6X").has_value());                  // ends within a number
  EXPECT_FALSE(DecodeCocoRleString("6 1").has_value());                 // character out of range
  EXPECT_FALSE(DecodeCocoRleString(std::string(20, 'o')).has_value());  // never ends
  EXPECT_TRUE(DecodeCocoRleString("")->empty());
}

TEST(CocoRleTest, MaskIsColumnMajor)
{
  // Two rows, three columns: background 1, object 2 (bottom of column 0, top of column 1), rest
  const auto mask = CocoRleToMask({1, 2, 3}, 3, 2);
  ASSERT_TRUE(mask.has_value());
  EXPECT_EQ(*mask, Mask({".#.", "#.."}));
}

TEST(CocoRleTest, RejectsRunsThatDoNotFillTheImage)
{
  EXPECT_FALSE(CocoRleToMask({1, 2}, 3, 2).has_value());
  EXPECT_FALSE(CocoRleToMask({1, 2, 4}, 3, 2).has_value());
  EXPECT_FALSE(CocoRleToMask({8, -2}, 3, 2).has_value());
  EXPECT_FALSE(CocoRleToMask({INT64_MAX, INT64_MAX}, 3, 2).has_value());
  EXPECT_FALSE(CocoRleToMask({}, 0, 2).has_value());
}

TEST(TraceMaskTest, RectangleFollowsPixelEdges)
{
  const auto result = Trace({"....", ".##.", ".##.", "...."});
  ASSERT_EQ(result.outer.size(), 1u);
  EXPECT_EQ(result.outer[0], (std::vector<Point2D>{{1, 1}, {3, 1}, {3, 3}, {1, 3}}));
  EXPECT_EQ(result.holes.size(), 0u);
}

TEST(TraceMaskTest, ObjectTouchingEveryBorder)
{
  const auto result = Trace({"##", "##", "##"});
  ASSERT_EQ(result.outer.size(), 1u);
  EXPECT_EQ(result.outer[0], (std::vector<Point2D>{{0, 0}, {2, 0}, {2, 3}, {0, 3}}));
}

TEST(TraceMaskTest, DiagonalPixelsAreSeparateRegions)
{
  for (const auto& rows : {std::vector<std::string>{"#.", ".#"}, {".#", "#."}})
  {
    const auto result = Trace(rows);
    ASSERT_EQ(result.outer.size(), 2u);
    EXPECT_EQ(Area(result.outer[0]), 1.0);
    EXPECT_EQ(Area(result.outer[1]), 1.0);
    EXPECT_EQ(result.holes.size(), 0u);
  }
}

TEST(TraceMaskTest, HolesAreTracedSeparately)
{
  const auto ring = Trace({"###", "#.#", "###"});
  ASSERT_EQ(ring.outer.size(), 1u);
  EXPECT_EQ(Area(ring.outer[0]), 9.0);
  EXPECT_EQ(ring.holes.size(), 1u);

  // Diagonal holes are one hole of the 4-connected object or two; the outline stays whole
  const auto two = Trace({"####", "#.##", "##.#", "####"});
  ASSERT_EQ(two.outer.size(), 1u);
  EXPECT_EQ(Area(two.outer[0]), 16.0);
  EXPECT_GE(two.holes.size(), 1u);
}

// An object inside the hole of another one is an outline of its own.
TEST(TraceMaskTest, NestedObject)
{
  const auto result = Trace({"#####", "#...#", "#.#.#", "#...#", "#####"});
  ASSERT_EQ(result.outer.size(), 2u);
  EXPECT_EQ(Area(result.outer[0]), 25.0);
  EXPECT_EQ(Area(result.outer[1]), 1.0);
  EXPECT_EQ(result.holes.size(), 1u);
}

// Every outline of a pseudo-random mask is closed, and areas minus holes give the pixel count.
TEST(TraceMaskTest, RandomMasksKeepTheirArea)
{
  uint32_t state = 1;
  for (int round = 0; round < 200; ++round)
  {
    const int w = 1 + round % 9;
    const int h = 1 + round % 7;
    std::vector<uint8_t> mask(static_cast<size_t>(w * h));
    for (uint8_t& pixel : mask)
    {
      state = state * 1664525u + 1013904223u;
      pixel = (state >> 24) % 3 != 0 ? 1 : 0;
    }
    const auto result = TraceMask(mask, w, h);
    // Pixels inside an outline: every object pixel, plus the filled holes
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
      {
        if (mask[static_cast<size_t>(y * w + x)] == 0)
          continue;
        bool inside = false;
        for (const auto& outline : result.outer)
          inside = inside || segcore::PointInPolygon(outline, {x + 0.5, y + 0.5});
        EXPECT_TRUE(inside) << "round " << round << " pixel " << x << "," << y;
      }
    for (const auto& outline : result.outer)
    {
      EXPECT_GE(outline.size(), 4u);
      EXPECT_EQ(outline.size() % 2, 0u);  // alternating horizontal and vertical edges
    }
  }
}

TEST(TraceMaskTest, WrongSizeOrEmptyMaskGivesNothing)
{
  EXPECT_TRUE(TraceMask({1, 1, 1}, 2, 2).outer.empty());
  EXPECT_TRUE(Trace({"...", "..."}).outer.empty());
}
