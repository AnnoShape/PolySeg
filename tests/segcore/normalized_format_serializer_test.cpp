#include <gtest/gtest.h>
#include <segcore/normalized_format_serializer.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

using namespace segcore;

static Segment MakeTriangle(SegmentId id, int class_id = 0)
{
  Segment s;
  s.id = id;
  s.class_id = class_id;
  s.points = {{100, 200}, {300, 400}, {500, 600}};
  return s;
}

TEST(YoloSerializerTest, SerializeSingleSegment)
{
  std::vector<Segment> segs = {MakeTriangle(1)};
  std::string out = SegmentsToNormalizedFormat(segs, 1000, 1000);
  EXPECT_EQ(out, "0 0.100000 0.200000 0.300000 0.400000 0.500000 0.600000\n");
}

TEST(YoloSerializerTest, SerializeMultipleSegments)
{
  Segment s1 = MakeTriangle(1, 0);
  Segment s2 = MakeTriangle(2, 1);
  std::string out = SegmentsToNormalizedFormat({s1, s2}, 1000, 1000);
  EXPECT_EQ(out,
            "0 0.100000 0.200000 0.300000 0.400000 0.500000 0.600000\n"
            "1 0.100000 0.200000 0.300000 0.400000 0.500000 0.600000\n");
}

TEST(YoloSerializerTest, SkipsSegmentWithFewPoints)
{
  Segment s;
  s.id = 1;
  s.points = {{10, 20}, {30, 40}};
  std::string out = SegmentsToNormalizedFormat({s}, 1000, 1000);
  EXPECT_TRUE(out.empty());
}

TEST(YoloDeserializerTest, DeserializeValidLine)
{
  std::string text = "0 0.100 0.200 0.300 0.400 0.500 0.600\n";
  auto segs = NormalizedFormatToSegments(text, 1000, 1000);
  ASSERT_EQ(segs.size(), 1u);
  EXPECT_EQ(segs[0].class_id, 0);
  ASSERT_EQ(segs[0].points.size(), 3u);
  EXPECT_EQ(segs[0].points[0].x, 100);
  EXPECT_EQ(segs[0].points[0].y, 200);
}

TEST(YoloDeserializerTest, SkipsLineTooShort)
{
  std::string text = "0 0.1 0.2 0.3 0.4\n";
  auto segs = NormalizedFormatToSegments(text, 1000, 1000);
  EXPECT_TRUE(segs.empty());
}

TEST(YoloSerializerTest, RoundTrip)
{
  std::vector<Segment> original = {MakeTriangle(1, 2)};
  int w = 1000;
  int h = 1000;
  std::string serialized = SegmentsToNormalizedFormat(original, w, h);
  auto deserialized = NormalizedFormatToSegments(serialized, w, h);
  ASSERT_EQ(deserialized.size(), 1u);
  EXPECT_EQ(deserialized[0].class_id, original[0].class_id);
  ASSERT_EQ(deserialized[0].points.size(), original[0].points.size());
  for (size_t i = 0; i < original[0].points.size(); ++i)
  {
    EXPECT_EQ(deserialized[0].points[i].x, original[0].points[i].x);
    EXPECT_EQ(deserialized[0].points[i].y, original[0].points[i].y);
  }
}

// Coordinates that are not evenly divisible by image dimensions.
// With 3 decimal places + truncation these would drift by 1px per save/load cycle:
//   105/640 = 0.164062... -> "0.164" -> int(104.96) = 104  (drift)
//   100/480 = 0.208333... -> "0.208" -> int(99.84)  = 99   (drift)
//   160/480 = 0.333333... -> "0.333" -> int(159.84) = 159  (drift)
// Coordinates are continuous (not rounded to pixels on load), so the first save can move a point
// by at most half of the last printed decimal: 0.5e-6 * image size.
TEST(YoloSerializerTest, RoundTripNonDivisibleCoordinates)
{
  Segment s;
  s.id = 1;
  s.class_id = 0;
  s.points = {{105, 100}, {171, 160}, {320, 399}};

  const int w = 640;
  const int h = 480;

  std::string serialized = SegmentsToNormalizedFormat({s}, w, h);
  auto deserialized = NormalizedFormatToSegments(serialized, w, h);

  ASSERT_EQ(deserialized.size(), 1u);
  ASSERT_EQ(deserialized[0].points.size(), s.points.size());
  for (size_t i = 0; i < s.points.size(); ++i)
  {
    EXPECT_NEAR(deserialized[0].points[i].x, s.points[i].x, 0.5e-6 * w + 1e-9);
    EXPECT_NEAR(deserialized[0].points[i].y, s.points[i].y, 0.5e-6 * h + 1e-9);
  }
}

// Simulates navigating away and back to the same image multiple times.
// Each cycle: serialize current points, then deserialize back.
// Points must be identical after every cycle - no accumulated drift.
TEST(YoloSerializerTest, RoundTripStableAcrossMultipleCycles)
{
  Segment s;
  s.id = 1;
  s.class_id = 0;
  s.points = {{105, 100}, {171, 160}, {320, 399}};

  const int w = 640;
  const int h = 480;

  std::string text = SegmentsToNormalizedFormat({s}, w, h);
  auto after_first = NormalizedFormatToSegments(text, w, h);
  ASSERT_EQ(after_first.size(), 1u);

  for (int cycle = 0; cycle < 5; ++cycle)
  {
    text = SegmentsToNormalizedFormat(after_first, w, h);
    auto after_cycle = NormalizedFormatToSegments(text, w, h);
    ASSERT_EQ(after_cycle.size(), 1u);
    ASSERT_EQ(after_cycle[0].points.size(), after_first[0].points.size());
    for (size_t i = 0; i < after_first[0].points.size(); ++i)
    {
      EXPECT_EQ(after_cycle[0].points[i].x, after_first[0].points[i].x)
          << "x drift at cycle " << cycle + 1 << ", point " << i;
      EXPECT_EQ(after_cycle[0].points[i].y, after_first[0].points[i].y)
          << "y drift at cycle " << cycle + 1 << ", point " << i;
    }
  }
}

// ---------------------------------------------------------------------------
// Pixel-edge convention and continuous coordinates (PS-007)
// ---------------------------------------------------------------------------

namespace
{

Segment MakeSegment(std::vector<Point2D> points, int class_id = 0)
{
  Segment s;
  s.id = 1;
  s.class_id = class_id;
  s.points = std::move(points);
  return s;
}

}  // namespace

TEST(NormalizedFormatConventionTest, ImageEdgesMapToZeroAndOne)
{
  // Corners of a 320x240 image: (0, 0) is the top-left corner of the first pixel, (w, h) the
  // bottom-right corner of the last one.
  const auto seg = MakeSegment({{0, 0}, {320, 0}, {320, 240}, {0, 240}});
  EXPECT_EQ(SegmentsToNormalizedFormat({seg}, 320, 240),
            "0 0.000000 0.000000 1.000000 0.000000 1.000000 1.000000 0.000000 1.000000\n");
}

TEST(NormalizedFormatConventionTest, PixelCentreIsHalfPixelFromItsCorner)
{
  // Centre of the last pixel column / row of a 320x240 image
  const auto seg = MakeSegment({{0.5, 0.5}, {319.5, 0.5}, {319.5, 239.5}});
  EXPECT_EQ(SegmentsToNormalizedFormat({seg}, 320, 240),
            "0 0.001563 0.002083 0.998437 0.002083 0.998437 0.997917\n");
}

TEST(NormalizedFormatConventionTest, SubPixelPositionsAreNotRoundedOnSave)
{
  const auto seg = MakeSegment({{10.25, 20.75}, {100.5, 20.0}, {50.125, 200.0}});
  EXPECT_EQ(SegmentsToNormalizedFormat({seg}, 320, 240),
            "0 0.032031 0.086458 0.314063 0.083333 0.156641 0.833333\n");
}

TEST(NormalizedFormatConventionTest, NegativeZeroIsWrittenAsZero)
{
  // -0.0 and values that round to zero from below are written as 0.000000 (integer pixels of
  // earlier versions never produced -0.000000)
  const auto seg = MakeSegment({{-0.0, -1e-7 * 240}, {-0.0001, 10}, {160, -0.0}});
  EXPECT_EQ(SegmentsToNormalizedFormat({seg}, 320, 240),
            "0 0.000000 0.000000 0.000000 0.041667 0.500000 0.000000\n");
  EXPECT_EQ(SegmentsToNormalizedBoxes({seg}, 320, 240), "0 0.250000 0.020833 0.500000 0.041667\n");
  // A real negative value keeps its sign
  EXPECT_EQ(SegmentsToNormalizedFormat({MakeSegment({{-3.2, 0}, {10, 0}, {10, 10}})}, 320, 240),
            "0 -0.010000 0.000000 0.031250 0.000000 0.031250 0.041667\n");
}

TEST(NormalizedFormatConventionTest, LoadDoesNotQuantizeToPixels)
{
  auto segs = NormalizedFormatToSegments("3 0.100001 0.5 0.999999 0.25 1.0 1.0\n", 320, 240);
  ASSERT_EQ(segs.size(), 1u);
  EXPECT_EQ(segs[0].class_id, 3);
  ASSERT_EQ(segs[0].points.size(), 3u);
  EXPECT_DOUBLE_EQ(segs[0].points[0].x, 0.100001 * 320);
  EXPECT_DOUBLE_EQ(segs[0].points[0].y, 120.0);
  EXPECT_DOUBLE_EQ(segs[0].points[1].x, 0.999999 * 320);
  EXPECT_DOUBLE_EQ(segs[0].points[2].x, 320.0);
  EXPECT_DOUBLE_EQ(segs[0].points[2].y, 240.0);
}

// Old label files (written by the integer-pixel version or by plugins) must survive
// load -> save byte for byte: old -> new -> old is identical at 6 decimals.
TEST(NormalizedFormatConventionTest, OldFileRoundTripIsIdenticalAtSixDecimals)
{
  const std::string old_text =
      "0 0.164062 0.208333 0.267188 0.333333 0.500000 0.831250\n"
      "1 0.000000 0.000000 0.996875 0.000000 0.996875 0.995833 0.000000 0.995833\n"
      "2 0.123457 0.987654 0.333333 0.666667 0.999999 0.000001\n";
  const std::pair<int, int> sizes[] = {{320, 240}, {640, 480}, {1920, 1080}, {333, 177}, {1, 1}};
  for (const auto& [w, h] : sizes)
  {
    const auto segs = NormalizedFormatToSegments(old_text, w, h);
    ASSERT_EQ(segs.size(), 3u);
    EXPECT_EQ(SegmentsToNormalizedFormat(segs, w, h), old_text) << w << "x" << h;
  }
}

TEST(NormalizedFormatConventionTest, RandomSixDecimalValuesRoundTripExactly)
{
  // Deterministic LCG: every 6-decimal value in [0, 1] must be reproduced for typical and odd
  // image sizes.
  uint32_t state = 12345u;
  auto next_value = [&state]()
  {
    state = state * 1664525u + 1013904223u;
    return (state >> 8) % 1000001u;  // 0 .. 1000000 -> 0.000000 .. 1.000000
  };
  const std::pair<int, int> sizes[] = {{320, 240}, {640, 480}, {1920, 1080}, {333, 177}};
  for (const auto& [w, h] : sizes)
  {
    std::string text;
    for (int line = 0; line < 200; ++line)
    {
      text += std::to_string(line % 5);
      for (int k = 0; k < 16; ++k)
      {
        char buf[16];
        const uint32_t v = next_value();
        std::snprintf(buf, sizeof(buf), " %u.%06u", v / 1000000u, v % 1000000u);
        text += buf;
      }
      text += '\n';
    }
    const auto segs = NormalizedFormatToSegments(text, w, h);
    ASSERT_EQ(segs.size(), 200u);
    EXPECT_EQ(SegmentsToNormalizedFormat(segs, w, h), text) << w << "x" << h;
  }
}

TEST(YoloDeserializerTest, SkipsLineWithNonFiniteCoordinate)
{
  const std::string text =
      "0 0.1 0.2 nan 0.4 0.5 0.6\n"
      "0 0.1 0.2 0.3 inf 0.5 0.6\n"
      "0 0.1 0.2 0.3 -infinity 0.5 0.6\n"
      "1 0.1 0.2 0.3 0.4 0.5 0.6\n";
  auto segs = NormalizedFormatToSegments(text, 100, 100);
  ASSERT_EQ(segs.size(), 1u);
  EXPECT_EQ(segs[0].class_id, 1);
  EXPECT_EQ(segs[0].id, 1u);
}

// A finite but huge coordinate used to be cast to int out of range (UB,
// INT_MIN in practice) and then overflowed the canvas drawing arithmetic.
TEST(YoloDeserializerTest, SkipsLineWithOutOfRangeCoordinate)
{
  const std::string text =
      "0 1e308 0.2 0.3 0.4 0.5 0.6\n"
      "0 0.1 -1e308 0.3 0.4 0.5 0.6\n"
      "0 0.1 0.2 0.3 0.4 0.5 1e7\n"
      "1 0.1 0.2 0.3 0.4 -0.5 1.5\n";
  auto segs = NormalizedFormatToSegments(text, 100, 100);
  ASSERT_EQ(segs.size(), 1u);
  EXPECT_EQ(segs[0].class_id, 1);
  EXPECT_EQ(segs[0].points[2].x, -50);
  EXPECT_EQ(segs[0].points[2].y, 150);
}

TEST(YoloDeserializerTest, SkipsLineWithPartiallyNumericToken)
{
  const std::string text =
      "0 0.1 0.2 0,3 0.4 0.5 0.6\n"
      "0 0.1 0.2 0.3abc 0.4 0.5 0.6\n"
      "0x 0.1 0.2 0.3 0.4 0.5 0.6\n"
      "2 0.1 0.2 0.3 0.4 0.5 0.6\n";
  auto segs = NormalizedFormatToSegments(text, 100, 100);
  ASSERT_EQ(segs.size(), 1u);
  EXPECT_EQ(segs[0].class_id, 2);
}

TEST(YoloDeserializerTest, AcceptsLeadingPlusAndExponent)
{
  auto segs = NormalizedFormatToSegments("+4 +0.1 2e-1 0.3 0.4 0.5 0.6\n", 100, 100);
  ASSERT_EQ(segs.size(), 1u);
  EXPECT_EQ(segs[0].class_id, 4);
  EXPECT_DOUBLE_EQ(segs[0].points[0].x, 10.0);
  EXPECT_DOUBLE_EQ(segs[0].points[0].y, 20.0);
}

// Byte-exact output of the default precision: this is the label file contract.
TEST(NormalizedPrecisionTest, DefaultPrecisionMatchesExplicitSix)
{
  std::vector<Segment> segs = {MakeTriangle(1, 3)};
  EXPECT_EQ(SegmentsToNormalizedFormat(segs, 640, 480),
            SegmentsToNormalizedFormat(segs, 640, 480, 6));
  EXPECT_EQ(kDefaultNormalizedPrecision, 6);
}

TEST(NormalizedPrecisionTest, CustomPrecisionChangesDecimals)
{
  std::vector<Segment> segs = {MakeTriangle(1)};
  EXPECT_EQ(SegmentsToNormalizedFormat(segs, 1000, 1000, 3),
            "0 0.100 0.200 0.300 0.400 0.500 0.600\n");
  EXPECT_EQ(SegmentsToNormalizedFormat(segs, 1000, 1000, 10),
            "0 0.1000000000 0.2000000000 0.3000000000 0.4000000000 0.5000000000 0.6000000000\n");
}

TEST(NormalizedPrecisionTest, PrecisionRoundsToNearest)
{
  Segment s;
  s.points = {{1, 2}, {2, 1}, {2, 2}};
  // 1/3 = 0.333..., 2/3 = 0.666...
  EXPECT_EQ(SegmentsToNormalizedFormat({s}, 3, 3, 3), "0 0.333 0.667 0.667 0.333 0.667 0.667\n");
}

TEST(NormalizedPrecisionTest, ClampHelperRange)
{
  EXPECT_EQ(kMinNormalizedPrecision, 3);
  EXPECT_EQ(ClampNormalizedPrecision(0), 3);
  EXPECT_EQ(ClampNormalizedPrecision(2), 3);
  EXPECT_EQ(ClampNormalizedPrecision(3), 3);
  EXPECT_EQ(ClampNormalizedPrecision(6), 6);
  EXPECT_EQ(ClampNormalizedPrecision(10), 10);
  EXPECT_EQ(ClampNormalizedPrecision(11), 10);
}

TEST(NormalizedPrecisionTest, OutOfRangePrecisionIsClamped)
{
  std::vector<Segment> segs = {MakeTriangle(1)};
  EXPECT_EQ(SegmentsToNormalizedFormat(segs, 1000, 1000, -4),
            SegmentsToNormalizedFormat(segs, 1000, 1000, kMinNormalizedPrecision));
  EXPECT_EQ(SegmentsToNormalizedFormat(segs, 1000, 1000, 99),
            SegmentsToNormalizedFormat(segs, 1000, 1000, kMaxNormalizedPrecision));
}

// Vertices on the image border normalize to exactly 0 and 1.
TEST(NormalizedEdgeValuesTest, BorderVerticesSerializeAsZeroAndOne)
{
  Segment s;
  s.class_id = 1;
  s.points = {{0, 0}, {640, 0}, {640, 480}, {0, 480}};
  EXPECT_EQ(SegmentsToNormalizedFormat({s}, 640, 480),
            "1 0.000000 0.000000 1.000000 0.000000 1.000000 1.000000 0.000000 1.000000\n");
}

TEST(NormalizedEdgeValuesTest, BorderVerticesRoundTrip)
{
  Segment s;
  s.points = {{0, 0}, {639, 0}, {640, 479}, {0, 480}};
  // Every accepted precision keeps every vertex of a 640x480 image.
  for (int precision : {kMinNormalizedPrecision, 6, kMaxNormalizedPrecision})
  {
    auto back =
        NormalizedFormatToSegments(SegmentsToNormalizedFormat({s}, 640, 480, precision), 640, 480);
    ASSERT_EQ(back.size(), 1u) << precision;
    ASSERT_EQ(back[0].points.size(), s.points.size()) << precision;
    // Loading does not round to pixels: each vertex is within half a unit of
    // the last written decimal, and the image edges stay exact.
    const double step = 0.5 * std::pow(10.0, -precision);
    for (size_t i = 0; i < s.points.size(); ++i)
    {
      EXPECT_NEAR(back[0].points[i].x, s.points[i].x, step * 640) << precision << " " << i;
      EXPECT_NEAR(back[0].points[i].y, s.points[i].y, step * 480) << precision << " " << i;
    }
    EXPECT_EQ(back[0].points[0], (Point2D{0, 0})) << precision;
    EXPECT_EQ(back[0].points[2].x, 640.0) << precision;
    EXPECT_EQ(back[0].points[3].y, 480.0) << precision;
  }
}

TEST(NormalizedEdgeValuesTest, ReadsZeroAndOneInAnyNotation)
{
  auto segs = NormalizedFormatToSegments("0 0 0 1 0 1.0 1e0\n", 320, 240);
  ASSERT_EQ(segs.size(), 1u);
  EXPECT_EQ(segs[0].points[0], (Point2D{0, 0}));
  EXPECT_EQ(segs[0].points[1], (Point2D{320, 0}));
  EXPECT_EQ(segs[0].points[2], (Point2D{320, 240}));
}

// Every integer pixel of a 320x240 image (camera A) survives a round trip at
// the default precision within the resolution of the file, and saving the
// loaded polygon again gives the same text, so saving never moves a vertex.
TEST(NormalizedRoundTripTest, EveryPixelOfSmallImageRoundTrips)
{
  const int w = 320;
  const int h = 240;
  Segment s;
  for (int x = 0; x <= w; ++x)
  {
    s.points.push_back({x, (x * 7) % (h + 1)});
  }
  const std::string text = SegmentsToNormalizedFormat({s}, w, h);
  auto back = NormalizedFormatToSegments(text, w, h);
  ASSERT_EQ(back.size(), 1u);
  ASSERT_EQ(back[0].points.size(), s.points.size());
  for (size_t i = 0; i < s.points.size(); ++i)
  {
    EXPECT_NEAR(back[0].points[i].x, s.points[i].x, 0.5e-6 * w) << i;
    EXPECT_NEAR(back[0].points[i].y, s.points[i].y, 0.5e-6 * h) << i;
  }
  // Saving again reproduces the file, so repeated saves never move a vertex.
  EXPECT_EQ(SegmentsToNormalizedFormat(back, w, h), text);
}

TEST(NormalizedBoxesTest, CenterAndSizeOfBoundingBox)
{
  Segment s;
  s.class_id = 2;
  s.points = {{100, 200}, {300, 200}, {300, 600}, {100, 600}};
  EXPECT_EQ(SegmentsToNormalizedBoxes({s}, 1000, 1000), "2 0.200000 0.400000 0.200000 0.400000\n");
}

TEST(NormalizedBoxesTest, FullImageBoxIsHalfAndOne)
{
  Segment s;
  s.points = {{0, 0}, {320, 0}, {320, 240}, {0, 240}};
  EXPECT_EQ(SegmentsToNormalizedBoxes({s}, 320, 240, 3), "0 0.500 0.500 1.000 1.000\n");
}

TEST(NormalizedBoxesTest, SkipsDegenerateAndKeepsOrder)
{
  Segment a = MakeTriangle(1, 0);
  Segment b;
  b.points = {{1, 1}, {2, 2}};
  Segment c = MakeTriangle(3, 5);
  const std::string out = SegmentsToNormalizedBoxes({a, b, c}, 1000, 1000, 3);
  EXPECT_EQ(out, "0 0.300 0.400 0.400 0.400\n5 0.300 0.400 0.400 0.400\n");
}

TEST(NormalizedBoxesTest, ZeroImageSizeGivesNoOutput)
{
  std::vector<Segment> segs = {MakeTriangle(1)};
  EXPECT_EQ(SegmentsToNormalizedBoxes(segs, 0, 100), "");
  EXPECT_EQ(SegmentsToNormalizedFormat(segs, 100, 0), "");
}

// PS-904: every line that is not read exactly is reported with its 1-based
// line number and reason; what is accepted does not change.
TEST(YoloDeserializerTest, ReportsEachUnreadableLine)
{
  const std::string text =
      "0 0.1 0.2 0.3 0.4 0.5 0.6\n"      // 1 ok
      "\n"                               // 2 blank, not an issue
      "   \t\n"                          // 3 blank, not an issue
      "0 0.5 0.5 0.2 0.3\n"              // 4 YOLO box line
      "x 0.1 0.2 0.3 0.4 0.5 0.6\n"      // 5
      "0 0.1 abc 0.3 0.4 0.5 0.6\n"      // 6
      "0 0.1 0.2 1e308 0.4 0.5 0.6\n"    // 7
      "1 0.1 0.2 0.3 0.4 0.5 0.6 0.7\n"  // 8 trailing token dropped, line kept
      "2 0.1 0.2 0.3 0.4 0.5 0.6";       // 9 ok, no final newline
  NormalizedParseReport report;
  const auto segs = NormalizedFormatToSegments(text, 100, 100, &report);
  EXPECT_EQ(segs.size(), NormalizedFormatToSegments(text, 100, 100).size());
  ASSERT_EQ(segs.size(), 3u);
  EXPECT_EQ(segs[1].class_id, 1);
  EXPECT_EQ(segs[1].points.size(), 3u);

  using Issue = NormalizedLineIssue;
  const std::vector<std::pair<int, Issue>> expected = {{4, Issue::kTooFewPoints},
                                                       {5, Issue::kInvalidClassId},
                                                       {6, Issue::kInvalidCoordinate},
                                                       {7, Issue::kCoordinateOutOfRange},
                                                       {8, Issue::kOddCoordinateCount}};
  ASSERT_EQ(report.diagnostics.size(), expected.size());
  for (size_t i = 0; i < expected.size(); ++i)
  {
    EXPECT_EQ(report.diagnostics[i].line_number, expected[i].first) << i;
    EXPECT_EQ(report.diagnostics[i].issue, expected[i].second) << i;
  }
  EXPECT_FALSE(report.IsLossless());
  EXPECT_EQ(report.SkippedLineCount(), 4);
}

TEST(YoloDeserializerTest, ReportIsEmptyForWrittenFiles)
{
  const std::string text = SegmentsToNormalizedFormat({MakeTriangle(1), MakeTriangle(2, 3)}, 1000,
                                                      1000);
  NormalizedParseReport report;
  EXPECT_EQ(NormalizedFormatToSegments(text, 1000, 1000, &report).size(), 2u);
  EXPECT_TRUE(report.IsLossless());
  EXPECT_EQ(report.SkippedLineCount(), 0);
  EXPECT_EQ(DescribeParseReport(report), "");
}

TEST(YoloDeserializerTest, DescribeParseReportLimitsTheList)
{
  NormalizedParseReport report;
  NormalizedFormatToSegments("0 1\n0 1\n0 1\n1 0.1 0.2 0.3 0.4 0.5 0.6 0.7\n", 10, 10, &report);
  EXPECT_EQ(DescribeParseReport(report, 2),
            "line 1: too few points; line 2: too few points; ...and 2 more");
  EXPECT_EQ(DescribeParseReport(report, 0), "...and 4 more");
  const std::string all = DescribeParseReport(report, 10);
  EXPECT_NE(all.find("; line 4: odd number of coordinates, last token ignored"), std::string::npos)
      << all;
  EXPECT_EQ(all.find("more"), std::string::npos) << all;
}
