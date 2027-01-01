#include <edgefit/temperature_file.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <utility>

using edgefit::GrayToTemperature;
using edgefit::ParseTemperatureText;

TEST(TemperatureFileTest, WhitespaceMatrix)
{
  auto m = ParseTemperatureText("21.5 22.0 22.5\n30.1 31.2 32.3\n", 3, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 3);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[4], 31.2f);
}

TEST(TemperatureFileTest, DecimalCommaAndSemicolons)
{
  auto m = ParseTemperatureText("21,5;22,0;22,5\r\n30,1;31,2;32,3\r\n", 3, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_FLOAT_EQ(m.values[0], 21.5f);
  EXPECT_FLOAT_EQ(m.values[5], 32.3f);
}

TEST(TemperatureFileTest, DecimalCommaWithTabs)
{
  auto m = ParseTemperatureText("21,5\t22,0\n30,1\t31,2\n", 2, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_FLOAT_EQ(m.values[3], 31.2f);
}

TEST(TemperatureFileTest, CommaSeparatedDots)
{
  auto m = ParseTemperatureText("21.5,22.0\n30.1,31.2\n", 2, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_FLOAT_EQ(m.values[1], 22.0f);
}

TEST(TemperatureFileTest, TextHeaderIsSkipped)
{
  const std::string asc =
      "[Settings]\n"
      "Version=3\n"
      "ImageWidth=3\n"
      "Unit: C\n"
      "\n"
      "[Data]\n"
      "21.0 22.0 23.0\n"
      "24.0 25.0 26.0\n";
  auto m = ParseTemperatureText(asc, 3, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_FLOAT_EQ(m.values[0], 21.0f);
  EXPECT_FLOAT_EQ(m.values[5], 26.0f);
}

TEST(TemperatureFileTest, WidthHeightHeaderRow)
{
  auto m = ParseTemperatureText("3 2\n1 2 3\n4 5 6\n");
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 3);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[0], 1.0f);
}

TEST(TemperatureFileTest, RowIndexColumnIsDropped)
{
  auto m = ParseTemperatureText("0 20.0 21.0\n1 22.0 23.0\n", 2, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 2);
  EXPECT_FLOAT_EQ(m.values[0], 20.0f);
  EXPECT_FLOAT_EQ(m.values[3], 23.0f);
}

TEST(TemperatureFileTest, FlatListReshaped)
{
  auto m = ParseTemperatureText("1\n2\n3\n4\n5\n6\n", 3, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 3);
  EXPECT_FLOAT_EQ(m.values[5], 6.0f);
}

TEST(TemperatureFileTest, IrregularRowsRejected)
{
  std::string err;
  auto m = ParseTemperatureText("1 2 3\n4 5\n", 3, 2, &err);
  EXPECT_FALSE(m.IsValid());
  EXPECT_FALSE(err.empty());
}

TEST(TemperatureFileTest, NoNumbersRejected)
{
  std::string err;
  EXPECT_FALSE(ParseTemperatureText("hello\nworld\n", 0, 0, &err).IsValid());
}

TEST(TemperatureFileTest, MixedDecimalCommaWithTabs)
{
  std::string err;
  auto m = ParseTemperatureText("21,5\t22\n30\t31,2", 0, 0, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, 2);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[0], 21.5f);
  EXPECT_FLOAT_EQ(m.values[1], 22.0f);
  EXPECT_FLOAT_EQ(m.values[2], 30.0f);
  EXPECT_FLOAT_EQ(m.values[3], 31.2f);
}

TEST(TemperatureFileTest, MixedDecimalCommaWithSemicolons)
{
  std::string err;
  auto single = ParseTemperatureText("20,5;21;22,5", 0, 0, &err);
  ASSERT_TRUE(single.IsValid()) << err;
  EXPECT_EQ(single.width, 3);
  EXPECT_EQ(single.height, 1);
  EXPECT_FLOAT_EQ(single.values[0], 20.5f);
  EXPECT_FLOAT_EQ(single.values[1], 21.0f);
  EXPECT_FLOAT_EQ(single.values[2], 22.5f);

  auto m = ParseTemperatureText("20,5;21;22,5\n23;24,5;25\n", 0, 0, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, 3);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[4], 24.5f);
}

TEST(TemperatureFileTest, MixedDecimalCommaWithSpaces)
{
  std::string err;
  auto m = ParseTemperatureText("21,5 22\n30 31,2\n", 0, 0, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, 2);
  EXPECT_FLOAT_EQ(m.values[0], 21.5f);
  EXPECT_FLOAT_EQ(m.values[3], 31.2f);
}

TEST(TemperatureFileTest, SingleValuePerLineDecimalComma)
{
  std::string err;
  auto m = ParseTemperatureText("21,5\n22\n23,5\n24\n", 2, 2, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, 2);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[0], 21.5f);
  EXPECT_FLOAT_EQ(m.values[1], 22.0f);
  EXPECT_FLOAT_EQ(m.values[2], 23.5f);
  EXPECT_FLOAT_EQ(m.values[3], 24.0f);
}

TEST(TemperatureFileTest, IntegerCsvKeepsCommaSeparator)
{
  auto m = ParseTemperatureText("1,2,3\n4,5,6\n");
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 3);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[5], 6.0f);
}

TEST(TemperatureFileTest, TwoColumnIntegerCsvMatchingExpectedGrid)
{
  auto m = ParseTemperatureText("1,2\n3,4\n5,6\n", 2, 3);
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 2);
  EXPECT_EQ(m.height, 3);
  EXPECT_FLOAT_EQ(m.values[1], 2.0f);
  EXPECT_FLOAT_EQ(m.values[5], 6.0f);
}

TEST(TemperatureFileTest, NonFiniteValuesRejected)
{
  for (const char* bad : {"nan", "NaN", "inf", "-inf", "INF", "infinity", "1e39"})
  {
    std::string err;
    const std::string text = std::string("20 21\n22 ") + bad + "\n";
    EXPECT_FALSE(ParseTemperatureText(text, 2, 2, &err).IsValid()) << bad;
    EXPECT_NE(err.find("non-finite"), std::string::npos) << bad << ": " << err;
  }
}

TEST(TemperatureFileTest, NoDataMinus9999IsMissing)
{
  std::string err;
  auto m = ParseTemperatureText("20 -9999\n22 23\n", 2, 2, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.missing_count, 1u);
  EXPECT_FLOAT_EQ(m.values[1], 20.0f);
  EXPECT_FLOAT_EQ(m.values[3], 23.0f);
}

TEST(TemperatureFileTest, NoDataFloatLowestIsMissing)
{
  std::string err;
  auto m = ParseTemperatureText("-3.4028235e+38 21\n22 -1e31\n", 2, 2, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.missing_count, 2u);
  EXPECT_FLOAT_EQ(m.values[0], 21.0f);
  EXPECT_FLOAT_EQ(m.values[3], 21.0f);
}

TEST(TemperatureFileTest, AllNoDataRejected)
{
  std::string err;
  EXPECT_FALSE(ParseTemperatureText("-9999 -9999\n-9999 -9999\n", 2, 2, &err).IsValid());
  EXPECT_FALSE(err.empty());
}

TEST(TemperatureFileTest, WrappedRowsReshapedToExpectedSize)
{
  // 6x2 matrix written four values per line.
  std::string err;
  auto m = ParseTemperatureText("1 2 3 4\n5 6 7 8\n9 10 11 12\n", 6, 2, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, 6);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[6], 7.0f);
  EXPECT_FLOAT_EQ(m.values[11], 12.0f);
}

TEST(TemperatureFileTest, WidthHeightHeaderWithOneValuePerLine)
{
  std::string err;
  auto m = ParseTemperatureText("2 3\n1\n2\n3\n4\n5\n6\n", 0, 0, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, 2);
  EXPECT_EQ(m.height, 3);
  EXPECT_FLOAT_EQ(m.values[0], 1.0f);
  EXPECT_FLOAT_EQ(m.values[5], 6.0f);
}

TEST(TemperatureFileTest, Utf8BomDoesNotDropFirstRow)
{
  std::string err;
  auto m = ParseTemperatureText(
      "\xEF\xBB\xBF"
      "1 2\n3 4\n",
      0, 0, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[0], 1.0f);
}

TEST(TemperatureFileTest, OneBasedRowIndexColumnIsDropped)
{
  auto m = ParseTemperatureText("1 20.0 21.0\n2 22.0 23.0\n", 2, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 2);
  EXPECT_FLOAT_EQ(m.values[0], 20.0f);
}

TEST(TemperatureFileTest, FirstColumnThatIsNotAnIndexIsKept)
{
  // Width W+1 alone is not enough: the first column must count 0..H-1 or 1..H.
  auto m = ParseTemperatureText("5 20.0 21.0\n9 22.0 23.0\n", 2, 2);
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 3);
  EXPECT_FLOAT_EQ(m.values[0], 5.0f);
}

TEST(TemperatureFileTest, HugeHeaderValuesAreNotCast)
{
  std::string err;
  EXPECT_FALSE(ParseTemperatureText("1e30 1e30\n1 2 3\n4 5\n", 0, 0, &err).IsValid());
  EXPECT_FALSE(ParseTemperatureText("2.5 2\n1 2 3\n4 5\n", 0, 0, &err).IsValid());
}

TEST(TemperatureFileTest, DoubleSignRejected)
{
  std::string err;
  EXPECT_FALSE(ParseTemperatureText("+-5\n", 1, 1, &err).IsValid());
  EXPECT_FALSE(ParseTemperatureText("++5\n", 1, 1, &err).IsValid());
  auto m = ParseTemperatureText("+5 -6\n", 2, 1);
  ASSERT_TRUE(m.IsValid());
  EXPECT_FLOAT_EQ(m.values[0], 5.0f);
  EXPECT_FLOAT_EQ(m.values[1], -6.0f);
}

TEST(TemperatureFileTest, GrayMappingMatchesExport)
{
  auto t = GrayToTemperature({0, 255, 51}, 10.0f, 35.0f);
  EXPECT_FLOAT_EQ(t[0], 10.0f);
  EXPECT_FLOAT_EQ(t[1], 35.0f);
  EXPECT_NEAR(t[2], 15.0f, 1e-4f);
}

TEST(TemperatureFileTest, TransposedUniformRowsKeepOwnShape)
{
  // Expected 2x3, but the file holds 2 uniform rows of 3 values: not reshaped.
  std::string err;
  auto m = ParseTemperatureText("1 2 3\n4 5 6\n", 2, 3, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, 3);
  EXPECT_EQ(m.height, 2);
  EXPECT_FLOAT_EQ(m.values[3], 4.0f);
}

// The header says 4 x 3, the four lines are the columns of the image.
TEST(TemperatureFileTest, LinesWithColumnsAreTransposed)
{
  const std::string text = "4 3\n1 5 9\n2 6 10\n3 7 11\n4 8 12\n";
  for (const auto& [w, h] : {std::pair{0, 0}, std::pair{4, 3}})
  {
    std::string err;
    const auto m = ParseTemperatureText(text, w, h, &err);
    ASSERT_TRUE(m.IsValid()) << err;
    EXPECT_EQ(m.width, 4);
    EXPECT_EQ(m.height, 3);
    for (size_t i = 0; i < m.values.size(); ++i)
      EXPECT_FLOAT_EQ(m.values[i], static_cast<float>(i + 1)) << i;
  }
  // An image of the shape of the lines: the header names rows and columns
  std::string err;
  const auto as_written = ParseTemperatureText(text, 3, 4, &err);
  ASSERT_TRUE(as_written.IsValid()) << err;
  EXPECT_EQ(as_written.width, 3);
  EXPECT_FLOAT_EQ(as_written.values[1], 5.0f);
}

TEST(TemperatureFileTest, MissingCellOfAColumnFileIsFilledFromItsNeighbour)
{
  std::string err;
  const auto m = ParseTemperatureText("4 3\n1 1 1\n1 1 1\n9 9 9\n9 -9999 9\n", 0, 0, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.missing_count, 1u);
  EXPECT_FLOAT_EQ(m.values[7], 9.0f);
}

struct ShapeCase
{
  const char* name;
  const char* text;
  int expected_width;
  int expected_height;
  int width;
  int height;
};

class TemperatureFileShapeTest : public ::testing::TestWithParam<ShapeCase>
{
};

// Every input holds the values 1..N in row-major order.
TEST_P(TemperatureFileShapeTest, ShapeAndOrder)
{
  const ShapeCase& c = GetParam();
  std::string err;
  auto m = ParseTemperatureText(c.text, c.expected_width, c.expected_height, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.width, c.width);
  EXPECT_EQ(m.height, c.height);
  ASSERT_EQ(m.values.size(), static_cast<size_t>(c.width * c.height));
  for (size_t i = 0; i < m.values.size(); ++i)
    EXPECT_FLOAT_EQ(m.values[i], static_cast<float>(i + 1)) << i;
}

INSTANTIATE_TEST_SUITE_P(
    Shapes, TemperatureFileShapeTest,
    ::testing::Values(ShapeCase{"ExactGrid", "1 2 3\n4 5 6\n", 3, 2, 3, 2},
                      ShapeCase{"FlatListOneLine", "1 2 3 4 5 6\n", 3, 2, 3, 2},
                      ShapeCase{"OneValuePerLine", "1\n2\n3\n4\n5\n6\n", 3, 2, 3, 2},
                      ShapeCase{"WrappedNarrower", "1 2\n3 4\n5 6\n7 8\n9 10\n11 12\n", 4, 3, 4, 3},
                      ShapeCase{"WrappedWider", "1 2 3 4 5 6\n7 8 9 10 11 12\n", 4, 3, 4, 3},
                      ShapeCase{"Irregular", "1 2 3 4\n5 6\n", 3, 2, 3, 2},
                      // A file that is exactly H x W keeps its own shape (rows x cols as written).
                      ShapeCase{"ExactTranspose", "1 2\n3 4\n5 6\n", 3, 2, 2, 3}),
    [](const ::testing::TestParamInfo<ShapeCase>& case_info)
    { return std::string(case_info.param.name); });

TEST(TemperatureFileTest, NoDataFilledFromNearestValidCell)
{
  // The hole at (3, 1) borders the warm region; the global minimum (10) is far away.
  std::string err;
  auto m = ParseTemperatureText("10 11 30 31\n12 13 32 -9999\n14 15 33 34\n", 4, 3, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.missing_count, 1u);
  EXPECT_FLOAT_EQ(m.values[7], 31.0f);  // up neighbour visited first among distance-1 ties
}

TEST(TemperatureFileTest, NoDataBlockFilledByDistance)
{
  std::string err;
  auto m = ParseTemperatureText("-9999 -9999 -9999 40\n", 4, 1, &err);
  ASSERT_TRUE(m.IsValid()) << err;
  EXPECT_EQ(m.missing_count, 3u);
  for (float v : m.values)
    EXPECT_FLOAT_EQ(v, 40.0f);
}

TEST(TemperatureFileTest, TwoColumnIntegerCsvWithoutSizeIsAmbiguous)
{
  std::string err;
  EXPECT_FALSE(ParseTemperatureText("20,21\n23,24\n", 0, 0, &err).IsValid());
  EXPECT_NE(err.find("ambiguous"), std::string::npos) << err;
}

// UTF-8 path, as QString::toStdString() gives it (Windows: not the ANSI code page).
TEST(TemperatureFileTest, LoadsAFileWithANonAsciiName)
{
  const std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     std::filesystem::u8path(u8"polyseg_\u0141\u00f3d\u017a.txt");
  {
    std::ofstream out(path);
    out << "1.5 2.5\n3.5 4.5\n";
    ASSERT_TRUE(out.good());
  }
  const auto m = edgefit::LoadTemperatureFile(path.u8string());
  std::filesystem::remove(path);
  ASSERT_TRUE(m.IsValid());
  EXPECT_EQ(m.width, 2);
  EXPECT_FLOAT_EQ(m.values[3], 4.5f);
}

TEST(CropTemperatureTest, CopiesTheRequestedWindow)
{
  edgefit::TemperatureMatrix m;
  m.width = 4;
  m.height = 3;
  for (int i = 0; i < 12; ++i) m.values.push_back(static_cast<float>(i));
  std::vector<float> out;
  ASSERT_TRUE(edgefit::CropTemperature(m, 1, 1, 2, 2, &out));
  EXPECT_EQ(out, (std::vector<float>{5, 6, 9, 10}));
}

TEST(CropTemperatureTest, RejectsWindowsOutsideTheMatrix)
{
  edgefit::TemperatureMatrix m;
  m.width = 4;
  m.height = 3;
  m.values.assign(12, 1.0f);
  std::vector<float> out{42.0f};
  EXPECT_FALSE(edgefit::CropTemperature(m, 3, 0, 2, 1, &out));
  EXPECT_FALSE(edgefit::CropTemperature(m, 0, 2, 1, 2, &out));
  EXPECT_FALSE(edgefit::CropTemperature(m, -1, 0, 1, 1, &out));
  EXPECT_FALSE(edgefit::CropTemperature(m, 0, 0, 0, 1, &out));
  EXPECT_FALSE(edgefit::CropTemperature(m, 0, 0, 1, 1, nullptr));
  EXPECT_EQ(out, std::vector<float>{42.0f});
}
