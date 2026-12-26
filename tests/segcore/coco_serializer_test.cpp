#include <gtest/gtest.h>
#include <segcore/coco_serializer.h>
#include <segcore/normalized_format_serializer.h>

using namespace segcore;

namespace
{

Segment MakeSegment(int class_id, std::vector<Point2D> points)
{
  Segment s;
  s.class_id = class_id;
  s.points = std::move(points);
  return s;
}

}  // namespace

TEST(CocoSerializerTest, EmptyDocumentHasAllSections)
{
  EXPECT_EQ(ToCocoJson({}, {}),
            "{\n"
            "  \"info\": {\"description\": \"\", \"version\": \"1.0\"},\n"
            "  \"licenses\": [],\n"
            "  \"images\": [],\n"
            "  \"annotations\": [],\n"
            "  \"categories\": []\n"
            "}\n");
}

TEST(CocoSerializerTest, GoldenDocument)
{
  CocoImage a;
  a.id = 1;
  a.file_name = "a.png";
  a.width = 320;
  a.height = 240;
  a.segments = {MakeSegment(0, {{10, 20}, {30, 20}, {30, 50}}),
                MakeSegment(2, {{0, 0}, {320, 0}, {320, 240}, {0, 240}})};
  CocoImage b;
  b.id = 2;
  b.file_name = "b.png";
  b.width = 640;
  b.height = 480;

  const std::string json = ToCocoJson({a, b}, {{0, "leg"}, {2, "other"}}, "Thermal");
  EXPECT_EQ(json,
            "{\n"
            "  \"info\": {\"description\": \"Thermal\", \"version\": \"1.0\"},\n"
            "  \"licenses\": [],\n"
            "  \"images\": [\n"
            "    {\"id\": 1, \"file_name\": \"a.png\", \"width\": 320, \"height\": 240},\n"
            "    {\"id\": 2, \"file_name\": \"b.png\", \"width\": 640, \"height\": 480}\n"
            "  ],\n"
            "  \"annotations\": [\n"
            "    {\"id\": 1, \"image_id\": 1, \"category_id\": 0, \"segmentation\": [[10, 20, 30, "
            "20, 30, 50]], \"bbox\": [10, 20, 20, 30], \"area\": 300.0, \"iscrowd\": 0},\n"
            "    {\"id\": 2, \"image_id\": 1, \"category_id\": 2, \"segmentation\": [[0, 0, 320, "
            "0, 320, 240, 0, 240]], \"bbox\": [0, 0, 320, 240], \"area\": 76800.0, \"iscrowd\": "
            "0}\n"
            "  ],\n"
            "  \"categories\": [\n"
            "    {\"id\": 0, \"name\": \"leg\", \"supercategory\": \"\"},\n"
            "    {\"id\": 2, \"name\": \"other\", \"supercategory\": \"\"}\n"
            "  ]\n"
            "}\n");
}

TEST(CocoSerializerTest, AnnotationIdsContinueAcrossImagesAndSkipDegenerate)
{
  CocoImage a;
  a.id = 7;
  a.segments = {MakeSegment(0, {{0, 0}, {1, 1}}), MakeSegment(0, {{0, 0}, {4, 0}, {0, 4}})};
  CocoImage b;
  b.id = 9;
  b.segments = {MakeSegment(1, {{0, 0}, {2, 0}, {0, 2}})};
  const std::string json = ToCocoJson({a, b}, {});
  EXPECT_NE(json.find("{\"id\": 1, \"image_id\": 7,"), std::string::npos);
  EXPECT_NE(json.find("{\"id\": 2, \"image_id\": 9,"), std::string::npos);
  EXPECT_EQ(json.find("\"id\": 3,"), std::string::npos);
}

TEST(CocoSerializerTest, HalfPixelAreaIsExact)
{
  CocoImage a;
  a.id = 1;
  a.segments = {MakeSegment(0, {{0, 0}, {1, 0}, {0, 3}})};
  EXPECT_NE(ToCocoJson({a}, {}).find("\"area\": 1.5,"), std::string::npos);
}

TEST(CocoSerializerTest, SubPixelVerticesAreWrittenExactly)
{
  CocoImage a;
  a.id = 1;
  a.segments = {MakeSegment(0, {{10.25, 20.5}, {30.125, 20.5}, {10.25, 50.75}})};
  const std::string json = ToCocoJson({a}, {});
  EXPECT_NE(json.find("\"segmentation\": [[10.25, 20.5, 30.125, 20.5, 10.25, 50.75]]"),
            std::string::npos)
      << json;
  EXPECT_NE(json.find("\"bbox\": [10.25, 20.5, 19.875, 30.25]"), std::string::npos) << json;
  // 19.875 * 30.25 / 2, not truncated to whole pixels
  EXPECT_NE(json.find("\"area\": 300.609375,"), std::string::npos) << json;
}

TEST(CocoSerializerTest, LargeAreaIsNotInExponentNotation)
{
  CocoImage a;
  a.id = 1;
  a.segments = {MakeSegment(0, {{0, 0}, {1000, 0}, {1000, 100}, {0, 100}}),
                MakeSegment(0, {{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}})};
  const std::string json = ToCocoJson({a}, {});
  EXPECT_NE(json.find("\"area\": 100000.0,"), std::string::npos) << json;
  EXPECT_NE(json.find("\"area\": 1000000.0,"), std::string::npos) << json;
  EXPECT_EQ(json.find("e+"), std::string::npos) << json;
}

// Integer vertices saved to a label file and read back (238.99992 for 239 at
// h = 240) give the same COCO text as the integer vertices themselves.
TEST(CocoSerializerTest, LabelFileRoundTripGivesIntegerCoordinates)
{
  const std::pair<int, int> sizes[] = {{320, 240}, {3000, 2000}};
  for (const auto& [w, h] : sizes)
  {
    CocoImage original;
    original.id = 1;
    original.width = w;
    original.height = h;
    original.segments = {MakeSegment(0, {{0, 0}, {w - 1, 7}, {w - 1, h - 1}, {13, h - 1}}),
                         MakeSegment(1, {{w / 3, h / 7}, {w / 2, h / 3}, {w / 5, h / 2}})};
    CocoImage loaded = original;
    loaded.segments =
        NormalizedFormatToSegments(SegmentsToNormalizedFormat(original.segments, w, h), w, h);
    ASSERT_EQ(loaded.segments.size(), 2u);
    bool noisy = false;
    for (size_t i = 0; i < 2; ++i)
      noisy = noisy || loaded.segments[i].points != original.segments[i].points;
    EXPECT_TRUE(noisy) << "the file must add rounding noise";
    const std::string expected = ToCocoJson({original}, {});
    EXPECT_EQ(ToCocoJson({loaded}, {}), expected) << w << "x" << h;
    EXPECT_NE(expected.find(std::to_string(h - 1) + "]]"), std::string::npos) << expected;
  }
}

TEST(JsonQuoteTest, EscapesSpecialCharacters)
{
  EXPECT_EQ(JsonQuote("plain"), "\"plain\"");
  EXPECT_EQ(JsonQuote("a\"b\\c"), "\"a\\\"b\\\\c\"");
  EXPECT_EQ(JsonQuote("x\ny\tz"), "\"x\\ny\\tz\"");
  EXPECT_EQ(JsonQuote(std::string("\x01", 1)), "\"\\u0001\"");
  EXPECT_EQ(JsonQuote("\b\f\r"), "\"\\b\\f\\r\"");
  EXPECT_EQ(JsonQuote(std::string("\x1f", 1)), "\"\\u001f\"");
}

TEST(JsonQuoteTest, PassesUtf8Through)
{
  // Two-byte UTF-8 sequence (U+00E9) inside an ASCII name.
  const std::string name = "caf\xc3\xa9_leg";
  EXPECT_EQ(JsonQuote(name), "\"" + name + "\"");
}
