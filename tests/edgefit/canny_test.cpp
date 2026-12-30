#include "edgefit/canny.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

#include "synthetic.h"

namespace
{

constexpr int kW = 64;
constexpr int kH = 48;

std::vector<float> Make(int w, int h, const std::function<float(int x, int y)>& fn)
{
  std::vector<float> v(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      v[static_cast<size_t>(y) * w + x] = fn(x, y);
  return v;
}

bool At(const edgefit::CannyResult& r, int x, int y)
{
  return r.edges[static_cast<size_t>(y) * r.width + x] != 0;
}

int Count(const edgefit::CannyResult& r)
{
  int n = 0;
  for (uint8_t e : r.edges)
    n += e ? 1 : 0;
  return n;
}

// Deterministic uniform noise in [-amplitude, amplitude]
std::function<float(int, int)> Noise(float amplitude)
{
  return [amplitude](int x, int y)
  {
    uint32_t s = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u;
    s ^= s >> 13;
    s *= 0x5bd1e995u;
    s ^= s >> 15;
    return amplitude * (static_cast<float>(s % 20001u) / 10000.0f - 1.0f);
  };
}

TEST(CannyTest, SizeMismatchGivesInvalidResult)
{
  EXPECT_FALSE(edgefit::Canny(std::vector<float>(10, 0.0f), 4, 4, {}).IsValid());
  EXPECT_FALSE(edgefit::Canny({}, 0, 0, {}).IsValid());
}

TEST(CannyTest, UniformImageHasNoEdges)
{
  const auto r = edgefit::Canny(Make(kW, kH, [](int, int) { return 128.0f; }), kW, kH, {});
  ASSERT_TRUE(r.IsValid());
  EXPECT_EQ(r.width, kW);
  EXPECT_EQ(r.height, kH);
  EXPECT_EQ(Count(r), 0);
  EXPECT_FLOAT_EQ(r.high, 0.0f);
}

TEST(CannyTest, VerticalStepGivesOneThinLine)
{
  // Step between columns 31 and 32
  const auto r =
      edgefit::Canny(Make(kW, kH, [](int x, int) { return x < 32 ? 20.0f : 200.0f; }), kW, kH, {});
  ASSERT_TRUE(r.IsValid());
  for (int y = 0; y < kH; ++y)
  {
    int in_row = 0;
    for (int x = 0; x < kW; ++x)
    {
      if (!At(r, x, y))
        continue;
      ++in_row;
      EXPECT_TRUE(x == 31 || x == 32) << "edge at x=" << x << " y=" << y;
    }
    EXPECT_EQ(in_row, 1) << "row " << y;
  }
}

TEST(CannyTest, HorizontalStepWithoutBlurIsFound)
{
  edgefit::CannyParams p;
  p.sigma = 0.0f;
  const auto r =
      edgefit::Canny(Make(kW, kH, [](int, int y) { return y < 20 ? 0.0f : 1.0f; }), kW, kH, p);
  for (int x = 0; x < kW; ++x)
  {
    EXPECT_TRUE(At(r, x, 19) || At(r, x, 20)) << "column " << x;
    EXPECT_FALSE(At(r, x, 10));
    EXPECT_FALSE(At(r, x, 30));
  }
}

TEST(CannyTest, DiagonalStepIsFoundAlongTheDiagonal)
{
  const int n = 48;
  const auto r =
      edgefit::Canny(Make(n, n, [](int x, int y) { return x > y ? 30.0f : 20.0f; }), n, n, {});
  int on_diagonal = 0;
  int far = 0;
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x)
    {
      if (!At(r, x, y))
        continue;
      if (std::abs(x - y) <= 1)
        ++on_diagonal;
      else
        ++far;
    }
  EXPECT_GE(on_diagonal, n - 4);
  EXPECT_EQ(far, 0);
}

TEST(CannyTest, SoftRampGivesOneEdgeInsideTheRamp)
{
  // Linear ramp from x = 24 to x = 40 between two plateaus
  const auto r = edgefit::Canny(
      Make(kW, kH, [](int x, int) { return 10.0f * std::clamp(x - 24, 0, 16); }), kW, kH, {});
  for (int y = 0; y < kH; ++y)
  {
    int in_row = 0;
    for (int x = 0; x < kW; ++x)
    {
      if (!At(r, x, y))
        continue;
      ++in_row;
      EXPECT_GE(x, 24);
      EXPECT_LE(x, 40);
    }
    EXPECT_EQ(in_row, 1) << "row " << y;
  }
}

TEST(CannyTest, SmoothSigmoidRampEdgeIsAtTheSteepestPoint)
{
  const auto r = edgefit::Canny(
      Make(kW, kH, [](int x, int) { return 100.0f * std::tanh((x - 30.0f) / 4.0f); }), kW, kH, {});
  for (int y = 0; y < kH; ++y)
  {
    int in_row = 0;
    for (int x = 0; x < kW; ++x)
      if (At(r, x, y))
      {
        ++in_row;
        EXPECT_NEAR(x, 30, 1);
      }
    EXPECT_EQ(in_row, 1);
  }
}

TEST(CannyTest, NoisyStepKeepsTheStepAndFewFalseEdges)
{
  auto noise = Noise(6.0f);
  const auto data =
      Make(kW, kH, [&](int x, int y) { return (x < 32 ? 60.0f : 160.0f) + noise(x, y); });
  const auto r = edgefit::Canny(data, kW, kH, {});
  int rows_with_step = 0;
  int false_edges = 0;
  for (int y = 0; y < kH; ++y)
  {
    bool found = false;
    for (int x = 0; x < kW; ++x)
    {
      if (!At(r, x, y))
        continue;
      if (std::abs(x - 31) <= 2)
        found = true;
      else
        ++false_edges;
    }
    rows_with_step += found ? 1 : 0;
  }
  EXPECT_GE(rows_with_step, kH - 2);
  // The step is far stronger than the noise: the auto thresholds reject the noise ridges
  EXPECT_LT(false_edges, kW * kH / 50);
}

TEST(CannyTest, HighManualThresholdRejectsNoise)
{
  edgefit::CannyParams p;
  p.auto_thresholds = false;
  p.low = 0.6f;
  p.high = 0.9f;
  const auto r = edgefit::Canny(Make(kW, kH, Noise(10.0f)), kW, kH, p);
  EXPECT_LT(Count(r), kW * kH / 50);
  EXPECT_FLOAT_EQ(r.high, 0.9f);
  EXPECT_FLOAT_EQ(r.low, 0.6f);
}

TEST(CannyTest, LowerManualThresholdsFindMoreEdges)
{
  const auto data = Make(kW, kH, Noise(10.0f));
  edgefit::CannyParams strict;
  strict.auto_thresholds = false;
  strict.low = 0.5f;
  strict.high = 0.8f;
  edgefit::CannyParams loose = strict;
  loose.low = 0.05f;
  loose.high = 0.1f;
  EXPECT_GT(Count(edgefit::Canny(data, kW, kH, loose)),
            Count(edgefit::Canny(data, kW, kH, strict)));
}

TEST(CannyTest, LowAboveHighIsLoweredToHigh)
{
  edgefit::CannyParams p;
  p.auto_thresholds = false;
  p.low = 0.8f;
  p.high = 0.4f;
  const auto r = edgefit::Canny(Make(kW, kH, Noise(10.0f)), kW, kH, p);
  EXPECT_FLOAT_EQ(r.low, 0.4f);
  EXPECT_FLOAT_EQ(r.high, 0.4f);
}

TEST(CannyTest, HysteresisFollowsAWeakContinuationOfAStrongEdge)
{
  // One vertical step whose contrast fades from strong (top) to weak (bottom)
  edgefit::CannyParams p;
  p.auto_thresholds = false;
  p.low = 0.1f;
  p.high = 0.7f;
  const auto data = Make(kW, kH,
                         [](int x, int y)
                         {
                           const float contrast = 100.0f - 70.0f * y / (kH - 1);
                           return x < 32 ? 0.0f : contrast;
                         });
  const auto r = edgefit::Canny(data, kW, kH, p);
  // Every row is found: the bottom rows (about 30% of the maximum, below high but above low)
  // are connected to the strong top rows
  for (int y = 1; y < kH - 1; ++y)
    EXPECT_TRUE(At(r, 31, y) || At(r, 32, y)) << "row " << y;

  // With low above their magnitude the weak bottom rows are dropped, the strong top kept
  edgefit::CannyParams q = p;
  q.low = 0.75f;
  q.high = 0.9f;
  const auto rq = edgefit::Canny(data, kW, kH, q);
  EXPECT_TRUE(At(rq, 31, 1) || At(rq, 32, 1));
  EXPECT_FALSE(At(rq, 31, kH - 2) || At(rq, 32, kH - 2));
}

TEST(CannyTest, TemperatureDiscGivesAClosedContour)
{
  const auto t = synthetic::Circle(kW, kH, 32.0f, 24.0f, 12.0f);
  const auto r = edgefit::Canny(t, kW, kH, {});
  // Every edge pixel lies on the circle (radius 12 +- 1.5)
  int n = 0;
  for (int y = 0; y < kH; ++y)
    for (int x = 0; x < kW; ++x)
      if (At(r, x, y))
      {
        ++n;
        EXPECT_NEAR(std::hypot(x - 32.0, y - 24.0), 12.0, 1.6) << x << "," << y;
      }
  // About the circumference (2 pi 12 = 75), 8-connected thin line
  EXPECT_GT(n, 50);
  EXPECT_LT(n, 110);
}

TEST(CannyTest, MissingSamplesAreNotEdges)
{
  constexpr float kMissing = std::numeric_limits<float>::quiet_NaN();
  // A step at x = 40 and a hole in columns 10..19 of the flat part
  const auto step = [](int x, int /*y*/) { return x < 40 ? 300.0f : 310.0f; };
  const auto hole = [](int x, int y) { return x >= 10 && x < 20 && y >= 10 && y < 30; };
  const auto data = Make(kW, kH, [&](int x, int y) { return hole(x, y) ? kMissing : step(x, y); });
  const auto r = edgefit::Canny(data, kW, kH, {});
  EXPECT_EQ(r.edges, edgefit::Canny(Make(kW, kH, step), kW, kH, {}).edges);

  const auto nothing = Make(kW, kH, [](int, int) { return kMissing; });
  const auto empty = edgefit::Canny(nothing, kW, kH, {});
  EXPECT_EQ(Count(empty), 0);

  // The hole cuts the step: the edge goes on above and below it, and does not run around it
  const auto cut = Make(kW, kH, [&](int x, int y)
                        { return x >= 35 && x < 45 && y >= 20 && y < 25 ? kMissing : step(x, y); });
  const auto c = edgefit::Canny(cut, kW, kH, {});
  for (int y = 0; y < kH; ++y)
  {
    for (int x = 0; x < kW; ++x)
    {
      if (At(c, x, y))
      {
        EXPECT_TRUE(x == 39 || x == 40) << x << "," << y;
      }
    }
  }
  EXPECT_TRUE(At(c, 39, 5) || At(c, 40, 5));
  EXPECT_TRUE(At(c, 39, 40) || At(c, 40, 40));
}

}  // namespace
