#include <segcore/geometry.h>
#include <segcore/normalized_format_serializer.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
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
  std::ostringstream out;
  out << std::fixed << std::setprecision(ClampNormalizedPrecision(precision));
  for (const auto& seg : segs)
  {
    if (seg.points.size() < static_cast<size_t>(kMinPolygonPoints))
    {
      continue;
    }
    out << seg.class_id;
    for (const auto& p : seg.points)
    {
      out << ' ' << p.x / w << ' ' << p.y / h;
    }
    out << '\n';
  }
  return out.str();
}

std::vector<Segment> NormalizedFormatToSegments(const std::string& text, int w, int h)
{
  std::vector<Segment> result;
  std::istringstream stream(text);
  std::string line;
  SegmentId next_id = 1;
  while (std::getline(stream, line))
  {
    if (line.empty())
    {
      continue;
    }
    std::istringstream ls(line);
    std::vector<std::string> tokens;
    std::string token;
    while (ls >> token)
    {
      tokens.push_back(token);
    }
    if (tokens.size() < static_cast<size_t>(1 + 2 * kMinPolygonPoints))
    {
      continue;
    }
    Segment seg;
    if (!ParseToken(tokens[0], seg.class_id))
    {
      continue;
    }
    bool valid = true;
    for (size_t i = 1; i + 1 < tokens.size(); i += 2)
    {
      double nx = 0.0;
      double ny = 0.0;
      Point2D point;
      if (!ParseCoordinate(tokens[i], nx) || !ParseCoordinate(tokens[i + 1], ny) ||
          !ScaleCoordinate(nx, w, point.x) || !ScaleCoordinate(ny, h, point.y))
      {
        valid = false;
        break;
      }
      seg.points.push_back(point);
    }
    if (!valid)
    {
      continue;
    }
    seg.id = next_id++;
    result.push_back(std::move(seg));
  }
  return result;
}

std::string SegmentsToNormalizedBoxes(const std::vector<Segment>& segs, int w, int h, int precision)
{
  // No size, no normalized coordinates: avoids inf/nan tokens in the output
  if (w <= 0 || h <= 0)
  {
    return {};
  }
  std::ostringstream out;
  out << std::fixed << std::setprecision(ClampNormalizedPrecision(precision));
  for (const auto& seg : segs)
  {
    if (seg.points.size() < static_cast<size_t>(kMinPolygonPoints))
    {
      continue;
    }
    const BoundingBox box = PolygonBoundingBox(seg.points);
    const double cx = (box.x + box.width / 2.0) / w;
    const double cy = (box.y + box.height / 2.0) / h;
    out << seg.class_id << ' ' << cx << ' ' << cy << ' ' << static_cast<double>(box.width) / w
        << ' ' << static_cast<double>(box.height) / h << '\n';
  }
  return out.str();
}

}  // namespace segcore
