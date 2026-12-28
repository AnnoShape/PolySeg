#include <edgefit/edge_field.h>
#include <edgefit/livewire.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>

#include "synthetic.h"

using edgefit::BuildEdgeField;
using edgefit::FitParams;
using edgefit::FitPolygonToEdges;
using edgefit::LiveWireParams;
using edgefit::LiveWirePath;
using edgefit::SimplifyDouglasPeucker;
using edgefit::SnapParams;
using edgefit::SnapToGradientMaximum;
using edgefit::Vec2;
using segcore::Point2D;

namespace
{

constexpr float kPi = 3.14159265358979f;

struct CircleCase
{
  int width;
  int height;
  float radius;
};

float DistToCircle(Point2D p, float cx, float cy, float r)
{
  return std::abs(std::hypot(static_cast<float>(p.x) - cx, static_cast<float>(p.y) - cy) - r);
}

// Distance from p to the axis-aligned rectangle outline. Edge between hot pixel
// x1 and cold pixel x1+1 is reported as both x1 and x1+1 being on the boundary.
float DistToRectOutline(Point2D p, int x0, int y0, int x1, int y1)
{
  const float px = static_cast<float>(p.x), py = static_cast<float>(p.y);
  auto seg = [&](float ax, float ay, float bx, float by)
  { return edgefit::DistanceToSegment({px, py}, {ax, ay}, {bx, by}); };
  const float l = static_cast<float>(x0) - 0.5f, r = static_cast<float>(x1) + 0.5f;
  const float t = static_cast<float>(y0) - 0.5f, b = static_cast<float>(y1) + 0.5f;
  return std::min(std::min(seg(l, t, r, t), seg(r, t, r, b)),
                  std::min(seg(r, b, l, b), seg(l, b, l, t)));
}

}  // namespace

// ---------------------------------------------------------------------------
// Snap to gradient maximum: synthetic circle with a temperature step
// ---------------------------------------------------------------------------

class SnapCircleTest : public testing::TestWithParam<CircleCase>
{
};

TEST_P(SnapCircleTest, SnapsAlongNormalToBoundary)
{
  const auto c = GetParam();
  const float cx = c.width / 2.0f, cy = c.height / 2.0f;
  auto f = BuildEdgeField(synthetic::Circle(c.width, c.height, cx, cy, c.radius), c.width, c.height,
                          1.0f);
  SnapParams sp;
  sp.radius = 4.0f;
  for (int k = 0; k < 16; ++k)
  {
    const float a = 2.0f * kPi * static_cast<float>(k) / 16.0f;
    for (float offset : {-3.0f, -2.0f, 2.0f, 3.0f})
    {
      const Point2D start{static_cast<int>(std::lround(cx + (c.radius + offset) * std::cos(a))),
                          static_cast<int>(std::lround(cy + (c.radius + offset) * std::sin(a)))};
      const Vec2 normal{std::cos(a), std::sin(a)};
      const Point2D snapped = SnapToGradientMaximum(f, start, sp, normal);
      EXPECT_LE(DistToCircle(snapped, cx, cy, c.radius), 1.0f)
          << "angle " << k << " offset " << offset;
    }
  }
}

TEST_P(SnapCircleTest, SnapsInDiskWithoutNormal)
{
  const auto c = GetParam();
  const float cx = c.width / 2.0f, cy = c.height / 2.0f;
  auto f = BuildEdgeField(synthetic::Circle(c.width, c.height, cx, cy, c.radius), c.width, c.height,
                          1.0f);
  SnapParams sp;
  sp.radius = 4.0f;
  for (int k = 0; k < 12; ++k)
  {
    const float a = 2.0f * kPi * static_cast<float>(k) / 12.0f;
    const Point2D start{static_cast<int>(std::lround(cx + (c.radius + 3.0f) * std::cos(a))),
                        static_cast<int>(std::lround(cy + (c.radius + 3.0f) * std::sin(a)))};
    const Point2D snapped = SnapToGradientMaximum(f, start, sp);
    EXPECT_LE(DistToCircle(snapped, cx, cy, c.radius), 1.0f) << "angle " << k;
  }
}

// Both camera resolutions: 320x240 and 640x480.
INSTANTIATE_TEST_SUITE_P(Resolutions, SnapCircleTest,
                         testing::Values(CircleCase{320, 240, 60.0f},
                                         CircleCase{640, 480, 120.0f}));

TEST(SnapTest, NoEdgeInRadiusLeavesPointUnchanged)
{
  auto f = BuildEdgeField(synthetic::Circle(200, 200, 100.0f, 100.0f, 40.0f), 200, 200, 1.0f);
  SnapParams sp;
  sp.radius = 4.0f;
  const Point2D far_away{20, 20};
  EXPECT_EQ(SnapToGradientMaximum(f, far_away, sp), far_away);
  EXPECT_EQ(SnapToGradientMaximum(f, far_away, sp, Vec2{1.0f, 0.0f}), far_away);
}

TEST(SnapTest, EdgeBeyondRadiusIsNotReached)
{
  auto f = BuildEdgeField(synthetic::Circle(200, 200, 100.0f, 100.0f, 40.0f), 200, 200, 1.0f);
  SnapParams sp;
  sp.radius = 4.0f;
  const Point2D start{150, 100};  // 10 px outside the boundary
  EXPECT_EQ(SnapToGradientMaximum(f, start, sp, Vec2{1.0f, 0.0f}), start);
}

// ---------------------------------------------------------------------------
// Livewire on a synthetic rectangle
// ---------------------------------------------------------------------------

TEST(LiveWireTest, FollowsRectangleCorner)
{
  const int w = 320, h = 240;
  const int x0 = 80, y0 = 60, x1 = 220, y1 = 170;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, x0, y0, x1, y1), w, h, 1.0f);
  // From the left side to the top side: a straight segment would cut the corner
  // by up to ~14 px; the livewire path must go around it.
  const Point2D a{x0, y0 + 30};
  const Point2D b{x0 + 30, y0};
  LiveWireParams p;
  p.margin = 20;
  auto path = LiveWirePath(f, a, b, p);
  ASSERT_GE(path.size(), 3u);
  EXPECT_EQ(path.front(), a);
  EXPECT_EQ(path.back(), b);
  for (const auto& q : path)
    EXPECT_LE(DistToRectOutline(q, x0, y0, x1, y1), 1.0f);
  // Path is 8-connected
  for (size_t i = 1; i < path.size(); ++i)
  {
    EXPECT_LE(std::abs(path[i].x - path[i - 1].x), 1);
    EXPECT_LE(std::abs(path[i].y - path[i - 1].y), 1);
  }
}

TEST(LiveWireTest, SimplifiedPathKeepsCorner)
{
  const int w = 320, h = 240;
  const int x0 = 80, y0 = 60, x1 = 220, y1 = 170;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, x0, y0, x1, y1), w, h, 1.0f);
  LiveWireParams p;
  p.margin = 20;
  auto simplified = SimplifyDouglasPeucker(LiveWirePath(f, {x0, y0 + 40}, {x0 + 40, y0}, p), 0.5f);
  // A corner path simplifies to a few vertices, one of them near the corner.
  EXPECT_LE(simplified.size(), 6u);
  bool corner = false;
  for (const auto& q : simplified)
    if (std::abs(q.x - x0) <= 1 && std::abs(q.y - y0) <= 1)
      corner = true;
  EXPECT_TRUE(corner);
}

TEST(LiveWireTest, RespectsCorridor)
{
  const int w = 320, h = 240;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, 80, 60, 220, 170), w, h, 1.0f);
  LiveWireParams p;
  p.max_offset = 3.0f;
  p.margin = 4;
  const Point2D a{80, 100}, b{120, 60};  // corner is ~14 px from the chord
  auto path = LiveWirePath(f, a, b, p);
  for (const auto& q : path)
    EXPECT_LE(edgefit::DistanceToSegment({static_cast<float>(q.x), static_cast<float>(q.y)},
                                         {80.0f, 100.0f}, {120.0f, 60.0f}),
              3.0f + 1e-3f);
}

TEST(LiveWireTest, LongArcFollowsCircleOn640x480)
{
  const int w = 640, h = 480;
  const float cx = 320.0f, cy = 240.0f, r = 180.0f;
  auto f = BuildEdgeField(synthetic::Circle(w, h, cx, cy, r), w, h, 1.0f);
  LiveWireParams p;  // default margin
  // Long segment (~25 % of the perimeter, longer than typical 20-25 vertex edges).
  const Point2D a{320 + 180, 240}, b{320, 240 + 180};
  auto path = LiveWirePath(f, a, b, p);
  ASSERT_GE(path.size(), 3u);
  EXPECT_EQ(path.front(), a);
  EXPECT_EQ(path.back(), b);
  for (const auto& q : path)
    EXPECT_LE(DistToCircle(q, cx, cy, r), 1.5f) << q.x << "," << q.y;
  for (size_t i = 1; i < path.size(); ++i)
  {
    EXPECT_LE(std::abs(path[i].x - path[i - 1].x), 1);
    EXPECT_LE(std::abs(path[i].y - path[i - 1].y), 1);
  }
}

TEST(LiveWireTest, DegenerateSegment)
{
  auto f = BuildEdgeField(synthetic::Rectangle(50, 50, 10, 10, 40, 40), 50, 50, 1.0f);
  auto path = LiveWirePath(f, {10, 10}, {10, 10}, LiveWireParams{});
  ASSERT_EQ(path.size(), 1u);
}

// ---------------------------------------------------------------------------
// Douglas-Peucker
// ---------------------------------------------------------------------------

TEST(DouglasPeuckerTest, RemovesCollinearPoints)
{
  std::vector<Point2D> line;
  for (int i = 0; i <= 10; ++i)
    line.push_back({i, 2 * i});
  auto out = SimplifyDouglasPeucker(line, 0.5f);
  ASSERT_EQ(out.size(), 2u);
  EXPECT_EQ(out.front(), (Point2D{0, 0}));
  EXPECT_EQ(out.back(), (Point2D{10, 20}));
}

TEST(DouglasPeuckerTest, KeepsSignificantDeviation)
{
  std::vector<Point2D> pts = {{0, 0}, {5, 0}, {10, 0}, {10, 5}, {10, 10}};
  auto out = SimplifyDouglasPeucker(pts, 0.5f);
  EXPECT_EQ(out, (std::vector<Point2D>{{0, 0}, {10, 0}, {10, 10}}));
}

// ---------------------------------------------------------------------------
// Fit existing polygon
// ---------------------------------------------------------------------------

TEST(FitPolygonTest, ChordsOfCircleAreBentOntoBoundary)
{
  const int w = 320, h = 240;
  const float cx = 160.0f, cy = 120.0f, r = 70.0f;
  auto f = BuildEdgeField(synthetic::Circle(w, h, cx, cy, r), w, h, 1.0f);

  // 10-vertex polygon with vertices on the boundary: chords cut the arc by
  // r * (1 - cos(18 deg)) ~ 3.4 px, like a hand-drawn contour.
  std::vector<Point2D> poly;
  for (int k = 0; k < 10; ++k)
  {
    const float a = 2.0f * kPi * static_cast<float>(k) / 10.0f;
    poly.push_back({static_cast<int>(std::lround(cx + r * std::cos(a))),
                    static_cast<int>(std::lround(cy + r * std::sin(a)))});
  }

  auto sample_max_error = [&](const std::vector<Point2D>& pts)
  {
    float worst = 0.0f;
    for (size_t i = 0; i < pts.size(); ++i)
    {
      const auto& p = pts[i];
      const auto& q = pts[(i + 1) % pts.size()];
      for (int s = 0; s <= 20; ++s)
      {
        const float t = static_cast<float>(s) / 20.0f;
        const float x = static_cast<float>(p.x) + t * static_cast<float>(q.x - p.x);
        const float y = static_cast<float>(p.y) + t * static_cast<float>(q.y - p.y);
        worst = std::max(worst, std::abs(std::hypot(x - cx, y - cy) - r));
      }
    }
    return worst;
  };

  FitParams fp;
  fp.max_offset = 6.0f;
  auto fitted = FitPolygonToEdges(f, poly, fp);
  EXPECT_GT(fitted.size(), poly.size());
  EXPECT_GT(sample_max_error(poly), 3.0f);
  EXPECT_LT(sample_max_error(fitted), 1.5f);

  // Original vertices are preserved (densification, not replacement).
  for (const auto& v : poly)
    EXPECT_NE(std::find(fitted.begin(), fitted.end(), v), fitted.end());

  // Every new vertex stays within max_offset of the original outline.
  for (const auto& q : fitted)
  {
    float best = 1e9f;
    for (size_t i = 0; i < poly.size(); ++i)
    {
      const auto& a = poly[i];
      const auto& b = poly[(i + 1) % poly.size()];
      best = std::min(
          best, edgefit::DistanceToSegment({static_cast<float>(q.x), static_cast<float>(q.y)},
                                           {static_cast<float>(a.x), static_cast<float>(a.y)},
                                           {static_cast<float>(b.x), static_cast<float>(b.y)}));
    }
    EXPECT_LE(best, fp.max_offset + 1e-3f);
  }
}

TEST(FitPolygonTest, SnapVerticesMovesOffsetVertices)
{
  const int w = 320, h = 240;
  const float cx = 160.0f, cy = 120.0f, r = 70.0f;
  auto f = BuildEdgeField(synthetic::Circle(w, h, cx, cy, r), w, h, 1.0f);
  std::vector<Point2D> poly;
  for (int k = 0; k < 12; ++k)
  {
    const float a = 2.0f * kPi * static_cast<float>(k) / 12.0f;
    poly.push_back({static_cast<int>(std::lround(cx + (r + 3.0f) * std::cos(a))),
                    static_cast<int>(std::lround(cy + (r + 3.0f) * std::sin(a)))});
  }
  FitParams fp;
  fp.snap_vertices = true;
  auto fitted = FitPolygonToEdges(f, poly, fp);
  for (const auto& q : fitted)
    EXPECT_LE(DistToCircle(q, cx, cy, r), 1.5f);
}

TEST(FitPolygonTest, TooFewPointsReturnedUnchanged)
{
  auto f = BuildEdgeField(synthetic::Rectangle(50, 50, 10, 10, 40, 40), 50, 50, 1.0f);
  std::vector<Point2D> two = {{1, 1}, {5, 5}};
  EXPECT_EQ(FitPolygonToEdges(f, two, FitParams{}), two);
}

TEST(LiveWireTest, ImageBorderSegmentStaysStraight)
{
  const int w = 120, h = 100;
  // Object touches the top border; the top edge of the polygon lies on the frame.
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, 30, 0, 90, 70), w, h, 1.0f);
  auto path = LiveWirePath(f, {30, 0}, {90, 0}, LiveWireParams{});
  EXPECT_EQ(path, (std::vector<Point2D>{{30, 0}, {90, 0}}));
}

TEST(LiveWireTest, NoEdgeKeepsStraightSegment)
{
  const int w = 200, h = 150;
  // Weak noise-like texture only (no step) inside a large hot region.
  auto data = synthetic::Rectangle(w, h, 20, 20, 180, 130);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      data[static_cast<size_t>(y) * w + x] += 0.05f * static_cast<float>((x * 7 + y * 13) % 5);
  auto f = BuildEdgeField(data, w, h, 1.0f);
  LiveWireParams p;
  p.max_offset = 4.0f;
  auto path = LiveWirePath(f, {60, 60}, {140, 90}, p);
  EXPECT_EQ(path, (std::vector<Point2D>{{60, 60}, {140, 90}}));
}

TEST(LiveWireTest, EndpointsOutsideImageAreClamped)
{
  const int w = 40, h = 30;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, 10, 10, 30, 20), w, h, 1.0f);
  auto path = LiveWirePath(f, {-5, -5}, {w + 5, h + 5}, LiveWireParams{});
  ASSERT_GE(path.size(), 2u);
  for (const auto& p : path)
  {
    EXPECT_GE(p.x, 0);
    EXPECT_GE(p.y, 0);
    EXPECT_LT(p.x, w);
    EXPECT_LT(p.y, h);
  }
}

TEST(LiveWireTest, InvalidFieldReturnsInputUnchanged)
{
  const edgefit::EdgeField empty;
  const Point2D a{1, 2}, b{5, 6};
  auto path = LiveWirePath(empty, a, b, LiveWireParams{});
  ASSERT_EQ(path.size(), 2u);
  EXPECT_EQ(path[0], a);
  EXPECT_EQ(path[1], b);
  EXPECT_EQ(SnapToGradientMaximum(empty, a, SnapParams{}), a);
  const std::vector<Point2D> poly{{0, 0}, {10, 0}, {5, 10}};
  EXPECT_EQ(FitPolygonToEdges(empty, poly, FitParams{}), poly);
}

TEST(DouglasPeuckerTest, ShortInputsAreReturnedUnchanged)
{
  EXPECT_TRUE(SimplifyDouglasPeucker({}, 1.0f).empty());
  const std::vector<Point2D> one{{3, 4}};
  EXPECT_EQ(SimplifyDouglasPeucker(one, 1.0f), one);
  const std::vector<Point2D> two{{0, 0}, {9, 9}};
  EXPECT_EQ(SimplifyDouglasPeucker(two, 1.0f), two);
}

TEST(DouglasPeuckerTest, ZeroToleranceKeepsNonCollinearVertices)
{
  const std::vector<Point2D> zigzag{{0, 0}, {1, 1}, {2, 0}, {3, 1}, {4, 0}};
  EXPECT_EQ(SimplifyDouglasPeucker(zigzag, 0.0f), zigzag);
}

TEST(LiveWireTest, EveryImageBorderSegmentStaysStraight)
{
  const int w = 40, h = 30;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, 10, 10, 30, 20), w, h, 1.0f);
  const LiveWireParams p;
  const std::vector<std::pair<Point2D, Point2D>> borders{
      {{3, 0}, {35, 0}}, {{3, h - 1}, {35, h - 1}}, {{0, 3}, {0, 25}}, {{w - 1, 3}, {w - 1, 25}}};
  for (const auto& [a, b] : borders)
  {
    auto path = LiveWirePath(f, a, b, p);
    ASSERT_EQ(path.size(), 2u);
    EXPECT_EQ(path[0], a);
    EXPECT_EQ(path[1], b);
  }
}

TEST(LiveWireTest, EndpointsOnDifferentBordersAreTraced)
{
  // Hot block touching the top-left corner: its edge runs from the top to the left border.
  const int w = 40, h = 30;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, 0, 0, 15, 12), w, h, 1.0f);
  auto path = LiveWirePath(f, {15, 0}, {0, 12}, LiveWireParams{});
  EXPECT_GT(path.size(), 2u);  // not kept straight: the rule applies to one border only
}

// ---------------------------------------------------------------------------
// Continuous (double) interface over the integer grid (PS-007)
// ---------------------------------------------------------------------------

namespace
{

bool IsWholeSample(Point2D p)
{
  return p.x == std::floor(p.x) && p.y == std::floor(p.y);
}

}  // namespace

TEST(SnapTest, NoEdgeKeepsSubPixelInputUnchanged)
{
  auto f = BuildEdgeField(synthetic::Circle(200, 200, 100.0f, 100.0f, 40.0f), 200, 200, 1.0f);
  SnapParams sp;
  sp.radius = 4.0f;
  const Point2D far_away{20.3, 20.7};
  EXPECT_EQ(SnapToGradientMaximum(f, far_away, sp), far_away);
  EXPECT_EQ(SnapToGradientMaximum(f, far_away, sp, Vec2{1.0f, 0.0f}), far_away);
  // Outside the field and no edge: the position is not clamped either
  const Point2D outside{-5.25, 250.5};
  EXPECT_EQ(SnapToGradientMaximum(f, outside, sp), outside);
}

TEST(SnapTest, SubPixelInputSnapsToWholeSampleOnBoundary)
{
  const float cx = 100.0f, cy = 100.0f, r = 40.0f;
  auto f = BuildEdgeField(synthetic::Circle(200, 200, cx, cy, r), 200, 200, 1.0f);
  SnapParams sp;
  sp.radius = 4.0f;
  for (const Point2D start : {Point2D{142.4, 100.3}, Point2D{137.6, 99.8}})
  {
    const Point2D along = SnapToGradientMaximum(f, start, sp, Vec2{1.0f, 0.0f});
    EXPECT_TRUE(IsWholeSample(along)) << along.x << "," << along.y;
    EXPECT_LE(DistToCircle(along, cx, cy, r), 1.0f);
    const Point2D disk = SnapToGradientMaximum(f, start, sp);
    EXPECT_TRUE(IsWholeSample(disk)) << disk.x << "," << disk.y;
    EXPECT_LE(DistToCircle(disk, cx, cy, r), 1.0f);
  }
}

TEST(LiveWireTest, SubPixelEndpointsAreKeptExactly)
{
  const int w = 320, h = 240;
  const int x0 = 80, y0 = 60, x1 = 220, y1 = 170;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, x0, y0, x1, y1), w, h, 1.0f);
  const Point2D a{x0 + 0.3, y0 + 30.4};
  const Point2D b{x0 + 30.25, y0 - 0.2};
  LiveWireParams p;
  p.margin = 20;
  auto path = LiveWirePath(f, a, b, p);
  ASSERT_GE(path.size(), 3u);
  EXPECT_EQ(path.front(), a);
  EXPECT_EQ(path.back(), b);
  for (size_t i = 1; i + 1 < path.size(); ++i)
  {
    EXPECT_TRUE(IsWholeSample(path[i])) << i;
    EXPECT_LE(DistToRectOutline(path[i], x0, y0, x1, y1), 1.0f);
  }
}

TEST(LiveWireTest, EndpointsInSameSampleGiveStraightSegment)
{
  auto f = BuildEdgeField(synthetic::Rectangle(50, 50, 10, 10, 40, 40), 50, 50, 1.0f);
  const Point2D a{10.1, 10.2};
  const Point2D b{9.8, 10.4};
  EXPECT_EQ(LiveWirePath(f, a, b, LiveWireParams{}), (std::vector<Point2D>{a, b}));
  EXPECT_EQ(LiveWirePath(f, a, a, LiveWireParams{}), (std::vector<Point2D>{a}));
}

TEST(LiveWireTest, InvalidFieldReturnsInputs)
{
  edgefit::EdgeField empty;
  const Point2D a{1.5, 2.5}, b{7.25, 3.75};
  EXPECT_EQ(LiveWirePath(empty, a, b, LiveWireParams{}), (std::vector<Point2D>{a, b}));
  SnapParams sp;
  EXPECT_EQ(SnapToGradientMaximum(empty, a, sp), a);
}

TEST(FitPolygonTest, KeepsSubPixelVerticesWithoutSnap)
{
  const int w = 320, h = 240;
  const float cx = 160.0f, cy = 120.0f, r = 60.0f;
  auto f = BuildEdgeField(synthetic::Circle(w, h, cx, cy, r), w, h, 1.0f);
  std::vector<Point2D> poly;
  for (int k = 0; k < 8; ++k)
  {
    const double a = 2.0 * 3.14159265358979 * k / 8.0;
    poly.push_back({static_cast<double>(cx) + static_cast<double>(r) * std::cos(a) + 0.37,
                    static_cast<double>(cy) + static_cast<double>(r) * std::sin(a) - 0.21});
  }
  FitParams fp;
  fp.snap_vertices = false;
  const auto fitted = FitPolygonToEdges(f, poly, fp);
  EXPECT_GT(fitted.size(), poly.size());
  for (const auto& v : poly)
    EXPECT_NE(std::find(fitted.begin(), fitted.end(), v), fitted.end()) << v.x << "," << v.y;
}

TEST(LiveWireTest, NoPathInCorridorKeepsExactStraightSegment)
{
  // A corridor of 0.1 px around a 10:3 slope is not 8-connected: A* finds no path and the
  // straight segment between the exact (sub-pixel) inputs is kept.
  auto f = BuildEdgeField(synthetic::Rectangle(60, 60, 20, 20, 50, 50), 60, 60, 1.0f);
  LiveWireParams p;
  p.max_offset = 0.1f;
  p.keep_image_border_straight = false;
  const Point2D a{10.2, 10.1}, b{20.3, 12.9};
  EXPECT_EQ(LiveWirePath(f, a, b, p), (std::vector<Point2D>{a, b}));
}

// ---------------------------------------------------------------------------
// Non-finite inputs (a "nan" in a file or plugin output must not index out of bounds)
// ---------------------------------------------------------------------------

TEST(NonFiniteInputTest, SnapReturnsInputUnchanged)
{
  auto f = BuildEdgeField(synthetic::Circle(100, 100, 50.0f, 50.0f, 20.0f), 100, 100, 1.0f);
  SnapParams sp;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  for (const Point2D p :
       {Point2D{nan, 50.0}, Point2D{70.0, nan}, Point2D{inf, 50.0}, Point2D{70.0, -inf}})
  {
    const Point2D along = SnapToGradientMaximum(f, p, sp, Vec2{1.0f, 0.0f});
    const Point2D disk = SnapToGradientMaximum(f, p, sp);
    EXPECT_FALSE(segcore::IsFinite(along));
    EXPECT_FALSE(segcore::IsFinite(disk));
  }
}

TEST(NonFiniteInputTest, SnapWithNonFiniteNormalReturnsInput)
{
  auto f = BuildEdgeField(synthetic::Circle(100, 100, 50.0f, 50.0f, 20.0f), 100, 100, 1.0f);
  SnapParams sp;
  const float nanf = std::numeric_limits<float>::quiet_NaN();
  const Point2D p{68.0, 50.0};
  EXPECT_EQ(SnapToGradientMaximum(f, p, sp, Vec2{nanf, 0.0f}), p);
  EXPECT_EQ(SnapToGradientMaximum(f, p, sp, Vec2{std::numeric_limits<float>::infinity(), 1.0f}), p);
}

TEST(NonFiniteInputTest, LiveWireReturnsStraightSegment)
{
  auto f = BuildEdgeField(synthetic::Rectangle(50, 50, 10, 10, 40, 40), 50, 50, 1.0f);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto path = LiveWirePath(f, {nan, 10.0}, {40.0, 10.0}, LiveWireParams{});
  ASSERT_EQ(path.size(), 2u);
  EXPECT_TRUE(std::isnan(path[0].x));
  EXPECT_EQ(path[1], (Point2D{40.0, 10.0}));
  const auto path2 =
      LiveWirePath(f, {10.0, 10.0}, {std::numeric_limits<double>::infinity(), 40.0}, {});
  EXPECT_EQ(path2.size(), 2u);
}

TEST(NonFiniteInputTest, FitPolygonReturnsInputUnchanged)
{
  auto f = BuildEdgeField(synthetic::Rectangle(50, 50, 10, 10, 40, 40), 50, 50, 1.0f);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::vector<Point2D> poly = {{10, 10}, {40, 10}, {40, nan}, {10, 40}};
  FitParams fp;
  fp.snap_vertices = true;
  const auto fitted = FitPolygonToEdges(f, poly, fp);
  ASSERT_EQ(fitted.size(), poly.size());
  EXPECT_TRUE(std::isnan(fitted[2].y));
  EXPECT_EQ(fitted[0], poly[0]);
}

TEST(FitPolygonTest, KeepsVerticesOutsideTheFieldExactly)
{
  // Image border vertices lie half a sample outside the grid (sample = image - 0.5). Fitting
  // without snap must keep them, not move them to the clamped sample.
  const int w = 64, h = 48;
  auto f = BuildEdgeField(synthetic::Rectangle(w, h, 20, 15, 44, 33), w, h, 1.0f);
  const std::vector<Point2D> poly{
      {-0.5, -0.5}, {31.25, -0.5}, {w - 0.5, -0.5}, {w - 0.5, h - 0.5}, {-0.5, h - 0.5}};
  FitParams fp;
  fp.snap_vertices = false;
  const auto fitted = FitPolygonToEdges(f, poly, fp);
  for (const auto& v : poly)
    EXPECT_NE(std::find(fitted.begin(), fitted.end(), v), fitted.end()) << v.x << "," << v.y;
  for (const auto& v : fitted)
  {
    EXPECT_GE(v.x, -0.5);
    EXPECT_GE(v.y, -0.5);
  }
}
