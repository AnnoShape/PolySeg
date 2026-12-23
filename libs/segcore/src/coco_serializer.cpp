#include <segcore/coco_serializer.h>
#include <segcore/geometry.h>

#include <array>
#include <charconv>
#include <cstdio>
#include <sstream>

namespace segcore
{

namespace
{

// Shortest text that reads back as the same double, independent of the C
// locale. Whole numbers print without a decimal point (100), so integer pixel
// coordinates keep their previous output.
std::string FormatNumber(double value)
{
  std::array<char, 32> buf{};
  const auto result = std::to_chars(buf.data(), buf.data() + buf.size(), value);
  return std::string(buf.data(), result.ptr);
}

// Area from twice the area. Integer vertices give a multiple of 0.5, printed
// with at least one decimal (150.0, 1.5); sub-pixel vertices print exactly.
std::string FormatArea(double double_area)
{
  std::string text = FormatNumber(double_area / 2.0);
  if (text.find_first_of(".en") == std::string::npos)
  {
    text += ".0";
  }
  return text;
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
          << ", \"category_id\": " << seg.class_id << ", \"segmentation\": [[";
      for (size_t p = 0; p < seg.points.size(); ++p)
      {
        if (p > 0)
          out << ", ";
        out << FormatNumber(seg.points[p].x) << ", " << FormatNumber(seg.points[p].y);
      }
      const BoundingBox box = PolygonBoundingBox(seg.points);
      out << "]], \"bbox\": [" << FormatNumber(box.x) << ", " << FormatNumber(box.y) << ", "
          << FormatNumber(box.width) << ", " << FormatNumber(box.height)
          << "], \"area\": " << FormatArea(PolygonDoubleArea(seg.points)) << ", \"iscrowd\": 0}";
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
