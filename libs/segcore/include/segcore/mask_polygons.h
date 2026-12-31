#ifndef POLYSEG_SEGCORE_MASK_POLYGONS_H
#define POLYSEG_SEGCORE_MASK_POLYGONS_H

#include <segcore/types.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace segcore
{

// Run lengths of a compressed COCO RLE string (the LEB128-like coding of
// pycocotools: 6 bits per character from '0', runs from the fourth on stored
// as the difference to the run two places earlier). std::nullopt for a
// malformed string.
std::optional<std::vector<int64_t>> DecodeCocoRleString(const std::string& text);

// Row-major width x height mask (1 = object) of COCO run lengths, which count
// background first, in column-major order. std::nullopt when a run is negative
// or the runs do not add up to width * height.
std::optional<std::vector<uint8_t>> CocoRleToMask(const std::vector<int64_t>& counts, int width,
                                                  int height);

struct MaskPolygons
{
  // One polygon per 4-connected region, along the pixel edges (see Point2D: a
  // single pixel (i, j) is the square i..i+1, j..j+1), without collinear
  // vertices. In the order of the regions' top-left pixels.
  std::vector<std::vector<Point2D>> outer;
  // Outlines of the holes inside the regions, traced the same way.
  std::vector<std::vector<Point2D>> holes;
};

// Outlines of the non-zero pixels of a row-major mask; empty when the mask
// size does not match width x height.
MaskPolygons TraceMask(const std::vector<uint8_t>& mask, int width, int height);

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_MASK_POLYGONS_H
