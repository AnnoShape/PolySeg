#include <gtest/gtest.h>
#include <segcore/normalized_format_serializer.h>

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
    EXPECT_EQ(deserialized[0].points[i].x, s.points[i].x);
    EXPECT_EQ(deserialized[0].points[i].y, s.points[i].y);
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
  EXPECT_EQ(segs[0].points[0].x, 10);
  EXPECT_EQ(segs[0].points[0].y, 20);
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
    EXPECT_EQ(back[0].points, s.points) << precision;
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
// the default precision, so saving never moves a vertex.
TEST(NormalizedRoundTripTest, EveryPixelOfSmallImageRoundTrips)
{
  const int w = 320;
  const int h = 240;
  Segment s;
  for (int x = 0; x <= w; ++x)
  {
    s.points.push_back({x, (x * 7) % (h + 1)});
  }
  auto back = NormalizedFormatToSegments(SegmentsToNormalizedFormat({s}, w, h), w, h);
  ASSERT_EQ(back.size(), 1u);
  EXPECT_EQ(back[0].points, s.points);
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
