#include <segcore/geometry.h>
#include <segcore/normalized_format_serializer.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>
#include <sstream>
#include <system_error>

namespace segcore
{

namespace
{

// Parses a whole token as a number independently of the C locale. std::stod
// follows LC_NUMERIC, which Qt sets from the environment: with a decimal-comma
// locale "0.164062" silently parsed as 0 and the next save overwrote the file.
// A leading '+' is accepted for compatibility with the previous parser.
template <typename T>
bool ParseToken(const std::string& token, T& value)
{
  const char* begin = token.data();
  const char* end = token.data() + token.size();
  if (begin != end && *begin == '+')
  {
    ++begin;
  }
  const auto [ptr, ec] = std::from_chars(begin, end, value);
  return ec == std::errc() && ptr == end;
}

bool ParseCoordinate(const std::string& token, double& value)
{
  return ParseToken(token, value) && std::isfinite(value);
}

// Continuous pixel coordinate (not rounded to pixels, see Point2D).
bool ScaleCoordinate(double normalized, int size, double& pixel)
{
  const double scaled = normalized * size;
  // A finite but huge token such as 1e308 would overflow later arithmetic
  if (!(std::fabs(scaled) <= kMaxPixelCoordinate))
  {
    return false;
  }
  pixel = scaled;
  return true;
}

// Appends ` value` with `precision` decimals (fixed, '.' decimal point
// independent of the locale). A value that rounds to zero is written as
// 0.000000, never -0.000000 (integer pixels of earlier versions never gave a
// negative zero; -1e-7 or -0.0 now would).
void AppendCoordinate(std::string& out, double value, int precision)
{
  std::array<char, 400> buf{};
  const auto result = std::to_chars(buf.data(), buf.data() + buf.size(), value,
                                    std::chars_format::fixed, precision);
  const char* begin = buf.data();
  const char* end = result.ptr;
  if (*begin == '-' && std::find_if(begin, end, [](char c) { return c >= '1' && c <= '9'; }) == end)
  {
    ++begin;
  }
  out += ' ';
  out.append(begin, end);
}

}  // namespace

int ClampNormalizedPrecision(int precision)
{
  return std::clamp(precision, kMinNormalizedPrecision, kMaxNormalizedPrecision);
}

std::string SegmentsToNormalizedFormat(const std::vector<Segment>& segs, int w, int h,
                                       int precision)
{
  // No size, no normalized coordinates: avoids inf/nan tokens in the output
  if (w <= 0 || h <= 0)
  {
    return {};
  }
  const int decimals = ClampNormalizedPrecision(precision);
  std::string out;
  for (const auto& seg : segs)
  {
    if (seg.points.size() < static_cast<size_t>(kMinPolygonPoints))
    {
      continue;
    }
    out += std::to_string(seg.class_id);
    for (const auto& p : seg.points)
    {
      AppendCoordinate(out, p.x / w, decimals);
      AppendCoordinate(out, p.y / h, decimals);
    }
    out += '\n';
  }
  return out;
}

std::vector<Segment> NormalizedFormatToSegments(const std::string& text, int w, int h)
{
  return NormalizedFormatToSegments(text, w, h, nullptr);
}

std::vector<Segment> NormalizedFormatToSegments(const std::string& text, int w, int h,
                                                NormalizedParseReport* report)
{
  std::vector<Segment> result;
  std::istringstream stream(text);
  std::string line;
  SegmentId next_id = 1;
  int line_number = 0;
  const auto note = [&](NormalizedLineIssue issue)
  {
    if (report != nullptr) report->diagnostics.push_back({line_number, issue});
  };
  while (std::getline(stream, line))
  {
    ++line_number;
    std::istringstream ls(line);
    std::vector<std::string> tokens;
    std::string token;
    while (ls >> token)
    {
      tokens.push_back(token);
    }
    if (tokens.empty())
    {
      continue;
    }
    if (tokens.size() < static_cast<size_t>(1 + 2 * kMinPolygonPoints))
    {
      note(NormalizedLineIssue::kTooFewPoints);
      continue;
    }
    Segment seg;
    if (!ParseToken(tokens[0], seg.class_id))
    {
      note(NormalizedLineIssue::kInvalidClassId);
      continue;
    }
    std::optional<NormalizedLineIssue> issue;
    for (size_t i = 1; i + 1 < tokens.size(); i += 2)
    {
      double nx = 0.0;
      double ny = 0.0;
      Point2D point;
      if (!ParseCoordinate(tokens[i], nx) || !ParseCoordinate(tokens[i + 1], ny))
      {
        issue = NormalizedLineIssue::kInvalidCoordinate;
        break;
      }
      if (!ScaleCoordinate(nx, w, point.x) || !ScaleCoordinate(ny, h, point.y))
      {
        issue = NormalizedLineIssue::kCoordinateOutOfRange;
        break;
      }
      seg.points.push_back(point);
    }
    if (issue)
    {
      note(*issue);
      continue;
    }
    // The loop above ignores an unpaired last token; the line is still loaded
    if (tokens.size() % 2 == 0)
    {
      note(NormalizedLineIssue::kOddCoordinateCount);
    }
    seg.id = next_id++;
    result.push_back(std::move(seg));
  }
  return result;
}

int NormalizedParseReport::SkippedLineCount() const
{
  return static_cast<int>(
      std::count_if(diagnostics.begin(), diagnostics.end(), [](const NormalizedLineDiagnostic& d)
                    { return d.issue != NormalizedLineIssue::kOddCoordinateCount; }));
}

const char* NormalizedLineIssueToString(NormalizedLineIssue issue)
{
  switch (issue)
  {
    case NormalizedLineIssue::kTooFewPoints:
      return "too few points";
    case NormalizedLineIssue::kInvalidClassId:
      return "invalid class id";
    case NormalizedLineIssue::kInvalidCoordinate:
      return "invalid coordinate";
    case NormalizedLineIssue::kCoordinateOutOfRange:
      return "coordinate out of range";
    case NormalizedLineIssue::kOddCoordinateCount:
      return "odd number of coordinates, last token ignored";
  }
  return "unknown issue";
}

std::string DescribeParseReport(const NormalizedParseReport& report, int max_lines)
{
  std::string out;
  const size_t shown = std::min(report.diagnostics.size(),
                                static_cast<size_t>(std::max(0, max_lines)));
  for (size_t i = 0; i < shown; ++i)
  {
    if (!out.empty()) out += "; ";
    out += "line " + std::to_string(report.diagnostics[i].line_number) + ": " +
           NormalizedLineIssueToString(report.diagnostics[i].issue);
  }
  if (shown < report.diagnostics.size())
  {
    if (!out.empty()) out += "; ";
    out += "...and " + std::to_string(report.diagnostics.size() - shown) + " more";
  }
  return out;
}

std::string SegmentsToNormalizedBoxes(const std::vector<Segment>& segs, int w, int h, int precision)
{
  // No size, no normalized coordinates: avoids inf/nan tokens in the output
  if (w <= 0 || h <= 0)
  {
    return {};
  }
  const int decimals = ClampNormalizedPrecision(precision);
  std::string out;
  for (const auto& seg : segs)
  {
    if (seg.points.size() < static_cast<size_t>(kMinPolygonPoints))
    {
      continue;
    }
    const BoundingBox box = PolygonBoundingBox(seg.points);
    out += std::to_string(seg.class_id);
    AppendCoordinate(out, (box.x + box.width / 2.0) / w, decimals);
    AppendCoordinate(out, (box.y + box.height / 2.0) / h, decimals);
    AppendCoordinate(out, box.width / w, decimals);
    AppendCoordinate(out, box.height / h, decimals);
    out += '\n';
  }
  return out;
}

}  // namespace segcore
