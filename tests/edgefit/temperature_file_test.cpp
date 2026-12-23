#include <gtest/gtest.h>

#include <edgefit/temperature_file.h>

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

TEST(TemperatureFileTest, GrayMappingMatchesExport)
{
  auto t = GrayToTemperature({0, 255, 51}, 10.0f, 35.0f);
  EXPECT_FLOAT_EQ(t[0], 10.0f);
  EXPECT_FLOAT_EQ(t[1], 35.0f);
  EXPECT_NEAR(t[2], 15.0f, 1e-4f);
}
