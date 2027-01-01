#include <edgefit/value_region.h>
#include <gtest/gtest.h>
#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <cstddef>
#include <limits>
#include <random>
#include <vector>

#include "synthetic.h"

namespace
{

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

// Rows of digits; '.' is a pixel without a value.
struct Image
{
  explicit Image(const std::vector<const char*>& rows) : height(static_cast<int>(rows.size()))
  {
    for (const char* row : rows)
    {
      for (const char* c = row; *c != '\0'; ++c)
      {
        values.push_back(*c == '.' ? kNan : static_cast<float>(*c - '0'));
      }
    }
    width = static_cast<int>(values.size()) / height;
  }
  edgefit::PixelRect All() const { return {0, 0, width, height}; }
  edgefit::ValueRegion Find(const std::vector<edgefit::Pixel>& seeds, double threshold = 5.0) const
  {
    return edgefit::FindValueRegion(values, width, height, All(), seeds, threshold);
  }

  std::vector<float> values;
  int width = 0;
  int height = 0;
};

double Area(const std::vector<segcore::Point2D>& outline)
{
  return segcore::PolygonDoubleArea(outline) / 2.0;
}

}  // namespace

TEST(OtsuThresholdTest, LiesInTheMiddleOfTheGapBetweenTwoClasses)
{
  const std::vector<float> values = synthetic::Rectangle(40, 30, 10, 10, 19, 19);
  const auto threshold = edgefit::OtsuThreshold(values, 40, 30, {0, 0, 40, 30});
  ASSERT_TRUE(threshold.has_value());
  EXPECT_NEAR(*threshold, 27.0, 0.01);
}

TEST(OtsuThresholdTest, SplitsTwoNoisyClasses)
{
  std::mt19937 random(1);
  std::normal_distribution<float> cold(20.0f, 1.0f);
  std::normal_distribution<float> warm(30.0f, 1.0f);
  std::vector<float> values;
  for (int i = 0; i < 5000; ++i)
  {
    values.push_back(cold(random));
    values.push_back(warm(random));
  }
  const auto threshold = edgefit::OtsuThreshold(values, 100, 100, {0, 0, 100, 100});
  ASSERT_TRUE(threshold.has_value());
  EXPECT_NEAR(*threshold, 25.0, 0.6);
}

TEST(OtsuThresholdTest, UsesOnlyFiniteValuesOfTheRect)
{
  Image image({"1199", "11.9", "3377"});
  image.values[0] = std::numeric_limits<float>::infinity();
  const auto top = edgefit::OtsuThreshold(image.values, 4, 3, {0, 0, 4, 2});
  ASSERT_TRUE(top.has_value());
  EXPECT_NEAR(*top, 5.0, 0.01);
  // Clipped to the image: only the last row, 3 and 7
  const auto bottom = edgefit::OtsuThreshold(image.values, 4, 3, {-5, 2, 50, 50});
  ASSERT_TRUE(bottom.has_value());
  EXPECT_NEAR(*bottom, 5.0, 0.01);
}

TEST(OtsuThresholdTest, NothingWithoutTwoDifferentValues)
{
  const Image image({"11", ".."});
  EXPECT_FALSE(edgefit::OtsuThreshold(image.values, 2, 2, image.All()).has_value());
  EXPECT_FALSE(edgefit::OtsuThreshold(image.values, 2, 2, {0, 1, 2, 2}).has_value());
  EXPECT_FALSE(edgefit::OtsuThreshold(image.values, 2, 2, {1, 1, 1, 2}).has_value());
  EXPECT_FALSE(edgefit::OtsuThreshold(image.values, 3, 3, {0, 0, 3, 3}).has_value());
}

TEST(ValueRegionTest, SeedPicksTheConnectedRegionOfItsSide)
{
  const Image image({"999111",  //
                     "999111",  //
                     "111999",  //
                     "111999"});
  const edgefit::ValueRegion warm = image.Find({{1, 1}});
  EXPECT_EQ(warm.pixels, 6);  // not the one that touches it at a corner
  EXPECT_EQ(warm.outline.size(), 4u);
  EXPECT_DOUBLE_EQ(Area(warm.outline), 6.0);
  EXPECT_TRUE(segcore::PointInPolygon(warm.outline, {1.5, 1.5}));
  const edgefit::ValueRegion cold = image.Find({{5, 0}});
  EXPECT_EQ(cold.pixels, 6);
  EXPECT_TRUE(segcore::PointInPolygon(cold.outline, {4.5, 0.5}));
  // A pixel exactly at the threshold is not above it
  EXPECT_EQ(image.Find({{1, 1}}, 9.0).pixels, 24);
}

TEST(ValueRegionTest, MoreSeedsAddRegions)
{
  const Image image({"99911119", "99911119", "99911119", "99911119"});
  const edgefit::ValueRegion both = image.Find({{0, 0}, {7, 3}, {1, 1}});
  EXPECT_EQ(both.pixels, 16);
  EXPECT_FALSE(both.parts_left_out);
  EXPECT_DOUBLE_EQ(Area(both.outline), 16.0);
  EXPECT_EQ(segcore::SplitRings(both.outline).size(), 2u);
  // The region between them makes it one rectangle
  const edgefit::ValueRegion all = image.Find({{0, 0}, {7, 3}, {4, 2}});
  EXPECT_EQ(all.outline.size(), 4u);
  EXPECT_DOUBLE_EQ(Area(all.outline), 32.0);
}

TEST(ValueRegionTest, RegionsThatTouchAtACornerAreBothKept)
{
  const Image image({"999111", "999111", "111999", "111999"});
  const edgefit::ValueRegion both = image.Find({{0, 0}, {5, 3}});
  EXPECT_EQ(both.pixels, 12);
  EXPECT_FALSE(both.parts_left_out);
  EXPECT_DOUBLE_EQ(Area(both.outline), 12.0);
}

TEST(ValueRegionTest, HolesAreFilledWithWhatLiesInThem)
{
  const Image image({"9999999",  //
                     "9111119",  //
                     "9199.19",  //
                     "9199119",  //
                     "9111119",  //
                     "9999999"});
  const edgefit::ValueRegion ring = image.Find({{0, 0}, {2, 2}});
  EXPECT_EQ(ring.pixels, 26);
  EXPECT_FALSE(ring.parts_left_out);
  EXPECT_EQ(ring.outline.size(), 4u);
  EXPECT_DOUBLE_EQ(Area(ring.outline), 42.0);
}

TEST(ValueRegionTest, WithoutSeedsTheLargestRegionAboveTheThreshold)
{
  const Image image({"9911999", "9911999", "1111999"});
  const edgefit::ValueRegion region = image.Find({});
  EXPECT_EQ(region.pixels, 9);
  EXPECT_TRUE(segcore::PointInPolygon(region.outline, {5.5, 1.5}));
  EXPECT_EQ(image.Find({}, 9.0).pixels, 0);
  EXPECT_TRUE(image.Find({}, 9.0).outline.empty());
}

TEST(ValueRegionTest, StaysInsideTheRect)
{
  const Image image({"999999", "999999", "999999"});
  const edgefit::ValueRegion region =
      edgefit::FindValueRegion(image.values, 6, 3, {2, 1, 5, 9}, {{3, 1}, {0, 0}}, 5.0);
  EXPECT_EQ(region.pixels, 6);
  const segcore::BoundingBox box = segcore::PolygonBoundingBox(region.outline);
  EXPECT_DOUBLE_EQ(box.x, 2.0);
  EXPECT_DOUBLE_EQ(box.y, 1.0);
  EXPECT_DOUBLE_EQ(box.width, 3.0);
  EXPECT_DOUBLE_EQ(box.height, 2.0);
}

TEST(ValueRegionTest, NoRegionWithoutAValueOrASeedInside)
{
  const Image image({"9.9", "999"});
  EXPECT_TRUE(image.Find({{1, 0}}).outline.empty());
  EXPECT_TRUE(image.Find({{-1, 0}, {3, 0}, {0, 2}}).outline.empty());
  EXPECT_EQ(image.Find({{0, 0}}).pixels, 5);
  EXPECT_TRUE(
      edgefit::FindValueRegion(image.values, 9, 9, {0, 0, 9, 9}, {{0, 0}}, 5.0).outline.empty());
}

TEST(ValueRegionTest, OnlyTheLargestOfRaggedRegions)
{
  // Two combs with more vertices than can be joined
  const int width = 6001;
  const int height = 12;
  std::vector<float> values(static_cast<size_t>(width) * height, 1.0f);
  for (int x = 0; x < width; ++x)
  {
    for (int y = 0; y < height; ++y)
    {
      if (y == 0 || y == height - 1 || (x % 2 == 0 && (y < 6 || y > 8)))
      {
        values[static_cast<size_t>(y) * width + x] = 9.0f;
      }
    }
  }
  const edgefit::ValueRegion region = edgefit::FindValueRegion(
      values, width, height, {0, 0, width, height}, {{0, 0}, {0, height - 1}}, 5.0);
  EXPECT_TRUE(region.parts_left_out);
  EXPECT_TRUE(segcore::PointInPolygon(region.outline, {0.5, 0.5}));
  EXPECT_FALSE(segcore::PointInPolygon(region.outline, {0.5, height - 0.5}));
}

TEST(SimplifyClosedOutlineTest, StraightensStepsAndKeepsSmallObjects)
{
  // Pixel steps of a slanted edge
  std::vector<segcore::Point2D> stairs{{0, 0}};
  for (int i = 0; i < 20; ++i)
  {
    stairs.push_back({i + 1, i});
    stairs.push_back({i + 1, i + 1});
  }
  stairs.push_back({0, 20});
  const auto simplified = edgefit::SimplifyClosedOutline(stairs, 0.75f);
  EXPECT_LT(simplified.size(), 6u);
  EXPECT_NEAR(Area(simplified), 210.0, 15.0);

  const std::vector<segcore::Point2D> pixel{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  EXPECT_EQ(edgefit::SimplifyClosedOutline(pixel, 5.0f), pixel);
  const std::vector<segcore::Point2D> two{{0, 0}, {1, 0}};
  EXPECT_EQ(edgefit::SimplifyClosedOutline(two, 1.0f), two);
  EXPECT_TRUE(edgefit::SimplifyClosedOutline({}, 1.0f).empty());
}
