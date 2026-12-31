#ifndef POLYSEG_SEGCORE_NORMALIZED_FORMAT_SERIALIZER_H
#define POLYSEG_SEGCORE_NORMALIZED_FORMAT_SERIALIZER_H

#include <segcore/segment.h>

#include <string>
#include <vector>

namespace segcore
{

// Decimal places of the native label files (labels/*.txt). Every PolySeg
// version writes six decimals; changing this default changes the bytes of every
// saved label file.
constexpr int kDefaultNormalizedPrecision = 6;
// Accepted precision range; values outside it are clamped by
// ClampNormalizedPrecision(). Below three decimals normalized coordinates lose
// whole pixels even on small images (precision 0 turns every value into 0 or 1).
constexpr int kMinNormalizedPrecision = 3;
constexpr int kMaxNormalizedPrecision = 10;

// Largest accepted magnitude of a pixel coordinate read from normalized
// values. Far beyond any real image, yet small enough that a conversion to int
// (drawing) is defined and later arithmetic on vertices (drawing offsets,
// areas) cannot overflow. Lines with a coordinate beyond it are skipped.
constexpr int kMaxPixelCoordinate = 1 << 20;

// The single clamping rule for every precision value (serializer, project
// file, settings).
int ClampNormalizedPrecision(int precision);

// Native segmentation format (a contract, see docs/label-format.md): one line per polygon,
// `class_id x1 y1 x2 y2 ...`, coordinates divided by the image size.
// Polygons with fewer than kMinPolygonPoints vertices are skipped.
// Normalization follows the pixel-edge convention of Point2D: x_norm = x / w,
// y_norm = y / h, so the right/bottom image edge is 1.0. Loading does not round
// to pixels, so a file loaded and saved again is reproduced exactly at the
// precision it was written with.
std::string SegmentsToNormalizedFormat(const std::vector<Segment>& segs, int w, int h,
                                       int precision = kDefaultNormalizedPrecision);
std::vector<Segment> NormalizedFormatToSegments(const std::string& text, int w, int h);

// Why a line of a normalized label file was not read exactly as written.
enum class NormalizedLineIssue
{
  kTooFewPoints,          // fewer than kMinPolygonPoints coordinate pairs (e.g. a YOLO box line)
  kInvalidClassId,        // first token is not an integer
  kInvalidCoordinate,     // a coordinate is not a finite number
  kCoordinateOutOfRange,  // a coordinate maps beyond kMaxPixelCoordinate
  kOddCoordinateCount     // a trailing unpaired token; the line is read without it
};

struct NormalizedLineDiagnostic
{
  int line_number = 0;  // 1-based, counting every line of the text
  NormalizedLineIssue issue = NormalizedLineIssue::kTooFewPoints;
};

// What NormalizedFormatToSegments() could not read. Blank lines are not
// issues. A line with kOddCoordinateCount is still loaded (minus the trailing
// token); every other issue means the whole line was skipped. Either way,
// writing the segments back would not reproduce the file.
struct NormalizedParseReport
{
  std::vector<NormalizedLineDiagnostic> diagnostics;

  bool IsLossless() const { return diagnostics.empty(); }
  // Lines left out entirely (every issue except kOddCoordinateCount).
  int SkippedLineCount() const;
};

// Same result as the overload above; additionally fills `report` (when not
// null) without changing what is accepted.
std::vector<Segment> NormalizedFormatToSegments(const std::string& text, int w, int h,
                                                NormalizedParseReport* report);

const char* NormalizedLineIssueToString(NormalizedLineIssue issue);
// "line 2: too few points; line 5: invalid coordinate" with at most
// `max_lines` entries, followed by "; ...and N more" when there are more.
std::string DescribeParseReport(const NormalizedParseReport& report, int max_lines = 5);

// Detection format (YOLO style): one line per polygon,
// `class_id x_center y_center width height` of the axis-aligned bounding box of
// its vertices, divided by the image size. Export only; there is no reader.
std::string SegmentsToNormalizedBoxes(const std::vector<Segment>& segs, int w, int h,
                                      int precision = kDefaultNormalizedPrecision);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_NORMALIZED_FORMAT_SERIALIZER_H
