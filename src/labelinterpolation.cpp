#include "labelinterpolation.h"

#include <segcore/interpolate.h>
#include <segcore/normalized_format_serializer.h>

#include <algorithm>
#include <utility>
#include <vector>

#include "atomicfile.h"

namespace labelinterpolation
{

namespace
{

// The same object in two consecutive key frames.
struct MovingObject
{
  int class_id = 0;
  segcore::OutlineMorph morph;
};

void FillGap(const Request& request, int from, int to, bool write, Result* result)
{
  // Any size gives the same normalized polygons; the real one keeps distances true.
  const QString from_image = request.images[from];
  const QSize size = request.image_size(request.labels.ImagePath(from_image));
  if (size.isEmpty())
  {
    result->errors.append("The size of " + from_image + " cannot be read.");
    return;
  }
  const auto read = [&](const QString& image)
  {
    return request.labels.ReadLabels(image, size.width(), size.height())
        .value_or(std::vector<segcore::Segment>());
  };
  const std::vector<segcore::Segment> before = read(from_image);
  const std::vector<segcore::Segment> after = read(request.images[to]);

  std::vector<MovingObject> objects;
  for (const auto& [a, b] : segcore::MatchSegments(before, after))
  {
    const segcore::Segment& segment = before[static_cast<size_t>(a)];
    if (auto morph =
            segcore::OutlineMorph::Create(segment.points, after[static_cast<size_t>(b)].points))
    {
      objects.push_back({segment.class_id, std::move(*morph)});
    }
  }
  result->unmatched += static_cast<int>(before.size() + after.size() - 2 * objects.size());

  for (int i = from + 1; i < to; ++i)
  {
    const QString image = request.images[i];
    if (request.blocked_images.contains(image))
    {
      continue;
    }
    if (!request.replace_pending && request.labels.HasMeta(image))
    {
      ++result->kept_pending;
      continue;
    }
    std::vector<segcore::Segment> segments;
    for (const MovingObject& object : objects)
    {
      if (auto outline = object.morph.At(static_cast<double>(i - from) / (to - from)))
      {
        segcore::Segment segment;
        segment.class_id = object.class_id;
        segment.points = std::move(*outline);
        segments.push_back(std::move(segment));
      }
    }
    if (segments.empty())
    {
      ++result->without_object;
      continue;
    }
    if (write)
    {
      const QByteArray text = QByteArray::fromStdString(
          segcore::SegmentsToNormalizedFormat(segments, size.width(), size.height()));
      QString error;
      if (!atomicfile::WriteFile(request.labels.MetaPath(image), text, atomicfile::Mode::kText,
                                 &error))
      {
        result->errors.append(error);
        continue;
      }
    }
    ++result->written;
    result->polygons += static_cast<int>(segments.size());
  }
}

Result Process(const Request& request, bool write)
{
  Result result;
  int previous = -1;
  const int last = std::min(request.last, static_cast<int>(request.images.size()) - 1);
  for (int i = std::max(0, request.first); i <= last; ++i)
  {
    const QString& image = request.images[i];
    if (request.blocked_images.contains(image) || !request.labels.HasLabel(image))
    {
      continue;
    }
    ++result.key_frames;
    if (previous >= 0 && i - previous > 1)
    {
      FillGap(request, previous, i, write, &result);
    }
    previous = i;
  }
  return result;
}

}  // namespace

Result Preview(const Request& request)
{
  return Process(request, false);
}

Result Run(const Request& request)
{
  return Process(request, true);
}

Range SuggestRange(const LabelStore& labels, const QStringList& images, int current)
{
  const int count = static_cast<int>(images.size());
  const auto find = [&](int start, int step)
  {
    int i = start;
    while (i >= 0 && i < count && !labels.HasLabel(images[i]))
    {
      i += step;
    }
    return i >= 0 && i < count ? i : -1;
  };
  const Range all{0, std::max(0, count - 1)};
  if (current < 0 || current >= count)
  {
    return all;
  }
  const int before = find(current - 1, -1);
  const int after = find(current + 1, 1);
  if (!labels.HasLabel(images[current]))
  {
    return before >= 0 && after >= 0 ? Range{before, after} : all;
  }
  if (before >= 0 && current - before > 1)
  {
    return {before, current};
  }
  if (after >= 0 && after - current > 1)
  {
    return {current, after};
  }
  return all;
}

}  // namespace labelinterpolation
