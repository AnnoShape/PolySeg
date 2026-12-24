#include <edgefit/edge_field.h>
#include <edgefit/isolines.h>
#include <gtest/gtest.h>

#include <cmath>
#include <limits>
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

namespace
{

// 20x20 field: smooth ramp from 20 to 29.5 C along x.
std::vector<float> Ramp20x20()
{
  std::vector<float> data(20 * 20);
  for (int y = 0; y < 20; ++y)
    for (int x = 0; x < 20; ++x)
      data[static_cast<size_t>(y) * 20 + x] = 20.0f + 0.5f * static_cast<float>(x);
  return data;
}

}  // namespace

TEST(IsolinesTest, NonFiniteAndFloatLowestPixelsAreBounded)
{
  const size_t clean = ComputeIsolines(Ramp20x20(), 20, 20, 0.5f).size();
  const float bad_values[] = {-3.4028235e+38f, -std::numeric_limits<float>::infinity(),
                              std::numeric_limits<float>::infinity(),
                              std::numeric_limits<float>::quiet_NaN()};
  for (float bad : bad_values)
  {
    std::vector<float> data = Ramp20x20();
    data[5 * 20 + 5] = bad;
    edgefit::IsolineStats stats;
    stats.truncated = true;
    const auto segs = ComputeIsolines(data, 20, 20, 0.5f, 0.0f, edgefit::kMaxIsoSegments, &stats);
    EXPECT_FALSE(stats.truncated) << bad;
    // Only the 4 cells around the bad pixel (at most 2 segments each here) are dropped.
    EXPECT_LE(segs.size(), clean) << bad;
    EXPECT_GE(segs.size() + 4 * 2, clean) << bad;
  }
}

TEST(IsolinesTest, FiniteNoDataRowIsBounded)
{
  std::vector<float> data = Ramp20x20();
  for (int x = 0; x < 20; ++x)
    data[10 * 20 + x] = -9999.0f;
  // Cells touching row 10 span ~20000 levels and are skipped as discontinuities.
  const auto segs = ComputeIsolines(data, 20, 20, 0.5f);
  EXPECT_LE(segs.size(), ComputeIsolines(Ramp20x20(), 20, 20, 0.5f).size());
}

TEST(IsolinesTest, LevelsPerCellAreCapped)
{
  // Two cells: the left one crosses exactly kMaxIsoLevelsPerCell levels (1..n), the
  // right one crosses n + 1 levels (0..n) and is skipped.
  const float n = static_cast<float>(edgefit::kMaxIsoLevelsPerCell);
  const std::vector<float> data = {0.5f, n + 0.5f, -0.5f, 0.5f, n + 0.5f, -0.5f};
  edgefit::IsolineStats stats;
  const auto segs = ComputeIsolines(data, 3, 2, 1.0f, 0.0f, edgefit::kMaxIsoSegments, &stats);
  ASSERT_FALSE(segs.empty());
  EXPECT_EQ(stats.skipped_cells, 1);
  EXPECT_FALSE(stats.truncated);
  for (const auto& s : segs)
  {
    EXPECT_LT(s.x1, 1.0f + 1e-4f);
    EXPECT_LT(s.x2, 1.0f + 1e-4f);
  }
  EXPECT_EQ(segs.size(), static_cast<size_t>(edgefit::kMaxIsoLevelsPerCell));
}

TEST(IsolinesTest, HugeLevelIndicesAreSkipped)
{
  // Values near the float maximum: level indices beyond the int range.
  const std::vector<float> data = {3.0e38f, 3.0e38f, 3.0e38f, 3.1e38f};
  EXPECT_TRUE(ComputeIsolines(data, 2, 2, 1.0e-3f).empty());
}

TEST(IsolinesTest, SegmentCountIsCapped)
{
  // Checkerboard 0 / 900 C with a 1 C step: every cell is a saddle crossing 900 levels.
  const int w = 40, h = 40;
  std::vector<float> data(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      data[static_cast<size_t>(y) * w + x] = ((x + y) % 2 == 0) ? 0.5f : 900.5f;

  edgefit::IsolineStats stats;
  const auto small = ComputeIsolines(data, w, h, 1.0f, 0.0f, 5000, &stats);
  EXPECT_TRUE(stats.truncated);
  EXPECT_EQ(small.size(), 5000u);

  stats = edgefit::IsolineStats{};
  const auto full = ComputeIsolines(data, w, h, 1.0f, 0.0f, edgefit::kMaxIsoSegments, &stats);
  EXPECT_TRUE(stats.truncated);
  EXPECT_EQ(full.size(), edgefit::kMaxIsoSegments);
}

TEST(IsolinesTest, NonFiniteParametersGiveNothing)
{
  const std::vector<float> data = Ramp20x20();
  EXPECT_TRUE(ComputeIsolines(data, 20, 20, std::numeric_limits<float>::infinity()).empty());
  EXPECT_TRUE(ComputeIsolines(data, 20, 20, std::numeric_limits<float>::quiet_NaN()).empty());
  EXPECT_TRUE(ComputeIsolines(data, 20, 20, 0.5f, std::numeric_limits<float>::infinity()).empty());
}

TEST(IsolinesTest, SmallSpanWithHugeLevelIndexIsSkipped)
{
  // 1e6 / 1e-4 = 1e10 levels from the origin: beyond the int range, while the span
  // (0.0625 / 1e-4 = 625 levels) stays under the per-cell cap.
  const std::vector<float> data = {1.0e6f, 1.0e6f, 1.0e6f, 1.0e6f + 0.0625f};
  edgefit::IsolineStats stats;
  EXPECT_TRUE(ComputeIsolines(data, 2, 2, 1.0e-4f, 0.0f, edgefit::kMaxIsoSegments, &stats).empty());
  EXPECT_EQ(stats.skipped_cells, 1);
  EXPECT_FALSE(stats.truncated);

  // Larger span from the review report: skipped as well, no crash.
  const std::vector<float> wide = {1.0e6f, 1.0e6f, 1.0e6f, 1.00001e6f};
  stats = edgefit::IsolineStats{};
  EXPECT_TRUE(ComputeIsolines(wide, 2, 2, 1.0e-4f, 0.0f, edgefit::kMaxIsoSegments, &stats).empty());
  EXPECT_GT(stats.skipped_cells, 0);
}

TEST(IsolinesTest, NegativeAndDenormalStepsAreBounded)
{
  const std::vector<float> data = Ramp20x20();
  edgefit::IsolineStats stats;
  EXPECT_TRUE(ComputeIsolines(data, 20, 20, -0.5f, 0.0f, edgefit::kMaxIsoSegments, &stats).empty());
  EXPECT_EQ(stats.skipped_cells, 0);

  // Denormal step: every cell spans far more than kMaxIsoLevelsPerCell levels.
  const auto segs = ComputeIsolines(data, 20, 20, 1.0e-45f, 0.0f, edgefit::kMaxIsoSegments, &stats);
  EXPECT_TRUE(segs.empty());
  EXPECT_EQ(stats.skipped_cells, 19 * 19);
  EXPECT_FALSE(stats.truncated);
}
