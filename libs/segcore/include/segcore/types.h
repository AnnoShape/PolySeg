#ifndef POLYSEG_SEGCORE_TYPES_H
#define POLYSEG_SEGCORE_TYPES_H

#include <cmath>
#include <cstdint>
#include <type_traits>

namespace segcore
{

namespace detail
{

// Number types accepted as coordinates: arithmetic, but not bool or a character type.
template <typename T>
constexpr bool kIsCoordinateType =
    std::is_arithmetic_v<T> && !std::is_same_v<std::remove_cv_t<T>, bool> &&
    !std::is_same_v<std::remove_cv_t<T>, char> &&
    !std::is_same_v<std::remove_cv_t<T>, signed char> &&
    !std::is_same_v<std::remove_cv_t<T>, unsigned char> &&
    !std::is_same_v<std::remove_cv_t<T>, wchar_t> &&
    !std::is_same_v<std::remove_cv_t<T>, char16_t> &&
    !std::is_same_v<std::remove_cv_t<T>, char32_t>;

}  // namespace detail

// A position in image coordinates.
//
// Coordinate convention (pixel edges, continuous): pixel (i, j) covers the square
// [i, i + 1) x [j, j + 1), so its top-left corner is (i, j) and its centre is (i + 0.5, j + 0.5).
// An image of width w and height h spans x in [0, w] and y in [0, h]; the right and bottom image
// edges are x = w and y = h. Normalized label coordinates are x / w and y / h, so the image edge
// maps to exactly 1.0. Positions are not rounded to pixels: a click at zoom > 1 or a plugin result
// keeps its sub-pixel value.
//
// Integer pixel coordinates convert implicitly and exactly (any arithmetic type except bool and
// character types is accepted, so `Point2D{px, py}` with int arguments does not need casts).
struct Point2D
{
  double x = 0.0;
  double y = 0.0;

  constexpr Point2D() = default;

  template <
      typename X, typename Y,
      typename = std::enable_if_t<detail::kIsCoordinateType<X> && detail::kIsCoordinateType<Y>>>
  constexpr Point2D(X px, Y py) : x(static_cast<double>(px)), y(static_cast<double>(py))
  {
  }

  // Exact comparison: two points are equal only if they are the same position (no tolerance).
  bool operator==(const Point2D& other) const { return x == other.x && y == other.y; }
  bool operator!=(const Point2D& other) const { return !(*this == other); }
};

// True if both coordinates are finite (not NaN or infinite).
inline bool IsFinite(Point2D p)
{
  return std::isfinite(p.x) && std::isfinite(p.y);
}

struct Rgb24
{
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;

  bool operator==(const Rgb24& other) const { return r == other.r && g == other.g && b == other.b; }
};

using ArtifactId = uint32_t;
using SegmentId = uint32_t;

constexpr ArtifactId kInvalidArtifactId = 0;
constexpr SegmentId kInvalidSegmentId = 0;

// Smallest vertex count of a valid (committable, exportable) polygon.
constexpr int kMinPolygonPoints = 3;

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_TYPES_H
