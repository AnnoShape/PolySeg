// EdgeAssist maps image coordinates (pixel-edge convention) to edge-field samples, which sit at
// pixel centres: sample (i, j) is image position (i + 0.5, j + 0.5).

#include <gtest/gtest.h>

#include <QImage>

#include <algorithm>
#include <cmath>
#include <vector>

#include "edgeassist.h"

namespace
{

constexpr int kWidth = 64;
constexpr int kHeight = 48;
constexpr int kStepColumn = 32;  // pixels x < 32 are cold, x >= 32 hot: the edge lies at x = 32

QImage StepImage()
{
  QImage image(kWidth, kHeight, QImage::Format_Grayscale8);
  for (int y = 0; y < kHeight; ++y)
  {
    uchar* row = image.scanLine(y);
    for (int x = 0; x < kWidth; ++x)
      row[x] = x < kStepColumn ? 0 : 255;
  }
  return image;
}

bool IsPixelCentre(double v)
{
  return v - std::floor(v) == 0.5;
}

class EdgeAssistTest : public testing::Test
{
 protected:
  void SetUp() override
  {
    EdgeAssistSettings settings;
    settings.scale_with_image = false;  // pixel parameters as given (snap radius 4 px)
    settings.smoothing_sigma = 0.0;     // keep the step sharp
    settings.temperature_dir.clear();
    assist_.SetSettings(settings);
    assist_.SetImage(StepImage(), QString());
    ASSERT_TRUE(assist_.EnsureField());
  }

  EdgeAssist assist_;
};

}  // namespace

TEST_F(EdgeAssistTest, TemperatureAtUsesPixelContainingPosition)
{
  const EdgeAssistSettings& s = assist_.Settings();
  ASSERT_TRUE(assist_.TemperatureAt(QPointF(31.99, 0.0)).has_value());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPointF(31.99, 0.0)), static_cast<float>(s.gray_t_min));
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPointF(32.0, 47.99)), static_cast<float>(s.gray_t_max));
  // x = w and y = h are the image edges, not pixels
  EXPECT_FALSE(assist_.TemperatureAt(QPointF(64.0, 10.0)).has_value());
  EXPECT_FALSE(assist_.TemperatureAt(QPointF(10.0, 48.0)).has_value());
  EXPECT_FALSE(assist_.TemperatureAt(QPointF(-0.01, 10.0)).has_value());
}

TEST_F(EdgeAssistTest, SnapMovesToPixelCentreNextToEdge)
{
  const QPointF snapped = assist_.Snap(QPointF(29.3, 20.2), QPointF(1.0, 0.0));
  EXPECT_TRUE(IsPixelCentre(snapped.x())) << snapped.x();
  EXPECT_NEAR(snapped.x(), kStepColumn, 0.5);
  EXPECT_DOUBLE_EQ(snapped.y(), 20.5);  // pixel row 20

  const QPointF disk = assist_.Snap(QPointF(34.6, 10.9), std::nullopt);
  EXPECT_TRUE(IsPixelCentre(disk.x())) << disk.x();
  EXPECT_NEAR(disk.x(), kStepColumn, 0.5);
  EXPECT_TRUE(IsPixelCentre(disk.y())) << disk.y();
}

TEST_F(EdgeAssistTest, SnapWithoutEdgeKeepsExactPosition)
{
  for (const QPointF p : {QPointF(5.3, 5.7), QPointF(0.1, 0.1), QPointF(0.3, 47.9)})
  {
    EXPECT_EQ(assist_.Snap(p, std::nullopt), p);
    EXPECT_EQ(assist_.Snap(p, QPointF(1.0, 0.0)), p);
  }
}

TEST_F(EdgeAssistTest, LiveWireKeepsExactEndpointsAndFollowsEdge)
{
  const QPointF a(31.7, 5.3);
  const QPointF b(32.2, 40.6);
  const QVector<QPointF> path = assist_.LiveWire(a, b);
  ASSERT_GE(path.size(), 2);
  EXPECT_EQ(path.front(), a);
  EXPECT_EQ(path.back(), b);
  for (int i = 1; i + 1 < path.size(); ++i)
  {
    EXPECT_TRUE(IsPixelCentre(path[i].x())) << path[i].x();
    EXPECT_NEAR(path[i].x(), kStepColumn, 0.5);
  }
}

TEST_F(EdgeAssistTest, FitPolygonKeepsSubPixelVertices)
{
  const std::vector<segcore::Point2D> polygon = {
      {31.3, 4.1}, {32.7, 4.1}, {32.7, 43.9}, {31.3, 43.9}};
  const auto fitted = assist_.FitPolygon(polygon, false);
  for (const auto& v : polygon)
    EXPECT_NE(std::find(fitted.begin(), fitted.end(), v), fitted.end()) << v.x << "," << v.y;
  for (const auto& q : fitted)
  {
    const bool original = std::find(polygon.begin(), polygon.end(), q) != polygon.end();
    if (!original)
    {
      EXPECT_TRUE(IsPixelCentre(q.x)) << q.x;
      EXPECT_TRUE(IsPixelCentre(q.y)) << q.y;
    }
  }
}

TEST_F(EdgeAssistTest, FitPolygonKeepsImageBorderVertices)
{
  // Border vertices lie half a pixel outside the sample grid; fitting must not move them inward
  const std::vector<segcore::Point2D> polygon{
      {0, 0}, {31.75, 0}, {kWidth, 0}, {kWidth, kHeight}, {0, kHeight}};
  const auto fitted = assist_.FitPolygon(polygon, false);
  for (const auto& v : polygon)
    EXPECT_NE(std::find(fitted.begin(), fitted.end(), v), fitted.end()) << v.x << "," << v.y;
  for (const auto& v : fitted)
  {
    EXPECT_GE(v.x, 0.0);
    EXPECT_GE(v.y, 0.0);
    EXPECT_LE(v.x, kWidth);
    EXPECT_LE(v.y, kHeight);
  }
}

TEST_F(EdgeAssistTest, LiveWireBetweenPointsInSameClampedSampleIsASegment)
{
  // Image x 0.1 and 0.3 are samples -0.4 and -0.2: both clamp to sample 0
  const QPointF a(0.1, 10.5);
  const QPointF b(0.3, 10.5);
  const QVector<QPointF> path = assist_.LiveWire(a, b);
  ASSERT_EQ(path.size(), 2);
  EXPECT_EQ(path.front(), a);
  EXPECT_EQ(path.back(), b);
  EXPECT_EQ(assist_.LiveWire(a, a).size(), 1);
}

TEST_F(EdgeAssistTest, IsothermsAreCentredOnThePixelEdge)
{
  // All isotherms of a sharp step lie between the centres of pixels 31 and 32, i.e. around the
  // pixel edge x = 32 in image coordinates (x = 128 at scale 4).
  constexpr float kScale = 4.0f;
  const QImage& overlay = assist_.IsothermOverlay(kScale);
  ASSERT_FALSE(overlay.isNull());
  const int row = static_cast<int>(20 * kScale);
  int first = -1;
  int last = -1;
  for (int x = 0; x < overlay.width(); ++x)
  {
    if (qAlpha(overlay.pixel(x, row)) == 0)
      continue;
    if (first < 0)
      first = x;
    last = x;
  }
  ASSERT_GE(first, 0);
  const double centre = 0.5 * (first + last);
  EXPECT_NEAR(centre, kStepColumn * kScale, 1.0) << first << ".." << last;
}
