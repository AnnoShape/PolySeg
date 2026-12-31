#include <segcore/mask_polygons.h>

#include <array>
#include <cstddef>

namespace segcore
{

namespace
{

// Directions along pixel edges, clockwise on the screen (y points down).
enum Direction : uint8_t
{
  kRight = 0,
  kDown = 1,
  kLeft = 2,
  kUp = 3
};
constexpr std::array<int, 4> kDx = {1, 0, -1, 0};
constexpr std::array<int, 4> kDy = {0, 1, 0, -1};

constexpr uint8_t Bit(int direction)
{
  return static_cast<uint8_t>(1u << static_cast<unsigned>(direction));
}

}  // namespace

std::optional<std::vector<int64_t>> DecodeCocoRleString(const std::string& text)
{
  std::vector<int64_t> counts;
  size_t pos = 0;
  while (pos < text.size())
  {
    int64_t value = 0;
    int shift = 0;
    bool more = true;
    while (more)
    {
      if (pos >= text.size() || shift > 55)
      {
        return std::nullopt;
      }
      const int c = static_cast<unsigned char>(text[pos]) - 48;
      if (c < 0 || c > 63)
      {
        return std::nullopt;
      }
      ++pos;
      value += static_cast<int64_t>(c & 0x1f) * (int64_t{1} << shift);
      shift += 5;
      more = (c & 0x20) != 0;
      if (!more && (c & 0x10) != 0)
      {
        value -= int64_t{1} << shift;  // sign extension
      }
    }
    if (counts.size() > 2)
    {
      value += counts[counts.size() - 2];
    }
    counts.push_back(value);
  }
  return counts;
}

std::optional<std::vector<uint8_t>> CocoRleToMask(const std::vector<int64_t>& counts, int width,
                                                  int height)
{
  if (width <= 0 || height <= 0)
  {
    return std::nullopt;
  }
  const int64_t total = static_cast<int64_t>(width) * height;
  int64_t sum = 0;
  for (const int64_t run : counts)
  {
    // Checked per run, so the sum cannot overflow
    if (run < 0 || run > total - sum)
    {
      return std::nullopt;
    }
    sum += run;
  }
  if (sum != total)
  {
    return std::nullopt;
  }
  std::vector<uint8_t> mask(static_cast<size_t>(total), 0);
  int64_t pos = 0;
  bool object = false;
  for (const int64_t run : counts)
  {
    for (int64_t i = pos; object && i < pos + run; ++i)
    {
      mask[static_cast<size_t>((i % height) * width + i / height)] = 1;
    }
    pos += run;
    object = !object;
  }
  return mask;
}

MaskPolygons TraceMask(const std::vector<uint8_t>& mask, int width, int height)
{
  MaskPolygons result;
  if (width <= 0 || height <= 0 ||
      mask.size() != static_cast<size_t>(width) * static_cast<size_t>(height))
  {
    return result;
  }
  const auto filled = [&](int x, int y)
  {
    return x >= 0 && x < width && y >= 0 && y < height &&
           mask[static_cast<size_t>(y) * width + x] != 0;
  };
  // Unvisited boundary edges leaving each pixel corner, one bit per direction, with the
  // object on the right-hand side: outlines run clockwise, holes counter-clockwise.
  const size_t stride = static_cast<size_t>(width) + 1;
  std::vector<uint8_t> edges(stride * (static_cast<size_t>(height) + 1), 0);
  for (int y = 0; y < height; ++y)
  {
    for (int x = 0; x < width; ++x)
    {
      if (!filled(x, y))
        continue;
      const size_t corner = static_cast<size_t>(y) * stride + x;
      if (!filled(x, y - 1))
        edges[corner] |= Bit(kRight);
      if (!filled(x + 1, y))
        edges[corner + 1] |= Bit(kDown);
      if (!filled(x, y + 1))
        edges[corner + stride + 1] |= Bit(kLeft);
      if (!filled(x - 1, y))
        edges[corner + stride] |= Bit(kUp);
    }
  }

  for (int y0 = 0; y0 <= height; ++y0)
  {
    for (int x0 = 0; x0 <= width; ++x0)
    {
      const size_t start = static_cast<size_t>(y0) * stride + x0;
      while (edges[start] != 0)
      {
        int first = kRight;
        while ((edges[start] & Bit(first)) == 0)
          ++first;
        std::vector<Point2D> points;
        double signed_area = 0.0;  // twice the area, positive for clockwise
        int x = x0;
        int y = y0;
        int direction = first;
        int previous = -1;
        do
        {
          if (direction != previous)
            points.push_back({x, y});
          const int nx = x + kDx[static_cast<size_t>(direction)];
          const int ny = y + kDy[static_cast<size_t>(direction)];
          signed_area += static_cast<double>(x) * ny - static_cast<double>(nx) * y;
          x = nx;
          y = ny;
          previous = direction;
          // Right turn first: at a corner shared by two diagonal pixels the outline stays with
          // its own pixel, so regions are 4-connected and no outline touches itself there.
          uint8_t& here = edges[static_cast<size_t>(y) * stride + x];
          for (const int turn : {1, 0, 3})
          {
            direction = (previous + turn) % 4;
            if ((here & Bit(direction)) != 0)
              break;
          }
          // Visited edges are cleared; the first one is cleared when the outline closes
          here = static_cast<uint8_t>(here & ~Bit(direction));
        } while (x != x0 || y != y0 || direction != first);
        if (signed_area > 0.0)
          result.outer.push_back(std::move(points));
        else
          result.holes.push_back(std::move(points));
      }
    }
  }
  return result;
}

}  // namespace segcore
