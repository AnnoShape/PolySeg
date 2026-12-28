#ifndef POLYSEG_SEGCORE_COCO_SERIALIZER_H
#define POLYSEG_SEGCORE_COCO_SERIALIZER_H

#include <segcore/segment.h>

#include <string>
#include <vector>

namespace segcore
{

// One COCO category. `id` is the class id stored in the label files, so the
// native .txt files and the COCO export use the same numbers. It may be 0,
// which some pipelines reserve for the background.
struct CocoCategory
{
  int id = 0;
  std::string name;
};

// One COCO image with its polygons in pixel coordinates.
struct CocoImage
{
  int id = 0;
  std::string file_name;  // UTF-8, relative to the dataset image directory
  int width = 0;
  int height = 0;
  std::vector<Segment> segments;
};

// Builds a COCO instance segmentation document (object detection format):
//   info, licenses (empty), images, annotations, categories.
// Each polygon with at least kMinPolygonPoints vertices becomes one annotation
// with `segmentation` [[x1, y1, ...]] (pixels, rounded to the resolution of a
// 6-decimal label file: 6 - ceil(log10(image width / height)) decimals, none
// for an image size of 0), `bbox` [x, y, width, height],
// `area` (shoelace polygon area, see PolygonDoubleArea(): self-intersecting
// polygons under-count), `iscrowd` 0 and `category_id` = its class id.
// Annotation ids are 1-based and follow the order of images and segments.
// The output is deterministic (no timestamps) and ends with a newline.
std::string ToCocoJson(const std::vector<CocoImage>& images,
                       const std::vector<CocoCategory>& categories,
                       const std::string& description = std::string());

// JSON string literal for `text` (quoted, escaped). `text` is UTF-8 and is
// passed through unchanged apart from the characters JSON requires to escape.
std::string JsonQuote(const std::string& text);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_COCO_SERIALIZER_H
