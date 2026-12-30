#include <edgefit/temperature_stats.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

#include "synthetic.h"

using edgefit::ComputePolygonTemperatureStats;
using edgefit::ComputeTemperatureStats;
using edgefit::FormatTemperatureStatsCsv;
using edgefit::PolygonTemperatureStats;
using edgefit::RasterizePolygon;
using edgefit::RingParams;
using edgefit::TemperatureStatsCsvContext;
using edgefit::TemperatureStatsRow;
using segcore::Point2D;

namespace
{

int CountCovered(const std::vector<unsigned char>& mask)
{
  return static_cast<int>(std::count(mask.begin(), mask.end(), 1));
}

// Centre of pixel (x, y) in the pixel-edge convention of segcore::Point2D.
Point2D Centre(int x, int y)
{
  return {x + 0.5, y + 0.5};
}

// Rectangle through the centres of the pixels x0..x1, y0..y1 (inclusive).
std::vector<Point2D> Rect(int x0, int y0, int x1, int y1)
{
  return {Centre(x0, y0), Centre(x1, y0), Centre(x1, y1), Centre(x0, y1)};
}

std::vector<std::string> Lines(const std::string& text)
{
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);)
    out.push_back(line);
  return out;
}

}  // namespace

TEST(RasterizePolygonTest, RectangleCoversBoundaryPixelsInclusive)
{
  const int w = 10;
  const int h = 8;
  const auto mask = RasterizePolygon(Rect(2, 2, 6, 5), w, h);
  ASSERT_EQ(mask.size(), static_cast<size_t>(w * h));
  EXPECT_EQ(CountCovered(mask), 5 * 4);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
    {
      const bool expected = x >= 2 && x <= 6 && y >= 2 && y <= 5;
      EXPECT_EQ(mask[static_cast<size_t>(y) * w + x] != 0, expected) << x << "," << y;
    }
}

TEST(RasterizePolygonTest, VertexOrderDoesNotMatter)
{
  const std::vector<Point2D> cw{{1, 1}, {12, 3}, {9, 10}, {2, 8}};
  const std::vector<Point2D> ccw(cw.rbegin(), cw.rend());
  EXPECT_EQ(RasterizePolygon(cw, 16, 16), RasterizePolygon(ccw, 16, 16));
}

TEST(RasterizePolygonTest, TriangleInteriorAndVertices)
{
  const std::vector<Point2D> tri{Centre(2, 2), Centre(18, 2), Centre(2, 18)};
  const auto mask = RasterizePolygon(tri, 20, 20);
  EXPECT_TRUE(mask[5 * 20 + 5]);     // interior
  EXPECT_TRUE(mask[2 * 20 + 18]);    // vertex
  EXPECT_TRUE(mask[10 * 20 + 10]);   // on the hypotenuse
  EXPECT_FALSE(mask[15 * 20 + 15]);  // beyond the hypotenuse
  EXPECT_FALSE(mask[1 * 20 + 1]);    // outside
  // Area 128 plus the boundary half-pixels: Pick's theorem gives I + B = 153.
  EXPECT_EQ(CountCovered(mask), 153);
}

TEST(RasterizePolygonTest, DegenerateInput)
{
  EXPECT_EQ(CountCovered(RasterizePolygon({}, 5, 5)), 0);
  EXPECT_EQ(CountCovered(RasterizePolygon({Centre(2, 3)}, 5, 5)), 1);
  EXPECT_EQ(CountCovered(RasterizePolygon({Centre(0, 0), Centre(4, 0)}, 5, 5)), 5);
  // A point or segment off the pixel centres covers nothing.
  EXPECT_EQ(CountCovered(RasterizePolygon({{2, 3}}, 5, 5)), 0);
  EXPECT_EQ(CountCovered(RasterizePolygon({{0, 0}, {4, 0}}, 5, 5)), 0);
  EXPECT_TRUE(RasterizePolygon(Rect(0, 0, 2, 2), 0, 5).empty());
}

TEST(RasterizePolygonTest, ClipsToImage)
{
  const auto mask = RasterizePolygon(Rect(-5, -5, 2, 2), 6, 6);
  EXPECT_EQ(CountCovered(mask), 3 * 3);
  EXPECT_EQ(CountCovered(RasterizePolygon(Rect(10, 10, 20, 20), 6, 6)), 0);
}

TEST(RasterizePolygonTest, PixelCornerSquareCoversThePixelsInside)
{
  // Pixel-edge convention: the square with corners 10..20 covers pixels 10..19.
  const auto mask = RasterizePolygon({{10, 10}, {20, 10}, {20, 20}, {10, 20}}, 30, 30);
  EXPECT_EQ(CountCovered(mask), 100);
  EXPECT_TRUE(mask[10 * 30 + 10]);
  EXPECT_TRUE(mask[19 * 30 + 19]);
  EXPECT_FALSE(mask[20 * 30 + 20]);
  EXPECT_FALSE(mask[9 * 30 + 9]);
}

TEST(RasterizePolygonTest, SubPixelVerticesUsePixelCentres)
{
  // x 10.4..12.6 contains the centres 10.5, 11.5, 12.5; x 10.6..12.4 only 11.5.
  EXPECT_EQ(CountCovered(RasterizePolygon({{10.4, 0}, {12.6, 0}, {12.6, 1}, {10.4, 1}}, 20, 5)), 3);
  EXPECT_EQ(CountCovered(RasterizePolygon({{10.6, 0}, {12.4, 0}, {12.4, 1}, {10.6, 1}}, 20, 5)), 1);
}

TEST(RasterizePolygonTest, NonFiniteVertexCoversNothing)
{
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_EQ(CountCovered(RasterizePolygon({{1, 1}, {nan, 1}, {3, 3}}, 5, 5)), 0);
}

TEST(TemperatureStatsTest, PolygonWithNonFiniteVertexHasEmptyStats)
{
  const int w = 20;
  const int h = 20;
  const std::vector<float> field(w * h, 7.0f);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  // NaN first: it would become the bounding box start (and an int conversion of NaN)
  for (const std::vector<Point2D>& poly : {std::vector<Point2D>{{nan, 5}, {15, 5}, {15, 15}},
                                           std::vector<Point2D>{{5, 5}, {15, inf}, {5, 15}}})
  {
    const auto single = ComputePolygonTemperatureStats(field, w, h, poly);
    EXPECT_EQ(single.covered_pixels, 0);
    EXPECT_FALSE(single.inside.IsValid());
    EXPECT_FALSE(single.ring.IsValid());
    const auto batch = ComputeTemperatureStats(field, w, h, {poly, Rect(2, 2, 4, 4)});
    ASSERT_EQ(batch.size(), 2u);
    EXPECT_FALSE(batch[0].inside.IsValid());
    EXPECT_FALSE(batch[0].ring.IsValid());
    EXPECT_EQ(batch[1].inside.count, 9);  // the valid polygon is unaffected
  }
}

// Huge finite coordinates are clamped to the image before the int conversion
// (the casts of FirstCentre / LastCentre would be undefined otherwise).
TEST(TemperatureStatsTest, HugeCoordinatesAreClampedToTheImage)
{
  const int w = 12;
  const int h = 9;
  const std::vector<float> field(w * h, 7.0f);
  const std::vector<Point2D> everything = {
      {-1e12, -1e12}, {1e12, -1e12}, {1e12, 1e12}, {-1e12, 1e12}};
  const auto all = ComputePolygonTemperatureStats(field, w, h, everything);
  EXPECT_EQ(all.covered_pixels, w * h);
  EXPECT_EQ(all.inside.count, w * h);
  EXPECT_FLOAT_EQ(all.inside.mean, 7.0f);
  EXPECT_EQ(CountCovered(RasterizePolygon(everything, w, h)), w * h);

  const std::vector<Point2D> far_away = {{1e300, 1e300}, {2e300, 1e300}, {2e300, 2e300}};
  const auto none = ComputePolygonTemperatureStats(field, w, h, far_away);
  EXPECT_EQ(none.covered_pixels, 0);
  EXPECT_FALSE(none.inside.IsValid());
  EXPECT_EQ(CountCovered(RasterizePolygon(far_away, w, h)), 0);
  const auto batch = ComputeTemperatureStats(field, w, h, {everything, far_away});
  ASSERT_EQ(batch.size(), 2u);
  EXPECT_EQ(batch[0].covered_pixels, w * h);
  EXPECT_EQ(batch[1].covered_pixels, 0);
}

TEST(TemperatureStatsTest, HotRectangleOnColdBackground)
{
  const int w = 40;
  const int h = 30;
  const auto field = synthetic::Rectangle(w, h, 10, 8, 25, 20);
  const auto stats = ComputePolygonTemperatureStats(field, w, h, Rect(10, 8, 25, 20));
  EXPECT_EQ(stats.inside.count, 16 * 13);
  EXPECT_FLOAT_EQ(stats.inside.min, synthetic::kWarmRegion);
  EXPECT_FLOAT_EQ(stats.inside.max, synthetic::kWarmRegion);
  EXPECT_FLOAT_EQ(stats.inside.mean, synthetic::kWarmRegion);
  EXPECT_FLOAT_EQ(stats.inside.stddev, 0.0f);
  ASSERT_TRUE(stats.HasDeltaT());
  EXPECT_FLOAT_EQ(stats.ring.mean, synthetic::kBackground);
  EXPECT_FLOAT_EQ(stats.DeltaT(), synthetic::kWarmRegion - synthetic::kBackground);
}

TEST(TemperatureStatsTest, MeanAndPopulationStddev)
{
  // 2x2 polygon over the values 1, 2, 3, 4.
  const int w = 4;
  const int h = 4;
  std::vector<float> field(w * h, 0.0f);
  field[1 * w + 1] = 1.0f;
  field[1 * w + 2] = 2.0f;
  field[2 * w + 1] = 3.0f;
  field[2 * w + 2] = 4.0f;
  const auto stats = ComputePolygonTemperatureStats(field, w, h, Rect(1, 1, 2, 2));
  EXPECT_EQ(stats.inside.count, 4);
  EXPECT_FLOAT_EQ(stats.inside.min, 1.0f);
  EXPECT_FLOAT_EQ(stats.inside.max, 4.0f);
  EXPECT_FLOAT_EQ(stats.inside.mean, 2.5f);
  EXPECT_NEAR(stats.inside.stddev, std::sqrt(1.25f), 1e-6f);
}

TEST(TemperatureStatsTest, RingUsesEuclideanDistanceWithGap)
{
  const int w = 21;
  const int h = 21;
  const std::vector<float> field(w * h, 1.0f);
  const std::vector<Point2D> pixel{Centre(10, 10)};
  // (0, 1]: the 4 direct neighbours (pixel at distance exactly 1 is in the ring).
  EXPECT_EQ(ComputePolygonTemperatureStats(field, w, h, pixel, RingParams{0.0f, 1.0f}).ring.count,
            4);
  // (0, 1.5]: adds the 4 diagonal neighbours (distance sqrt(2)).
  EXPECT_EQ(ComputePolygonTemperatureStats(field, w, h, pixel, RingParams{0.0f, 1.5f}).ring.count,
            8);
  // (1, 2]: distance sqrt(2) and 2.
  EXPECT_EQ(ComputePolygonTemperatureStats(field, w, h, pixel, RingParams{1.0f, 1.0f}).ring.count,
            8);
  // Zero width: no ring, no delta-T.
  const auto none = ComputePolygonTemperatureStats(field, w, h, pixel, RingParams{1.0f, 0.0f});
  EXPECT_EQ(none.ring.count, 0);
  EXPECT_FALSE(none.HasDeltaT());
  EXPECT_FLOAT_EQ(none.DeltaT(), 0.0f);
}

TEST(TemperatureStatsTest, RingClippedAtImageBorder)
{
  const int w = 10;
  const int h = 10;
  const std::vector<float> field(w * h, 5.0f);
  const auto stats =
      ComputePolygonTemperatureStats(field, w, h, Rect(0, 0, 3, 3), RingParams{0.0f, 1.0f});
  EXPECT_EQ(stats.inside.count, 16);
  EXPECT_EQ(stats.ring.count, 8);  // column x = 4 and row y = 4, without the corner (4, 4)
}

TEST(TemperatureStatsTest, ExcludedPolygonsAreLeftOutOfTheRing)
{
  // Two hot rectangles two pixels apart (e.g. both legs): without exclusion the
  // ring of the first one samples the second one.
  const int w = 40;
  const int h = 30;
  auto field = synthetic::Rectangle(w, h, 5, 5, 15, 25);
  const auto other = synthetic::Rectangle(w, h, 18, 5, 28, 25);
  for (size_t i = 0; i < field.size(); ++i)
    field[i] = std::max(field[i], other[i]);

  const RingParams ring{0.0f, 4.0f};
  const auto mixed = ComputePolygonTemperatureStats(field, w, h, Rect(5, 5, 15, 25), ring);
  EXPECT_GT(mixed.ring.mean, synthetic::kBackground + 0.5f);

  const auto clean =
      ComputePolygonTemperatureStats(field, w, h, Rect(5, 5, 15, 25), ring, {Rect(18, 5, 28, 25)});
  EXPECT_FLOAT_EQ(clean.ring.mean, synthetic::kBackground);
  EXPECT_LT(clean.ring.count, mixed.ring.count);
  EXPECT_FLOAT_EQ(clean.DeltaT(), synthetic::kWarmRegion - synthetic::kBackground);
}

TEST(TemperatureStatsTest, NonFiniteSamplesAreIgnored)
{
  const int w = 5;
  const int h = 5;
  std::vector<float> field(w * h, 30.0f);
  field[2 * w + 2] = std::numeric_limits<float>::quiet_NaN();
  field[2 * w + 3] = std::numeric_limits<float>::infinity();
  const auto stats = ComputePolygonTemperatureStats(field, w, h, Rect(1, 1, 3, 3));
  EXPECT_EQ(stats.inside.count, 9 - 2);
  EXPECT_FLOAT_EQ(stats.inside.mean, 30.0f);
}

TEST(TemperatureStatsTest, InvalidInputGivesEmptyStats)
{
  const std::vector<float> field(10, 1.0f);
  EXPECT_FALSE(ComputePolygonTemperatureStats(field, 5, 5, Rect(0, 0, 2, 2)).inside.IsValid());
  const std::vector<float> ok(25, 1.0f);
  const auto outside = ComputePolygonTemperatureStats(ok, 5, 5, Rect(10, 10, 12, 12));
  EXPECT_FALSE(outside.inside.IsValid());
  EXPECT_FALSE(outside.ring.IsValid());
}

TEST(RasterizePolygonTest, OnlyCentresOnTheBoundaryAreMarked)
{
  // Edge through the centres of pixels (0, 0) - (4, 2) has slope 1:2 and passes
  // through the centres of (0, 0), (2, 1), (4, 2) only; (1, 1) and (3, 2) lie
  // outside the triangle.
  const int w = 6;
  const int h = 4;
  const auto mask = RasterizePolygon({Centre(0, 0), Centre(4, 2), Centre(4, 0)}, w, h);
  const auto at = [&](int x, int y) { return mask[static_cast<size_t>(y) * w + x] != 0; };
  EXPECT_TRUE(at(0, 0));
  EXPECT_TRUE(at(2, 1));
  EXPECT_TRUE(at(4, 2));
  EXPECT_FALSE(at(1, 1));
  EXPECT_FALSE(at(3, 2));
  // Row 0: x 0..4, row 1: x 2..4, row 2: x 4 (lattice points of the closed triangle).
  EXPECT_EQ(CountCovered(mask), 5 + 3 + 1);
}

TEST(TemperatureStatsTest, CoveredAndValidPixels)
{
  const int w = 5;
  const int h = 5;
  std::vector<float> field(w * h, 30.0f);
  field[2 * w + 2] = std::numeric_limits<float>::quiet_NaN();
  const auto stats = ComputePolygonTemperatureStats(field, w, h, Rect(1, 1, 3, 3));
  EXPECT_EQ(stats.covered_pixels, 9);
  EXPECT_EQ(stats.inside.count, 8);
}

TEST(TemperatureStatsTest, NonFiniteOrHugeRingParamsAreSafe)
{
  const int w = 12;
  const int h = 10;
  const std::vector<float> field(w * h, 20.0f);
  const auto poly = Rect(4, 4, 6, 6);
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();

  // NaN width: no ring. NaN / negative gap: treated as 0.
  EXPECT_FALSE(
      ComputePolygonTemperatureStats(field, w, h, poly, RingParams{0.0f, nan}).ring.IsValid());
  EXPECT_EQ(ComputePolygonTemperatureStats(field, w, h, poly, RingParams{nan, 1.0f}).ring.count,
            12);
  EXPECT_EQ(ComputePolygonTemperatureStats(field, w, h, poly, RingParams{-3.0f, 1.0f}).ring.count,
            12);
  // Huge width: the ring is the whole rest of the image.
  for (float big : {3e9f, inf})
  {
    const auto s = ComputePolygonTemperatureStats(field, w, h, poly, RingParams{0.0f, big});
    EXPECT_EQ(s.ring.count, w * h - 9) << big;
  }
  // Huge gap: empty ring, no crash.
  EXPECT_FALSE(
      ComputePolygonTemperatureStats(field, w, h, poly, RingParams{3e9f, 3e9f}).ring.IsValid());
  EXPECT_FALSE(
      ComputePolygonTemperatureStats(field, w, h, poly, RingParams{inf, 1.0f}).ring.IsValid());
}

TEST(TemperatureStatsTest, BatchExcludesOtherPolygonsFromEachRing)
{
  const int w = 40;
  const int h = 30;
  auto field = synthetic::Rectangle(w, h, 5, 5, 15, 25);
  const auto other = synthetic::Rectangle(w, h, 18, 5, 28, 25);
  for (size_t i = 0; i < field.size(); ++i)
    field[i] = std::max(field[i], other[i]);

  const RingParams ring{0.0f, 4.0f};
  const auto rows =
      ComputeTemperatureStats(field, w, h, {Rect(5, 5, 15, 25), Rect(18, 5, 28, 25)}, ring);
  ASSERT_EQ(rows.size(), 2u);
  for (const auto& r : rows)
  {
    EXPECT_FLOAT_EQ(r.inside.mean, synthetic::kWarmRegion);
    EXPECT_FLOAT_EQ(r.ring.mean, synthetic::kBackground);
  }
  // Same as the single-polygon API with explicit exclusion.
  const auto single =
      ComputePolygonTemperatureStats(field, w, h, Rect(5, 5, 15, 25), ring, {Rect(18, 5, 28, 25)});
  EXPECT_EQ(single.ring.count, rows[0].ring.count);
  EXPECT_FLOAT_EQ(single.ring.mean, rows[0].ring.mean);
}

TEST(TemperatureStatsTest, IrregularShapeMatchesBruteForce)
{
  const int w = 48;
  const int h = 40;
  std::vector<float> field(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      field[static_cast<size_t>(y) * w + x] = 0.37f * x + 0.11f * y * y;
  const std::vector<Point2D> poly{{8, 6}, {30, 4}, {22, 14}, {38, 30}, {12, 33}, {16, 20}};
  const RingParams ring{1.5f, 4.0f};
  const auto stats = ComputePolygonTemperatureStats(field, w, h, poly, ring);

  const auto mask = RasterizePolygon(poly, w, h);
  int count = 0;
  double sum = 0.0;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
    {
      if (mask[static_cast<size_t>(y) * w + x])
        continue;
      double best = 1e30;
      for (int qy = 0; qy < h; ++qy)
        for (int qx = 0; qx < w; ++qx)
          if (mask[static_cast<size_t>(qy) * w + qx])
            best = std::min(best, std::hypot(static_cast<double>(x - qx), y - qy));
      const double gap = static_cast<double>(ring.gap);
      if (best > gap && best <= gap + static_cast<double>(ring.width))
      {
        ++count;
        sum += static_cast<double>(field[static_cast<size_t>(y) * w + x]);
      }
    }
  ASSERT_GT(count, 0);
  EXPECT_EQ(stats.ring.count, count);
  EXPECT_NEAR(stats.ring.mean, sum / count, 1e-3);
}

namespace
{

// Global locale with ',' as decimal separator, without relying on installed system locales.
struct CommaDecimal : std::numpunct<char>
{
  char do_decimal_point() const override { return ','; }
};

TemperatureStatsCsvContext Context()
{
  TemperatureStatsCsvContext c;
  c.image = "frame_01.png";
  c.temperature_source = "file";
  c.ring_gap_px = 2.0f;
  c.ring_width_px = 5.0f;
  return c;
}

}  // namespace

TEST(TemperatureStatsCsvTest, HeaderAndRows)
{
  TemperatureStatsRow full;
  full.polygon_index = 0;
  full.class_id = 1;
  full.class_name = "leg";
  full.stats.covered_pixels = 11;
  full.stats.inside = {10, 30.0f, 33.5f, 31.25f, 0.5f};
  full.stats.ring = {20, 21.0f, 23.0f, 22.0f, 0.25f};

  TemperatureStatsRow no_ring;
  no_ring.polygon_index = 1;
  no_ring.class_id = 0;
  no_ring.class_name = "foot, left \"L\"";
  no_ring.stats.covered_pixels = 1;
  no_ring.stats.inside = {1, 29.0f, 29.0f, 29.0f, 0.0f};

  const auto lines = Lines(FormatTemperatureStatsCsv({full, no_ring}, Context()));
  ASSERT_EQ(lines.size(), 3u);
  EXPECT_EQ(lines[0],
            "image,polygon_index,class_id,class_name,covered_pixels,valid_pixels,t_min,t_max,"
            "t_mean,t_std,ring_pixels,ring_mean,delta_t,temperature_source,ring_gap_px,"
            "ring_width_px");
  EXPECT_EQ(lines[1],
            "frame_01.png,0,1,leg,11,10,30.000,33.500,31.250,0.500,20,22.000,9.250,file,2.000,"
            "5.000");
  EXPECT_EQ(lines[2],
            "frame_01.png,1,0,\"foot, left \"\"L\"\"\",1,1,29.000,29.000,29.000,0.000,0,,,file,"
            "2.000,5.000");
}

TEST(TemperatureStatsCsvTest, EmptyPolygonHasEmptyTemperatureColumns)
{
  TemperatureStatsRow empty;
  empty.polygon_index = 3;
  auto context = Context();
  context.temperature_source = "grey";
  const auto lines = Lines(FormatTemperatureStatsCsv({empty}, context));
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_EQ(lines[1], "frame_01.png,3,0,,0,0,,,,,0,,,grey,2.000,5.000");
}

TEST(TemperatureStatsCsvTest, RingMeanWithoutInsideHasNoDeltaT)
{
  TemperatureStatsRow row;
  row.polygon_index = 1;
  row.stats.ring.count = 4;
  row.stats.ring.mean = 5.0f;
  const auto lines = Lines(FormatTemperatureStatsCsv({row}, Context()));
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_NE(lines[1].find(",0,,,,,4,5.000,,"), std::string::npos) << lines[1];
}

TEST(TemperatureStatsCsvTest, NoRowsGivesHeaderOnly)
{
  EXPECT_EQ(Lines(FormatTemperatureStatsCsv({}, Context())).size(), 1u);
}

TEST(TemperatureStatsCsvTest, DecimalPointIgnoresGlobalLocale)
{
  // Restores the global locale even if the formatter throws.
  struct GlobalLocaleGuard
  {
    std::locale previous;
    ~GlobalLocaleGuard() { std::locale::global(previous); }
  } guard{std::locale::global(std::locale(std::locale::classic(), new CommaDecimal))};
  TemperatureStatsRow row;
  row.stats.covered_pixels = 1;
  row.stats.inside = {1, 36.6f, 36.6f, 36.6f, 0.0f};
  const auto lines = Lines(FormatTemperatureStatsCsv({row}, Context()));
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_NE(lines[1].find(",36.600,36.600,36.600,0.000,"), std::string::npos) << lines[1];
}

TEST(TemperatureStatsCsvTest, PixelValuesHaveNeutralColumnsAndAUnit)
{
  TemperatureStatsRow row;
  row.class_name = "field";
  row.stats.covered_pixels = 11;
  row.stats.inside = {10, 0.00012f, 15713.0f, 0.5f, 0.25f};
  row.stats.ring = {20, 0.0f, 1.0f, 0.25f, 0.1f};
  auto context = Context();
  context.image = "a.tif";
  context.pixel_value_unit = "W/m2, sr";
  const auto lines = Lines(FormatTemperatureStatsCsv({row}, context));
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_EQ(lines[0],
            "image,polygon_index,class_id,class_name,covered_pixels,valid_pixels,value_min,"
            "value_max,value_mean,value_std,ring_pixels,ring_mean,delta,value_source,ring_gap_px,"
            "ring_width_px,unit");
  EXPECT_EQ(lines[1],
            "a.tif,0,0,field,11,10,0.00012,15713,0.5,0.25,20,0.25,0.25,file,2,5,"
            "\"W/m2, sr\"");
}
