#include <gtest/gtest.h>
#include <segcore/artifact.h>
#include <segcore/types.h>

#include <type_traits>

using namespace segcore;

TEST(TypesTest, InvalidIds)
{
  EXPECT_EQ(kInvalidArtifactId, 0u);
  EXPECT_EQ(kInvalidSegmentId, 0u);
}

TEST(ArtifactTest, ImageArtifactWidthHeight)
{
  Artifact a;
  ImageArtifact img;
  img.pixels = polyseg::Frame<Rgb24>(100, 80);
  a.payload = std::move(img);
  EXPECT_EQ(a.width(), 100);
  EXPECT_EQ(a.height(), 80);
}

TEST(ArtifactTest, FloatArtifactWidthHeight)
{
  Artifact a;
  FloatArtifact fa;
  fa.data = polyseg::Frame<float>(64, 48);
  a.payload = std::move(fa);
  EXPECT_EQ(a.width(), 64);
  EXPECT_EQ(a.height(), 48);
}

TEST(ArtifactTest, ImageArtifactPixelDataAccessible)
{
  Artifact a;
  ImageArtifact img;
  img.pixels = polyseg::Frame<Rgb24>(2, 2, Rgb24{1, 2, 3});
  a.payload = img;
  const auto& pixels = std::get<ImageArtifact>(a.payload).pixels;
  EXPECT_EQ(pixels.data()[0].r, 1);
  EXPECT_EQ(pixels.data()[0].g, 2);
  EXPECT_EQ(pixels.data()[0].b, 3);
}

TEST(ArtifactTest, FloatArtifactDataAccessible)
{
  Artifact a;
  FloatArtifact fa;
  fa.data = polyseg::Frame<float>(1, 1, 0.5f);
  fa.range_min = 0.0f;
  fa.range_max = 1.0f;
  a.payload = fa;
  const auto& data = std::get<FloatArtifact>(a.payload).data;
  EXPECT_FLOAT_EQ(data.data()[0], 0.5f);
}

TEST(Point2DTest, DefaultIsOrigin)
{
  constexpr Point2D p;
  EXPECT_EQ(p.x, 0.0);
  EXPECT_EQ(p.y, 0.0);
}

TEST(Point2DTest, KeepsSubPixelValues)
{
  const Point2D p{10.25, 239.875};
  EXPECT_DOUBLE_EQ(p.x, 10.25);
  EXPECT_DOUBLE_EQ(p.y, 239.875);
}

TEST(Point2DTest, ConvertsIntegerAndFloatArgumentsExactly)
{
  const int px = 319;
  const float fy = 0.5f;
  const Point2D p{px, fy};
  EXPECT_EQ(p.x, 319.0);
  EXPECT_EQ(p.y, 0.5);
  EXPECT_EQ((Point2D{3, 4}), (Point2D{3.0, 4.0}));
}

TEST(Point2DTest, EqualityIsExact)
{
  EXPECT_TRUE((Point2D{1.5, 2.5}) == (Point2D{1.5, 2.5}));
  EXPECT_FALSE((Point2D{1.5, 2.5}) == (Point2D{1.5, 2.5000001}));
  EXPECT_TRUE((Point2D{1.5, 2.5}) != (Point2D{1.6, 2.5}));
  EXPECT_FALSE((Point2D{1.5, 2.5}) != (Point2D{1.5, 2.5}));
}

// Compile-time checks of the accepted coordinate types
static_assert(std::is_constructible_v<Point2D, int, int>);
static_assert(std::is_constructible_v<Point2D, double, float>);
static_assert(std::is_constructible_v<Point2D, long, short>);
static_assert(std::is_constructible_v<Point2D, const unsigned, const long long>);
static_assert(!std::is_constructible_v<Point2D, bool, int>);
static_assert(!std::is_constructible_v<Point2D, int, const bool>);
static_assert(!std::is_constructible_v<Point2D, char, int>);
static_assert(!std::is_constructible_v<Point2D, int, signed char>);
static_assert(!std::is_constructible_v<Point2D, unsigned char, int>);
static_assert(!std::is_constructible_v<Point2D, wchar_t, int>);
static_assert(!std::is_constructible_v<Point2D, char16_t, char32_t>);
static_assert(!std::is_constructible_v<Point2D, const char*, int>);

TEST(Point2DTest, AcceptsOnlyNumericCoordinateTypes)
{
  EXPECT_FALSE((std::is_constructible_v<Point2D, const char*, int>));
  EXPECT_FALSE((std::is_constructible_v<Point2D, bool, bool>));
  EXPECT_FALSE((std::is_constructible_v<Point2D, char, char>));
  EXPECT_TRUE((std::is_constructible_v<Point2D, long, short>));
}
