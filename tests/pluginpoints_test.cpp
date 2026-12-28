#include "pluginpoints.h"

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>

#include <limits>

using plugin_points::NormalizedToImagePolygon;
using plugin_points::ParseNormalizedPoints;

namespace
{

QJsonArray ParseArray(const char* json)
{
  return QJsonDocument::fromJson(QByteArray(json)).array();
}

}  // namespace

TEST(PluginPointsTest, ParsesFlatArray)
{
  const auto pts = ParseNormalizedPoints(ParseArray("[0.123457, 0.5, 1.0, 0.25, 0.0, 0.75, 0.9]"));
  ASSERT_EQ(pts.size(), 3);  // trailing odd value ignored
  EXPECT_EQ(pts[0], QPointF(0.123457, 0.5));
  EXPECT_EQ(pts[2], QPointF(0.0, 0.75));
}

TEST(PluginPointsTest, ParsesArrayOfPairs)
{
  const auto pts =
      ParseNormalizedPoints(ParseArray("[[0.123457, 0.5], [1.0, 0.25], [0.1], [0.0, 0.75, 9]]"));
  ASSERT_EQ(pts.size(), 3);  // pair with one value skipped, extra values ignored
  EXPECT_EQ(pts[0], QPointF(0.123457, 0.5));
  EXPECT_EQ(pts[1], QPointF(1.0, 0.25));
  EXPECT_EQ(pts[2], QPointF(0.0, 0.75));
}

TEST(PluginPointsTest, EmptyArrayGivesNoPoints)
{
  EXPECT_TRUE(ParseNormalizedPoints(QJsonArray()).isEmpty());
}

TEST(PluginPointsTest, ScalesWithoutQuantization)
{
  const auto pts =
      NormalizedToImagePolygon({{0.123457, 0.654321}, {0.5, 0.1}, {0.999999, 1.0}}, 320, 240);
  ASSERT_EQ(pts.size(), 3u);
  EXPECT_DOUBLE_EQ(pts[0].x, 0.123457 * 320);  // 39.50624, not 39
  EXPECT_DOUBLE_EQ(pts[0].y, 0.654321 * 240);
  EXPECT_DOUBLE_EQ(pts[2].x, 0.999999 * 320);
  EXPECT_DOUBLE_EQ(pts[2].y, 240.0);
}

TEST(PluginPointsTest, ClampsToImage)
{
  const auto pts =
      NormalizedToImagePolygon({{-0.0001, 0.5}, {1.0001, -3.0}, {0.5, 1.0001}}, 320, 240);
  ASSERT_EQ(pts.size(), 3u);
  EXPECT_EQ(pts[0], (segcore::Point2D{0.0, 120.0}));
  EXPECT_EQ(pts[1], (segcore::Point2D{320.0, 0.0}));
  EXPECT_EQ(pts[2], (segcore::Point2D{160.0, 240.0}));
}

TEST(PluginPointsTest, DropsNonFinitePoints)
{
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  const auto pts = NormalizedToImagePolygon(
      {{0.1, 0.1}, {nan, 0.2}, {0.9, 0.1}, {0.5, inf}, {0.5, 0.9}}, 100, 100);
  ASSERT_EQ(pts.size(), 3u);
  EXPECT_EQ(pts[1], (segcore::Point2D{90.0, 10.0}));
}

TEST(PluginPointsTest, FewerThanThreeValidPointsGivesEmptyPolygon)
{
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_TRUE(NormalizedToImagePolygon({{0.1, 0.1}, {nan, nan}, {0.9, 0.1}}, 100, 100).empty());
  EXPECT_TRUE(NormalizedToImagePolygon({{0.1, 0.1}, {0.9, 0.1}}, 100, 100).empty());
}

TEST(PluginPointsTest, InvalidImageSizeGivesEmptyPolygon)
{
  EXPECT_TRUE(NormalizedToImagePolygon({{0.1, 0.1}, {0.9, 0.1}, {0.5, 0.9}}, 0, 100).empty());
  EXPECT_TRUE(NormalizedToImagePolygon({{0.1, 0.1}, {0.9, 0.1}, {0.5, 0.9}}, 100, -1).empty());
}

TEST(PluginPointsTest, HugeCoordinateDropsWholeDetection)
{
  // Beyond segcore::kMaxPixelCoordinate: a broken detection, not clamped onto the image edge
  EXPECT_TRUE(NormalizedToImagePolygon({{1e308, 0.2}, {0.3, 0.4}, {0.5, 0.6}}, 100, 100).empty());
  EXPECT_TRUE(NormalizedToImagePolygon({{0.1, 0.2}, {0.3, -1e7}, {0.5, 0.6}}, 100, 100).empty());
  // 10 x the image is far off the image but not broken: clamped (the polygon keeps an area)
  EXPECT_EQ(NormalizedToImagePolygon({{0.1, 0.2}, {0.3, 10.0}, {0.5, 0.6}}, 100, 100).size(), 3u);
}

TEST(PluginPointsTest, DetectionOutsideImageIsDropped)
{
  // Pixel coordinates by mistake: every point clamps onto the corner (640, 480)
  EXPECT_TRUE(NormalizedToImagePolygon({{120, 45}, {300, 50}, {310, 200}}, 640, 480).empty());
  // Right of the image: collapsed onto the right edge
  EXPECT_TRUE(NormalizedToImagePolygon({{1.5, 0.2}, {2.0, 0.5}, {1.7, 0.3}}, 640, 480).empty());
  EXPECT_TRUE(NormalizedToImagePolygon({{0.1, -0.5}, {0.9, -0.2}, {0.5, -0.9}}, 640, 480).empty());
  // Partly outside: clamped, kept
  EXPECT_EQ(NormalizedToImagePolygon({{0.9, 0.1}, {1.5, 0.1}, {0.9, 0.5}}, 640, 480).size(), 3u);
}

TEST(PluginPointsTest, CollinearPolygonInsideImageIsDropped)
{
  // All points on one line inside the image: no area, nothing detected
  EXPECT_TRUE(NormalizedToImagePolygon({{0.1, 0.1}, {0.5, 0.5}, {0.9, 0.9}}, 640, 480).empty());
  EXPECT_TRUE(
      NormalizedToImagePolygon({{0.2, 0.3}, {0.4, 0.3}, {0.6, 0.3}, {0.8, 0.3}}, 640, 480).empty());
}
