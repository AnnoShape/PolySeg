// Backward compatibility of the label format: edge fitting only adds vertices,
// the file stays a plain normalized polygon ("class x1 y1 x2 y2 ...").

#include <edgefit/edge_field.h>
#include <edgefit/livewire.h>
#include <gtest/gtest.h>
#include <segcore/annotation_set.h>
#include <segcore/normalized_format_serializer.h>

#include <algorithm>
#include <cmath>
#include <sstream>

#include "synthetic.h"

using segcore::AnnotationSet;
using segcore::NormalizedFormatToSegments;
using segcore::Point2D;
using segcore::SegmentsToNormalizedFormat;

namespace
{

// Label file as written by earlier PolySeg versions (320x240 image).
const char* kLegacyLabel =
    "0 0.250000 0.250000 0.750000 0.250000 0.750000 0.750000 0.250000 0.750000\n"
    "1 0.100000 0.100000 0.200000 0.100000 0.150000 0.200000\n";

}  // namespace

TEST(FormatCompatTest, LegacyFileRoundTripsUnchanged)
{
  for (auto [w, h] : {std::pair{320, 240}, std::pair{640, 480}})
  {
    auto segs = NormalizedFormatToSegments(kLegacyLabel, w, h);
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_EQ(SegmentsToNormalizedFormat(segs, w, h), kLegacyLabel) << w << "x" << h;
  }
}

TEST(FormatCompatTest, LegacyFileThroughAnnotationSetIsUnchanged)
{
  const int w = 320, h = 240;
  AnnotationSet set;
  for (const auto& s : NormalizedFormatToSegments(kLegacyLabel, w, h))
  {
    auto id = set.BeginSegment(s.class_id);
    for (const auto& p : s.points)
      set.AddPoint(id, p);
    set.CommitSegment(id);
  }
  EXPECT_EQ(SegmentsToNormalizedFormat(set.GetSegments(), w, h), kLegacyLabel);
}

TEST(FormatCompatTest, FittedPolygonIsStillOneNormalizedLine)
{
  const int w = 320, h = 240;
  auto field = edgefit::BuildEdgeField(synthetic::Circle(w, h, 160.0f, 120.0f, 60.0f), w, h, 1.0f);

  AnnotationSet set;
  auto id = set.BeginSegment(0);
  for (int k = 0; k < 8; ++k)
  {
    const float a = 6.2831853f * static_cast<float>(k) / 8.0f;
    set.AddPoint(id, {static_cast<int>(std::lround(160.0f + 60.0f * std::cos(a))),
                      static_cast<int>(std::lround(120.0f + 60.0f * std::sin(a)))});
  }
  set.CommitSegment(id);
  const std::string before = SegmentsToNormalizedFormat(set.GetSegments(), w, h);

  auto fitted = edgefit::FitPolygonToEdges(field, set.GetSegment(id)->points, edgefit::FitParams{});
  set.ReplacePoints({{id, fitted}});
  const std::string text = SegmentsToNormalizedFormat(set.GetSegments(), w, h);

  // One line, class id first, even number of coordinates, all in [0, 1].
  ASSERT_EQ(std::count(text.begin(), text.end(), '\n'), 1);
  std::istringstream is(text);
  int class_id = -1;
  is >> class_id;
  EXPECT_EQ(class_id, 0);
  std::vector<double> coords;
  double v = 0.0;
  while (is >> v)
    coords.push_back(v);
  EXPECT_EQ(coords.size() % 2, 0u);
  EXPECT_EQ(coords.size(), 2 * fitted.size());
  EXPECT_GT(fitted.size(), 8u);
  for (double c : coords)
  {
    EXPECT_GE(c, 0.0);
    EXPECT_LE(c, 1.0);
  }

  // Re-reading gives the same vertices (coordinates are continuous, so up to the 6-decimal
  // precision of the file) and the same file content; undo restores the original file content.
  auto reread = NormalizedFormatToSegments(text, w, h);
  ASSERT_EQ(reread.size(), 1u);
  ASSERT_EQ(reread[0].points.size(), fitted.size());
  for (size_t i = 0; i < fitted.size(); ++i)
  {
    EXPECT_NEAR(reread[0].points[i].x, fitted[i].x, 0.5e-6 * w + 1e-9);
    EXPECT_NEAR(reread[0].points[i].y, fitted[i].y, 0.5e-6 * h + 1e-9);
  }
  EXPECT_EQ(SegmentsToNormalizedFormat(reread, w, h), text);
  set.Undo();
  EXPECT_EQ(SegmentsToNormalizedFormat(set.GetSegments(), w, h), before);
  set.Redo();
  EXPECT_EQ(SegmentsToNormalizedFormat(set.GetSegments(), w, h), text);
}
