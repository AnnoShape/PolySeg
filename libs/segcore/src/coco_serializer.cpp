#include <segcore/coco_serializer.h>
#include <segcore/geometry.h>

#include <cstdio>
#include <sstream>

namespace segcore
{

namespace
{

// Area from twice the area: integer vertices give a multiple of 0.5, which is
// printed exactly with one decimal.
std::string FormatArea(int64_t double_area)
{
  std::string text = std::to_string(double_area / 2);
  text += (double_area % 2 != 0) ? ".5" : ".0";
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
        out << seg.points[p].x << ", " << seg.points[p].y;
      }
      const BoundingBox box = PolygonBoundingBox(seg.points);
      out << "]], \"bbox\": [" << box.x << ", " << box.y << ", " << box.width << ", " << box.height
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
