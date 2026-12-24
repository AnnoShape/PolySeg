#include <edgefit/edge_field.h>
#include <edgefit/isolines.h>
#include <gtest/gtest.h>

#include <cmath>
#include <set>

#include "synthetic.h"

using edgefit::ComputeIsolines;

TEST(IsolinesTest, LinearRampGivesStraightVerticalLines)
{
  const int w = 21, h = 10;
  std::vector<float> data(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      data[static_cast<size_t>(y) * w + x] = 20.25f + 0.1f * x;
  // T = 20.25 + 0.1 x  ->  levels every 0.5 C at x = 2.5, 7.5, 12.5, 17.5
  auto segs = ComputeIsolines(data, w, h, 0.5f);
  ASSERT_FALSE(segs.empty());
  std::set<int> levels;
  for (const auto& s : segs)
  {
    const float level = 0.5f * static_cast<float>(s.level_index);
    const float expected_x = (level - 20.25f) / 0.1f;
    EXPECT_NEAR(s.x1, expected_x, 1e-3f);
    EXPECT_NEAR(s.x2, expected_x, 1e-3f);
    levels.insert(s.level_index);
  }
  EXPECT_EQ(levels.size(), 4u);
}

TEST(IsolinesTest, CircleIsothermsLieOnBlurredBoundary)
{
  const int w = 160, h = 120;
  const float cx = 80.0f, cy = 60.0f, r = 30.0f;
  auto f = edgefit::BuildEdgeField(synthetic::Circle(w, h, cx, cy, r), w, h, 1.0f);
  auto segs = ComputeIsolines(f.value, w, h, 0.5f);
  ASSERT_FALSE(segs.empty());
  // Mid-level isotherm (27 C) must lie on the step within one pixel.
  int mid = 0;
  for (const auto& s : segs)
  {
    if (s.level_index != 54)
      continue;  // 54 * 0.5 = 27 C
    ++mid;
    const float d = std::hypot(s.x1 - cx, s.y1 - cy);
    EXPECT_NEAR(d, r, 1.0f);
  }
  EXPECT_GT(mid, 100);
  // Levels span [22, 32] C -> indices 44..64
  for (const auto& s : segs)
  {
    EXPECT_GE(s.level_index, 44);
    EXPECT_LE(s.level_index, 64);
  }
}

TEST(IsolinesTest, DegenerateInput)
{
  EXPECT_TRUE(ComputeIsolines({1.0f}, 1, 1, 0.5f).empty());
  EXPECT_TRUE(ComputeIsolines(std::vector<float>(4, 1.0f), 2, 2, 0.0f).empty());
}
