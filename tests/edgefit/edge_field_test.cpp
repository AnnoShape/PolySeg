#include <gtest/gtest.h>

#include <algorithm>

#include <edgefit/edge_field.h>

#include "synthetic.h"

using edgefit::BuildEdgeField;
using edgefit::GaussianBlur;

TEST(EdgeFieldTest, BlurKeepsConstantField)
{
  std::vector<float> data(40 * 30, 25.0f);
  auto out = GaussianBlur(data, 40, 30, 1.5f);
  for (float v : out) EXPECT_NEAR(v, 25.0f, 1e-4f);
}

TEST(EdgeFieldTest, ZeroSigmaIsIdentity)
{
  auto data = synthetic::Rectangle(20, 20, 5, 5, 10, 10);
  EXPECT_EQ(GaussianBlur(data, 20, 20, 0.0f), data);
}

TEST(EdgeFieldTest, GradientOfLinearRamp)
{
  const int w = 32, h = 16;
  std::vector<float> data(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) data[static_cast<size_t>(y) * w + x] = 0.25f * x;
  auto f = BuildEdgeField(data, w, h, 1.0f);
  ASSERT_TRUE(f.IsValid());
  // Interior: d/dx = 0.25, d/dy = 0
  EXPECT_NEAR(f.gx[static_cast<size_t>(8) * w + 16], 0.25f, 1e-3f);
  EXPECT_NEAR(f.gy[static_cast<size_t>(8) * w + 16], 0.0f, 1e-3f);
}

TEST(EdgeFieldTest, GradientPeaksAtStep)
{
  auto data = synthetic::Rectangle(64, 48, 20, 0, 63, 47);  // vertical step between x=19,20
  auto f = BuildEdgeField(data, 64, 48, 1.0f);
  const int y = 24;
  float best = 0.0f;
  int best_x = -1;
  for (int x = 1; x < 63; ++x)
    if (f.MagAt(x, y) > best)
    {
      best = f.MagAt(x, y);
      best_x = x;
    }
  EXPECT_TRUE(best_x == 19 || best_x == 20) << best_x;
}

TEST(EdgeFieldTest, InvalidInput)
{
  EXPECT_FALSE(BuildEdgeField({1.0f, 2.0f}, 3, 3, 1.0f).IsValid());
}

TEST(EdgeFieldTest, ConstantFieldUsesUnitMagRef)
{
  std::vector<float> data(20 * 20, 30.0f);
  auto f = BuildEdgeField(data, 20, 20, 1.0f);
  ASSERT_TRUE(f.IsValid());
  EXPECT_FLOAT_EQ(f.mag_ref, 1.0f);
}

TEST(EdgeFieldTest, SparseEdgeFallsBackToMaxMagnitude)
{
  // One hot pixel in a large cold field: fewer than 1 % of pixels have a gradient.
  std::vector<float> data(100 * 100, 20.0f);
  data[50 * 100 + 50] = 30.0f;
  auto f = BuildEdgeField(data, 100, 100, 0.0f);
  ASSERT_TRUE(f.IsValid());
  float max_mag = 0.0f;
  for (float m : f.mag) max_mag = std::max(max_mag, m);
  EXPECT_FLOAT_EQ(f.mag_ref, max_mag);
}

TEST(EdgeFieldTest, BlurRejectsMismatchedSize)
{
  std::vector<float> data(10, 1.0f);
  EXPECT_EQ(GaussianBlur(data, 4, 4, 1.0f), data);
}

TEST(EdgeFieldTest, HugeSigmaStaysBoundedAndKeepsMean)
{
  std::vector<float> data(64 * 48, 25.0f);
  auto out = GaussianBlur(data, 64, 48, 1000.0f);  // radius limited, no huge kernel
  ASSERT_EQ(out.size(), data.size());
  for (float v : out) EXPECT_NEAR(v, 25.0f, 1e-3f);
}
