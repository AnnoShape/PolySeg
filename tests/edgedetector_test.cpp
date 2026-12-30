#include "edgedetector.h"

#include <gtest/gtest.h>

#include <QImage>

#include <cstdlib>
#include <functional>
#include <limits>
#include <vector>

namespace
{

constexpr int kWidth = 48;
constexpr int kHeight = 36;

QImage MakeGray(int w, int h, const std::function<int(int x, int y)>& fn)
{
  QImage image(w, h, QImage::Format_Grayscale8);
  for (int y = 0; y < h; ++y)
  {
    uchar* row = image.scanLine(y);
    for (int x = 0; x < w; ++x)
      row[x] = static_cast<uchar>(fn(x, y));
  }
  return image;
}

bool IsEdge(const EdgeDetector::Result& r, int x, int y)
{
  return r.edge_map[static_cast<size_t>(y) * r.width + x] != 0;
}

int EdgeCount(const EdgeDetector::Result& r)
{
  int count = 0;
  for (uint8_t v : r.edge_map)
    count += v ? 1 : 0;
  return count;
}

TEST(EdgeDetectorTest, NullImageGivesInvalidResult)
{
  const EdgeDetector::Result r = EdgeDetector::Detect(QImage());
  EXPECT_FALSE(r.isValid());
  EXPECT_TRUE(r.overlay.isNull());
  EXPECT_EQ(r.width, 0);
  EXPECT_EQ(r.height, 0);
}

TEST(EdgeDetectorTest, UniformImageHasNoEdges)
{
  const EdgeDetector::Result r =
      EdgeDetector::Detect(MakeGray(kWidth, kHeight, [](int, int) { return 128; }));
  ASSERT_TRUE(r.isValid());
  EXPECT_EQ(r.width, kWidth);
  EXPECT_EQ(r.height, kHeight);
  EXPECT_EQ(r.edge_map.size(), static_cast<size_t>(kWidth) * kHeight);
  EXPECT_EQ(EdgeCount(r), 0);
  ASSERT_EQ(r.overlay.size(), QSize(kWidth, kHeight));
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      ASSERT_EQ(qAlpha(r.overlay.pixel(x, y)), 0);
}

TEST(EdgeDetectorTest, VerticalStepEdgeGivesThinLineAtStep)
{
  constexpr int kStep = kWidth / 2;
  const EdgeDetector::Result r = EdgeDetector::Detect(
      MakeGray(kWidth, kHeight, [](int x, int) { return x < kStep ? 30 : 220; }));
  ASSERT_TRUE(r.isValid());

  // Rows away from the top/bottom border (thinning shortens the line ends): edge pixels only
  // next to the step, thinned to a line at most two pixels wide.
  for (int y = 8; y < kHeight - 8; ++y)
  {
    int in_row = 0;
    for (int x = 0; x < kWidth; ++x)
    {
      if (!IsEdge(r, x, y))
        continue;
      ++in_row;
      EXPECT_LE(std::abs(x - kStep), 3) << "edge at " << x << "," << y;
    }
    EXPECT_GE(in_row, 1) << "row " << y;
    EXPECT_LE(in_row, 2) << "row " << y;
  }
  // Border replication: no fake edges along the image border.
  for (int y = 0; y < kHeight; ++y)
  {
    EXPECT_FALSE(IsEdge(r, 0, y));
    EXPECT_FALSE(IsEdge(r, kWidth - 1, y));
  }
}

TEST(EdgeDetectorTest, HorizontalStepEdge)
{
  constexpr int kStep = kHeight / 2;
  const EdgeDetector::Result r = EdgeDetector::Detect(
      MakeGray(kWidth, kHeight, [](int, int y) { return y < kStep ? 200 : 10; }));
  ASSERT_TRUE(r.isValid());
  ASSERT_GT(EdgeCount(r), 0);
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      if (IsEdge(r, x, y))
        EXPECT_LE(std::abs(y - kStep), 3) << x << "," << y;
}

TEST(EdgeDetectorTest, OverlayAndMapImageMarkEdgePixels)
{
  const EdgeDetector::Result r = EdgeDetector::Detect(
      MakeGray(kWidth, kHeight, [](int x, int) { return x < kWidth / 2 ? 0 : 255; }));
  ASSERT_TRUE(r.isValid());
  ASSERT_EQ(r.overlay.size(), QSize(kWidth, kHeight));
  ASSERT_EQ(r.map_image.size(), QSize(kWidth, kHeight));
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
    {
      const QRgb px = r.overlay.pixel(x, y);
      const QRgb map = r.map_image.pixel(x, y);
      if (IsEdge(r, x, y))
      {
        EXPECT_EQ(px, EdgeDetector::OVERLAY_COLOR);
        EXPECT_EQ(map, qRgb(255, 255, 255));
      }
      else
      {
        EXPECT_EQ(qAlpha(px), 0);
        EXPECT_EQ(map, qRgb(0, 0, 0));
      }
    }
}

TEST(EdgeDetectorTest, GradientNextToStepGivesEdgeOnlyAtStep)
{
  // A linear ramp has no second derivative, so beside a real step its response stays below the
  // threshold. (A ramp alone is not tested: the threshold is relative to the strongest response,
  // so the rounding noise of a ramp-only image is reported as edges.)
  constexpr int kStep = kWidth / 2;
  const EdgeDetector::Result r = EdgeDetector::Detect(
      MakeGray(kWidth, kHeight, [](int x, int) { return x < kStep ? 20 + x * 3 : 230; }));
  ASSERT_TRUE(r.isValid());
  ASSERT_GT(EdgeCount(r), 0);
  // Columns x < 4 are skipped: the border replication turns the start of the ramp into a kink.
  for (int y = 0; y < kHeight; ++y)
    for (int x = 4; x < kWidth; ++x)
      if (IsEdge(r, x, y))
        EXPECT_LE(std::abs(x - kStep), 3) << x << "," << y;
}

TEST(EdgeDetectorTest, BrightSquareGivesClosedContour)
{
  const EdgeDetector::Result r = EdgeDetector::Detect(
      MakeGray(kWidth, kHeight,
               [](int x, int y) { return (x >= 14 && x < 34 && y >= 10 && y < 26) ? 240 : 20; }));
  ASSERT_TRUE(r.isValid());
  // Every side of the square has edge pixels next to it; the flat centre has none.
  auto any_edge_in = [&](int x0, int y0, int x1, int y1)
  {
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x)
        if (IsEdge(r, x, y))
          return true;
    return false;
  };
  EXPECT_TRUE(any_edge_in(11, 16, 16, 20));   // left
  EXPECT_TRUE(any_edge_in(31, 16, 36, 20));   // right
  EXPECT_TRUE(any_edge_in(22, 7, 26, 12));    // top
  EXPECT_TRUE(any_edge_in(22, 23, 26, 28));   // bottom
  EXPECT_FALSE(any_edge_in(19, 15, 29, 21));  // centre
  EXPECT_FALSE(any_edge_in(0, 0, 6, 4));      // background corner
}

TEST(EdgeDetectorTest, ColourImageIsConvertedToGrey)
{
  QImage colour(kWidth, kHeight, QImage::Format_RGB32);
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      colour.setPixel(x, y, x < kWidth / 2 ? qRgb(0, 0, 255) : qRgb(255, 255, 0));
  const EdgeDetector::Result r = EdgeDetector::Detect(colour);
  ASSERT_TRUE(r.isValid());
  EXPECT_GT(EdgeCount(r), 0);
}

TEST(EdgeDetectorTest, ImagesSmallerThanKernelHaveNoEdges)
{
  for (const QSize size : {QSize(1, 1), QSize(2, 2), QSize(1, 40), QSize(40, 2), QSize(4, 4)})
  {
    const EdgeDetector::Result r = EdgeDetector::Detect(
        MakeGray(size.width(), size.height(), [](int x, int y) { return (x + y) % 2 ? 255 : 0; }));
    ASSERT_TRUE(r.isValid()) << size.width() << "x" << size.height();
    EXPECT_EQ(r.width, size.width());
    EXPECT_EQ(r.height, size.height());
    EXPECT_EQ(EdgeCount(r), 0);
    EXPECT_EQ(r.overlay.size(), size);
  }
}

// --- SnapToEdge ---------------------------------------------------------------------------------

EdgeDetector::Result MakeEdges(int w, int h, const std::function<bool(int x, int y)>& fn)
{
  EdgeDetector::Result r;
  r.width = w;
  r.height = h;
  r.edge_map.assign(static_cast<size_t>(w) * h, 0);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      r.edge_map[static_cast<size_t>(y) * w + x] = fn(x, y) ? 1 : 0;
  return r;
}

TEST(EdgeDetectorSnapTest, InvalidResultReturnsInput)
{
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(4, 5), EdgeDetector::Result{}), QPoint(4, 5));
}

TEST(EdgeDetectorSnapTest, SnapsToNearestEdgePixel)
{
  const auto edges = MakeEdges(30, 30, [](int x, int) { return x == 10 || x == 20; });
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(13, 7), edges), QPoint(10, 7));
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(17, 7), edges), QPoint(20, 7));
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(10, 7), edges), QPoint(10, 7));
}

TEST(EdgeDetectorSnapTest, EdgeOutsideRadiusIsIgnored)
{
  const auto edges = MakeEdges(40, 40, [](int x, int y) { return x == 30 && y == 30; });
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(5, 5), edges, 10), QPoint(5, 5));
  // Inside the square window but outside the circular radius.
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(22, 22), edges, 8), QPoint(22, 22));
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(25, 30), edges, 5), QPoint(30, 30));
}

TEST(EdgeDetectorSnapTest, WindowIsClippedToImage)
{
  const auto edges = MakeEdges(10, 10, [](int x, int y) { return x == 0 && y == 0; });
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(2, 1), edges), QPoint(0, 0));
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(-3, -3), edges), QPoint(0, 0));
  const auto corner = MakeEdges(10, 10, [](int x, int y) { return x == 9 && y == 9; });
  EXPECT_EQ(EdgeDetector::SnapToEdge(QPoint(12, 11), corner), QPoint(9, 9));
}

TEST(EdgeDetectorSnapTest, DetectedEdgeAttractsClick)
{
  constexpr int kStep = kWidth / 2;
  const EdgeDetector::Result r = EdgeDetector::Detect(
      MakeGray(kWidth, kHeight, [](int x, int) { return x < kStep ? 30 : 220; }));
  const QPoint snapped = EdgeDetector::SnapToEdge(QPoint(kStep - 8, kHeight / 2), r);
  EXPECT_LE(std::abs(snapped.x() - kStep), 3);
  EXPECT_EQ(snapped.y(), kHeight / 2);
}

// --- Detect with parameters (Canny / LoG) -------------------------------------------------------

EdgeDetector::Params CannyParams()
{
  return EdgeDetector::Params::FromSettings(EdgeAssistSettings());
}

TEST(EdgeDetectorParamsTest, FromSettingsCopiesTheEdgeParameters)
{
  EdgeAssistSettings s;
  s.edge_algorithm = EdgeAssistSettings::kEdgeLoG;
  s.canny_sigma = 2.5;
  s.canny_auto_thresholds = false;
  s.canny_low = 0.2;
  s.canny_high = 0.6;
  s.edges_on_temperature = false;
  const auto p = EdgeDetector::Params::FromSettings(s);
  EXPECT_EQ(p.algorithm, EdgeAssistSettings::kEdgeLoG);
  EXPECT_FLOAT_EQ(p.canny.sigma, 2.5f);
  EXPECT_FALSE(p.canny.auto_thresholds);
  EXPECT_FLOAT_EQ(p.canny.low, 0.2f);
  EXPECT_FLOAT_EQ(p.canny.high, 0.6f);
  EXPECT_FALSE(p.use_temperature);
  EXPECT_NE(p, CannyParams());
  EXPECT_EQ(p, EdgeDetector::Params::FromSettings(s));
  // Parameters that do not affect edges leave them equal
  EdgeAssistSettings other = s;
  other.snap_radius = 20.0;
  EXPECT_EQ(p, EdgeDetector::Params::FromSettings(other));
}

TEST(EdgeDetectorCannyTest, DefaultSettingsUseCannyOnGreyLevels)
{
  EXPECT_EQ(EdgeAssistSettings().edge_algorithm, EdgeAssistSettings::kEdgeCanny);
  const EdgeDetector::Result r = EdgeDetector::Detect(
      MakeGray(kWidth, kHeight, [](int x, int) { return x < kWidth / 2 ? 30 : 220; }),
      CannyParams());
  ASSERT_TRUE(r.isValid());
  EXPECT_FALSE(r.from_temperature);
  ASSERT_EQ(r.map_image.size(), QSize(kWidth, kHeight));
  // One-pixel line at the step in every row
  for (int y = 0; y < kHeight; ++y)
  {
    int in_row = 0;
    for (int x = 0; x < kWidth; ++x)
      if (IsEdge(r, x, y))
      {
        ++in_row;
        EXPECT_LE(std::abs(x - (kWidth / 2 - 1)), 1) << x;
        EXPECT_EQ(r.overlay.pixel(x, y), EdgeDetector::OVERLAY_COLOR);
      }
    EXPECT_EQ(in_row, 1) << "row " << y;
  }
}

TEST(EdgeDetectorCannyTest, NullImageGivesInvalidResult)
{
  EXPECT_FALSE(EdgeDetector::Detect(QImage(), CannyParams()).isValid());
}

TEST(EdgeDetectorCannyTest, LoGAlgorithmMatchesTheLegacyDetector)
{
  const QImage image = MakeGray(kWidth, kHeight, [](int x, int y) { return (x + 2 * y) % 64; });
  EdgeDetector::Params p = CannyParams();
  p.algorithm = EdgeAssistSettings::kEdgeLoG;
  EXPECT_EQ(EdgeDetector::Detect(image, p).edge_map, EdgeDetector::Detect(image).edge_map);
}

TEST(EdgeDetectorCannyTest, TemperatureMatrixIsUsedWhenEnabled)
{
  // Uniform image; the temperatures have a step at x = 20
  const QImage image = MakeGray(kWidth, kHeight, [](int, int) { return 128; });
  std::vector<float> temps(static_cast<size_t>(kWidth) * kHeight);
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      temps[static_cast<size_t>(y) * kWidth + x] = x < 20 ? 25.f : 31.f;

  const EdgeDetector::Result on = EdgeDetector::Detect(image, CannyParams(), &temps);
  EXPECT_TRUE(on.from_temperature);
  EXPECT_GT(EdgeCount(on), 0);
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      if (IsEdge(on, x, y))
        EXPECT_LE(std::abs(x - 19), 1) << x;

  EdgeDetector::Params grey = CannyParams();
  grey.use_temperature = false;
  const EdgeDetector::Result off = EdgeDetector::Detect(image, grey, &temps);
  EXPECT_FALSE(off.from_temperature);
  EXPECT_EQ(EdgeCount(off), 0);

  // A matrix of another size is not used
  const std::vector<float> wrong(10, 1.0f);
  const EdgeDetector::Result mismatch = EdgeDetector::Detect(image, CannyParams(), &wrong);
  EXPECT_FALSE(mismatch.from_temperature);
  EXPECT_EQ(EdgeCount(mismatch), 0);
}

// Numbers of a numeric TIFF: both algorithms use them, never the 8-bit image, whatever the
// Canny option for temperature files says. NoData gives no edge.
TEST(EdgeDetectorTest, PixelValuesReplaceTheImage)
{
  // The image has an edge at x = 35 that the values do not have
  const QImage image = MakeGray(kWidth, kHeight, [](int x, int) { return x < 35 ? 0 : 255; });
  for (const float unit : {1000.0f, 1e-4f})  // edges do not depend on the magnitude
  {
    std::vector<float> values(static_cast<size_t>(kWidth) * kHeight);
    for (int y = 0; y < kHeight; ++y)
    {
      for (int x = 0; x < kWidth; ++x)
      {
        const bool missing = x >= 5 && x < 12 && y >= 10 && y < 20;
        values[static_cast<size_t>(y) * kWidth + x] =
            missing ? std::numeric_limits<float>::quiet_NaN() : (x < 20 ? 40.0f : 41.0f) * unit;
      }
    }
    for (const int algorithm : {EdgeAssistSettings::kEdgeCanny, EdgeAssistSettings::kEdgeLoG})
    {
      EdgeDetector::Params params;
      params.algorithm = algorithm;
      params.use_temperature = false;
      params.pixel_values = true;
      const EdgeDetector::Result r = EdgeDetector::Detect(image, params, &values);
      EXPECT_TRUE(r.from_temperature);
      EXPECT_GE(EdgeCount(r), kHeight * 2 / 3) << algorithm;
      for (int y = 0; y < kHeight; ++y)
      {
        for (int x = 0; x < kWidth; ++x)
        {
          if (IsEdge(r, x, y))
          {
            EXPECT_NEAR(x, 19.5, 2.5) << algorithm;
          }
        }
      }
    }
  }
}

TEST(EdgeDetectorTest, LogOfFlatOrMissingValuesHasNoEdges)
{
  const QImage image = MakeGray(kWidth, kHeight, [](int x, int) { return x < 24 ? 0 : 255; });
  EdgeDetector::Params params;
  params.algorithm = EdgeAssistSettings::kEdgeLoG;
  params.pixel_values = true;
  EXPECT_NE(params, EdgeDetector::Params());
  for (const float value : {273.15f, std::numeric_limits<float>::quiet_NaN()})
  {
    const std::vector<float> values(static_cast<size_t>(kWidth) * kHeight, value);
    const EdgeDetector::Result r = EdgeDetector::Detect(image, params, &values);
    EXPECT_TRUE(r.isValid());
    EXPECT_EQ(EdgeCount(r), 0);
  }
  EXPECT_FALSE(EdgeDetector::Detect(QImage(), params, nullptr).isValid());
}

}  // namespace
