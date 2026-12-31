#include <segcore/coco_serializer.h>
#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace segcore
{

namespace
{

// Shortest fixed-point text that reads back as the same double, independent of
// the C locale (never exponent notation such as 1e+05). Whole numbers print
// without a decimal point (100), so integer pixel coordinates keep their
// previous output.
std::string FormatNumber(double value)
{
  std::array<char, 400> buf{};
  const auto result =
      std::to_chars(buf.data(), buf.data() + buf.size(), value, std::chars_format::fixed);
  return std::string(buf.data(), result.ptr);
}

// Area from twice the area. Integer vertices give a multiple of 0.5, printed
// with at least one decimal (150.0, 1.5); sub-pixel vertices print exactly.
std::string FormatArea(double double_area)
{
  std::string text = FormatNumber(double_area / 2.0);
  if (text.find('.') == std::string::npos)
  {
    text += ".0";
  }
  return text;
}

// Decimals of a pixel coordinate that a 6-decimal normalized label value
// resolves for an image dimension of `size` pixels: one label step is
// size * 1e-6 px, so 6 - ceil(log10(size)) decimals (320 -> 3, 1000 -> 3,
// 1001 -> 2, 3000 -> 2), at least 0. ceil(log10(size)) is the number of decimal
// digits of size - 1, computed with integers (floating log10 is inexact at
// powers of ten). -1 (no rounding) for an unknown size.
int ResolutionDecimals(int size)
{
  if (size <= 0)
  {
    return -1;
  }
  int digits = 0;
  for (int rest = size - 1; rest > 0; rest /= 10)
  {
    ++digits;
  }
  return std::max(0, 6 - digits);
}

double RoundToDecimals(double value, int decimals)
{
  if (decimals < 0)
  {
    return value;
  }
  const double scale = std::pow(10.0, decimals);
  return std::round(value * scale) / scale;
}

}  // namespace

std::string JsonQuote(const std::string& text)
{
  std::string out;
  out.reserve(text.size() + 2);
  out += '"';
  for (const char c : text)
  {
    switch (c)
    {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (static_cast<unsigned char>(c) < 0x20)
        {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
          out += buf;
        }
        else
        {
          out += c;
        }
    }
  }
  out += '"';
  return out;
}

std::string ToCocoJson(const std::vector<CocoImage>& images,
                       const std::vector<CocoCategory>& categories, const std::string& description)
{
  std::ostringstream out;
  out << "{\n";
  out << "  \"info\": {\"description\": " << JsonQuote(description) << ", \"version\": \"1.0\"},\n";
  out << "  \"licenses\": [],\n";

  out << "  \"images\": [";
  for (size_t i = 0; i < images.size(); ++i)
  {
    const CocoImage& img = images[i];
    out << (i == 0 ? "\n" : ",\n");
    out << "    {\"id\": " << img.id << ", \"file_name\": " << JsonQuote(img.file_name)
        << ", \"width\": " << img.width << ", \"height\": " << img.height << "}";
  }
  out << (images.empty() ? "],\n" : "\n  ],\n");

  out << "  \"annotations\": [";
  int annotation_id = 1;
  for (const CocoImage& img : images)
  {
    for (const Segment& seg : img.segments)
    {
      if (seg.points.size() < static_cast<size_t>(kMinPolygonPoints))
      {
        continue;
      }
      out << (annotation_id == 1 ? "\n" : ",\n");
      out << "    {\"id\": " << annotation_id << ", \"image_id\": " << img.id
          << ", \"category_id\": " << seg.class_id << ", \"segmentation\": [";
      // Vertices read back from a label file carry its rounding noise (238.99992
      // for 239 at h = 240): round them to the resolution of the label file and
      // derive bbox and area from the rounded vertices.
      const int dx = ResolutionDecimals(img.width);
      const int dy = ResolutionDecimals(img.height);
      std::vector<Point2D> points;
      points.reserve(seg.points.size());
      for (const Point2D& p : seg.points)
      {
        points.push_back({RoundToDecimals(p.x, dx), RoundToDecimals(p.y, dy)});
      }
      // One polygon per part; its holes stay connected to it, as COCO polygons have none
      const std::vector<Outline> parts = SplitParts(points);
      for (size_t part = 0; part < parts.size(); ++part)
      {
        out << (part == 0 ? "[" : ", [");
        for (size_t p = 0; p < parts[part].size(); ++p)
        {
          if (p > 0)
            out << ", ";
          out << FormatNumber(parts[part][p].x) << ", " << FormatNumber(parts[part][p].y);
        }
        out << "]";
      }
      const BoundingBox box = PolygonBoundingBox(points);
      const double double_area =
          RoundToDecimals(PolygonDoubleArea(points), dx < 0 || dy < 0 ? -1 : dx + dy);
      out << "], \"bbox\": [" << FormatNumber(box.x) << ", " << FormatNumber(box.y) << ", "
          << FormatNumber(RoundToDecimals(box.width, dx)) << ", "
          << FormatNumber(RoundToDecimals(box.height, dy))
          << "], \"area\": " << FormatArea(double_area) << ", \"iscrowd\": 0}";
      ++annotation_id;
    }
  }
  out << (annotation_id == 1 ? "],\n" : "\n  ],\n");

  out << "  \"categories\": [";
  for (size_t i = 0; i < categories.size(); ++i)
  {
    out << (i == 0 ? "\n" : ",\n");
    out << "    {\"id\": " << categories[i].id << ", \"name\": " << JsonQuote(categories[i].name)
        << ", \"supercategory\": \"\"}";
  }
  out << (categories.empty() ? "]\n" : "\n  ]\n");
  out << "}\n";
  return out.str();
}

}  // namespace segcore
