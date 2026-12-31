#include "datasetimporter.h"

#include <edgefit/livewire.h>
#include <segcore/geometry.h>
#include <segcore/mask_polygons.h>
#include <segcore/rings.h>
#include <segcore/segment.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <optional>

#include "labelstore.h"

namespace
{

using segcore::Point2D;

// Largest deviation of a simplified mask outline, in pixels: just enough to turn the staircase
// of a diagonal edge (0.71 px) into a line.
constexpr float kMaskTolerance = 0.75f;
// Larger masks are refused instead of allocated (a broken or hostile file).
constexpr qint64 kMaxMaskPixels = qint64{1} << 28;

constexpr char kCrowd[] = "crowd region (iscrowd)";
constexpr char kNoSegmentation[] = "no segmentation (box only)";
constexpr char kInvalidPolygon[] = "invalid polygon (fewer than 3 points, no area or bad numbers)";
constexpr char kInvalidMask[] = "invalid RLE mask";
constexpr char kNoImageSize[] = "unknown image size";
constexpr char kUnknownImage[] = "annotation of an unknown image";
constexpr char kUnknownClass[] = "unknown class";
constexpr char kClassNotImported[] = "class not imported";
constexpr char kBoxLine[] = "box line (class cx cy w h), not a polygon";

// Scales pixel coordinates to [0, 1] and clamps them to the image; false when the polygon is
// degenerate or has a non-finite coordinate.
bool Normalize(std::vector<Point2D>* points, double width, double height)
{
  for (Point2D& p : *points)
  {
    if (!segcore::IsFinite(p))
      return false;
    p.x = std::clamp(p.x / width, 0.0, 1.0);
    p.y = std::clamp(p.y / height, 0.0, 1.0);
  }
  return points->size() >= static_cast<size_t>(segcore::kMinPolygonPoints) &&
         segcore::PolygonDoubleArea(*points) > 0.0;
}

// `[x1, y1, x2, y2, ...]`; empty when it is not a list of numbers with an even length.
std::vector<Point2D> FlatPoints(const QJsonArray& values)
{
  std::vector<Point2D> points;
  if (values.size() % 2 != 0)
    return points;
  for (qsizetype i = 0; i + 1 < values.size(); i += 2)
  {
    if (!values[i].isDouble() || !values[i + 1].isDouble())
      return {};
    points.push_back({values[i].toDouble(), values[i + 1].toDouble()});
  }
  return points;
}

// Douglas-Peucker on a closed outline, split at the vertex farthest from the first one. The
// outline itself when the result would be degenerate (objects of a few pixels).
std::vector<Point2D> SimplifyOutline(const std::vector<Point2D>& outline)
{
  size_t far = 0;
  double best = -1.0;
  for (size_t i = 0; i < outline.size(); ++i)
  {
    const double distance = std::hypot(outline[i].x - outline[0].x, outline[i].y - outline[0].y);
    if (distance > best)
    {
      best = distance;
      far = i;
    }
  }
  const auto split = outline.begin() + static_cast<std::ptrdiff_t>(far);
  std::vector<Point2D> simplified =
      edgefit::SimplifyDouglasPeucker({outline.begin(), split + 1}, kMaskTolerance);
  std::vector<Point2D> second(split, outline.end());
  second.push_back(outline.front());
  second = edgefit::SimplifyDouglasPeucker(second, kMaskTolerance);
  if (second.size() > 2)
    simplified.insert(simplified.end(), second.begin() + 1, second.end() - 1);
  // Thin objects lose their width: keep at least half of the area
  if (simplified.size() < static_cast<size_t>(segcore::kMinPolygonPoints) ||
      segcore::PolygonDoubleArea(simplified) < 0.5 * segcore::PolygonDoubleArea(outline))
    return outline;
  return simplified;
}

// Joining takes time that grows with the square of the number of vertices; a mask full of specks
// can have a million.
constexpr size_t kMaxJoinedVertices = 5000;

size_t VertexCount(const std::vector<std::vector<Point2D>>& rings)
{
  size_t count = 0;
  for (const std::vector<Point2D>& ring : rings)
    count += ring.size();
  return count;
}

bool AnyCross(const std::vector<std::vector<Point2D>>& rings)
{
  for (size_t i = 0; i < rings.size(); ++i)
  {
    for (size_t j = i + 1; j < rings.size(); ++j)
    {
      if (segcore::OutlinesCross(rings[i], rings[j]))
        return true;
    }
  }
  return false;
}

// The polygons of one annotation as one object. They stay separate when they overlap: COCO means
// their union, while in one outline an inner polygon would become a hole.
std::vector<std::vector<Point2D>> JoinedParts(std::vector<std::vector<Point2D>> polygons)
{
  const bool usable =
      std::all_of(polygons.begin(), polygons.end(), [](const std::vector<Point2D>& points)
                  { return points.size() >= static_cast<size_t>(segcore::kMinPolygonPoints); });
  if (polygons.size() < 2 || !usable || VertexCount(polygons) > kMaxJoinedVertices ||
      AnyCross(polygons))
    return polygons;
  std::vector<std::vector<Point2D>> rings;
  for (size_t i = 0; i < polygons.size(); ++i)
  {
    for (size_t j = 0; j < polygons.size(); ++j)
    {
      if (i != j && segcore::PointInPolygon(polygons[i], polygons[j].front()))
        return polygons;
    }
    for (std::vector<Point2D>& ring : segcore::SplitRings(polygons[i]))
      rings.push_back(std::move(ring));
  }
  return {segcore::JoinRings(std::move(rings))};
}

// Polygons in pixels of a COCO RLE `segmentation` object; std::nullopt when it is invalid. The
// mask size replaces *width and *height. One polygon with all parts and holes; in a mask with too
// many of them each part is a polygon and the holes are filled and counted.
std::optional<std::vector<std::vector<Point2D>>> RlePolygons(const QJsonObject& rle, double* width,
                                                             double* height, int* holes)
{
  const QJsonArray size = rle.value("size").toArray();
  const int h = size.at(0).toInt();
  const int w = size.at(1).toInt();
  if (size.size() != 2 || w <= 0 || h <= 0 || qint64{w} * h > kMaxMaskPixels)
    return std::nullopt;
  std::optional<std::vector<int64_t>> counts;
  if (rle.value("counts").isString())
  {
    counts = segcore::DecodeCocoRleString(rle.value("counts").toString().toStdString());
  }
  else if (rle.value("counts").isArray())
  {
    counts.emplace();
    for (const QJsonValue& run : rle.value("counts").toArray())
      counts->push_back(run.toInteger(-1));
  }
  const auto mask =
      counts ? segcore::CocoRleToMask(*counts, w, h) : std::optional<std::vector<uint8_t>>();
  if (!mask)
    return std::nullopt;
  *width = w;
  *height = h;
  segcore::MaskPolygons traced = segcore::TraceMask(*mask, w, h);
  std::vector<std::vector<Point2D>> rings;
  for (const auto* outlines : {&traced.outer, &traced.holes})
  {
    for (const std::vector<Point2D>& outline : *outlines)
      rings.push_back(SimplifyOutline(outline));
  }
  if (rings.size() < 2)
    return rings;
  if (VertexCount(rings) > kMaxJoinedVertices)
  {
    *holes += static_cast<int>(traced.holes.size());
    rings.resize(traced.outer.size());
    return rings;
  }
  if (AnyCross(rings))  // simplified over a thin wall
  {
    rings = std::move(traced.outer);
    rings.insert(rings.end(), traced.holes.begin(), traced.holes.end());
    if (VertexCount(rings) > kMaxJoinedVertices)
    {
      *holes += static_cast<int>(traced.holes.size());
      rings.resize(rings.size() - traced.holes.size());
      return rings;
    }
  }
  return std::vector<std::vector<Point2D>>{segcore::JoinRings(std::move(rings))};
}

QString CleanYamlScalar(QString text)
{
  text = text.trimmed();
  if (text.size() >= 2 && (text.front() == '"' || text.front() == '\''))
  {
    const qsizetype end = text.indexOf(text.front(), 1);
    if (end > 0)
      return text.mid(1, end - 1);
  }
  const qsizetype comment = text.indexOf(" #");
  return (comment >= 0 ? text.left(comment) : text).trimmed();
}

// Splits at commas outside quotes.
QStringList SplitYamlFlow(const QString& text)
{
  QStringList parts;
  QString part;
  QChar quote;
  for (const QChar c : text)
  {
    if (!quote.isNull())
    {
      if (c == quote)
        quote = QChar();
    }
    else if (c == '"' || c == '\'')
    {
      quote = c;
    }
    else if (c == ',')
    {
      parts.append(part);
      part.clear();
      continue;
    }
    part.append(c);
  }
  if (!part.trimmed().isEmpty())
    parts.append(part);
  return parts;
}

// `<id>: <name>`
void AddYamlMapping(const QString& entry, QMap<int, QString>* names)
{
  const qsizetype colon = entry.indexOf(':');
  bool ok = false;
  const int id = CleanYamlScalar(entry.left(colon)).toInt(&ok);
  if (colon > 0 && ok)
    names->insert(id, CleanYamlScalar(entry.mid(colon + 1)));
}

QMap<int, QString> ParseYamlNames(const QStringList& lines)
{
  QMap<int, QString> names;
  static const QRegularExpression kKey("^names\\s*:(.*)$");
  qsizetype i = 0;
  QString rest;
  for (; i < lines.size(); ++i)
  {
    const QRegularExpressionMatch match = kKey.match(lines[i]);
    if (match.hasMatch())
    {
      rest = match.captured(1).trimmed();
      break;
    }
  }
  if (i == lines.size())
    return names;
  if (rest.startsWith('[') || rest.startsWith('{'))
  {
    // Flow style, possibly over several lines
    const QChar close = rest.startsWith('[') ? QChar(']') : QChar('}');
    while (!rest.contains(close) && ++i < lines.size())
      rest += ' ' + lines[i].trimmed();
    const QStringList parts = SplitYamlFlow(rest.mid(1, rest.lastIndexOf(close) - 1));
    for (const QString& part : parts)
    {
      if (close == ']')
        names.insert(static_cast<int>(names.size()), CleanYamlScalar(part));
      else
        AddYamlMapping(part, &names);
    }
    return names;
  }
  for (++i; i < lines.size(); ++i)
  {
    const QString line = lines[i].trimmed();
    if (line.isEmpty() || line.startsWith('#'))
      continue;
    if (line.startsWith("- "))
      names.insert(static_cast<int>(names.size()), CleanYamlScalar(line.mid(2)));
    else if (lines[i].front().isSpace())
      AddYamlMapping(line, &names);
    else
      break;  // next top-level key
  }
  return names;
}

// File name without directories; datasets made on Windows use backslashes.
QString BaseFileName(const QString& path)
{
  return QString(path).replace('\\', '/').section('/', -1);
}

// Project image of a dataset image name, see ImportLabels().
class ImageMatcher
{
 public:
  explicit ImageMatcher(const QStringList& images)
  {
    for (const QString& image : images)
    {
      const QString file = QFileInfo(image).fileName();
      Add(&exact_, file, image);
      Add(&folded_, file.toCaseFolded(), image);
      const QString stem = LabelStore::LabelStemKey(image, Qt::CaseSensitive);
      Add(&stems_, stem, image);
      Add(&folded_stems_, stem.toCaseFolded(), image);
    }
  }

  // Empty when there is no unambiguous match.
  QString Find(const QString& name) const
  {
    const QString file = BaseFileName(name);
    for (const auto& [table, key] :
         {std::pair{&exact_, file}, std::pair{&folded_, file.toCaseFolded()}})
    {
      if (const QString image = table->value(key); !image.isEmpty())
        return image;
    }
    // A name without an image extension ("a.b" of a.b.txt) is itself a base name
    static const QList<QByteArray> kFormats = QImageReader::supportedImageFormats();
    const bool has_extension = kFormats.contains(QFileInfo(file).suffix().toLower().toLatin1());
    const QString stem = has_extension ? LabelStore::LabelStemKey(file, Qt::CaseSensitive) : file;
    const QString image = stems_.value(stem);
    return image.isEmpty() ? folded_stems_.value(stem.toCaseFolded()) : image;
  }

 private:
  // An ambiguous key maps to an empty string.
  static void Add(QHash<QString, QString>* table, const QString& key, const QString& image)
  {
    const auto it = table->find(key);
    if (it == table->end())
      table->insert(key, image);
    else
      it->clear();
  }

  QHash<QString, QString> exact_;
  QHash<QString, QString> folded_;
  QHash<QString, QString> stems_;
  QHash<QString, QString> folded_stems_;
};

void AddList(QString* text, const QString& title, const QStringList& items)
{
  if (!items.isEmpty())
    *text += QString("%1 (%2):\n  %3\n\n").arg(title).arg(items.size()).arg(items.join("\n  "));
}

}  // namespace

int ImportedDataset::ObjectCount() const
{
  int count = 0;
  for (const ImportedImage& image : images)
    count += static_cast<int>(image.objects.size());
  return count;
}

ImportedDataset ReadCocoDataset(const QByteArray& json)
{
  ImportedDataset dataset;
  QJsonParseError parse_error{};
  const QJsonObject root = QJsonDocument::fromJson(json, &parse_error).object();
  if (parse_error.error != QJsonParseError::NoError)
  {
    dataset.error = "The file is not valid JSON: " + parse_error.errorString();
    return dataset;
  }
  if (!root.value("images").isArray() || !root.value("annotations").isArray())
  {
    dataset.error =
        "The file has no \"images\" and \"annotations\" lists; it is not a COCO "
        "instance file.";
    return dataset;
  }

  QHash<int, qsizetype> class_index;
  for (const QJsonValue& value : root.value("categories").toArray())
  {
    const QJsonObject category = value.toObject();
    const int id = category.value("id").toInt(-1);
    if (id < 0 || class_index.contains(id))
      continue;
    class_index.insert(id, dataset.classes.size());
    dataset.classes.append({id, category.value("name").toString(QString("class_%1").arg(id)), 0});
  }
  QHash<qint64, qsizetype> image_index;
  QVector<QSizeF> sizes;
  for (const QJsonValue& value : root.value("images").toArray())
  {
    const QJsonObject image = value.toObject();
    const qint64 id = image.value("id").toInteger(-1);
    if (image_index.contains(id))
    {
      dataset.warnings << QString("Image id %1 is used twice; the second image was left out: %2")
                              .arg(id)
                              .arg(image.value("file_name").toString());
      continue;
    }
    image_index.insert(id, dataset.images.size());
    dataset.images.append({image.value("file_name").toString(), {}, 0});
    sizes.append({image.value("width").toDouble(), image.value("height").toDouble()});
  }

  int holes = 0;
  for (const QJsonValue& value : root.value("annotations").toArray())
  {
    const QJsonObject annotation = value.toObject();
    const qsizetype image = image_index.value(annotation.value("image_id").toInteger(-1), -1);
    if (image < 0)
    {
      ++dataset.skipped_objects[kUnknownImage];
      continue;
    }
    ++dataset.images[image].annotation_count;
    const qsizetype cls = class_index.value(annotation.value("category_id").toInt(-1), -1);
    if (cls < 0)
    {
      ++dataset.skipped_objects[kUnknownClass];
      continue;
    }
    if (annotation.value("iscrowd").toInt() != 0)
    {
      ++dataset.skipped_objects[kCrowd];
      continue;
    }

    const QJsonValue segmentation = annotation.value("segmentation");
    double width = sizes[image].width();
    double height = sizes[image].height();
    std::vector<std::vector<Point2D>> polygons;
    if (segmentation.isObject())
    {
      auto traced = RlePolygons(segmentation.toObject(), &width, &height, &holes);
      if (!traced)
      {
        ++dataset.skipped_objects[kInvalidMask];
        continue;
      }
      polygons = std::move(*traced);
    }
    else
    {
      for (const QJsonValue& ring : segmentation.toArray())
        polygons.push_back(FlatPoints(ring.toArray()));
      polygons = JoinedParts(std::move(polygons));
    }
    if (polygons.empty())
    {
      ++dataset.skipped_objects[kNoSegmentation];
      continue;
    }
    if (!(width > 0.0) || !(height > 0.0))
    {
      ++dataset.skipped_objects[kNoImageSize];
      continue;
    }
    for (std::vector<Point2D>& points : polygons)
    {
      if (!Normalize(&points, width, height))
      {
        ++dataset.skipped_objects[kInvalidPolygon];
        continue;
      }
      dataset.images[image].objects.append({dataset.classes[cls].id, std::move(points)});
      ++dataset.classes[cls].object_count;
    }
  }
  if (holes > 0)
    dataset.warnings << QString("%1 hole(s) in RLE masks were filled.").arg(holes);
  return dataset;
}

QMap<int, QString> ParseYoloClassNames(const QString& text, bool yaml)
{
  static const QRegularExpression kLineBreak("\r\n|\n|\r");
  const QStringList lines = text.split(kLineBreak);
  if (yaml)
    return ParseYamlNames(lines);
  QMap<int, QString> names;
  // The line number is the class id, so an empty line in between keeps its number
  for (qsizetype i = 0; i < lines.size(); ++i)
  {
    if (!lines[i].trimmed().isEmpty())
      names.insert(static_cast<int>(i), lines[i].trimmed());
  }
  return names;
}

ImportedDataset ReadYoloDataset(const QString& labels_directory, const QString& class_file)
{
  ImportedDataset dataset;
  QMap<int, QString> names;
  if (!class_file.isEmpty())
  {
    QFile file(class_file);
    if (!file.open(QIODevice::ReadOnly))
    {
      dataset.error = QString("Cannot read %1: %2").arg(class_file, file.errorString());
      return dataset;
    }
    const QString suffix = QFileInfo(class_file).suffix().toLower();
    names =
        ParseYoloClassNames(QString::fromUtf8(file.readAll()), suffix == "yaml" || suffix == "yml");
    if (names.isEmpty())
    {
      dataset.error = QString("%1 has no class names.").arg(class_file);
      return dataset;
    }
  }

  QStringList files;
  QDirIterator it(labels_directory, {"*.txt"}, QDir::Files, QDirIterator::Subdirectories);
  while (it.hasNext())
    files << it.next();
  files.sort();
  files.removeAll(QFileInfo(class_file).absoluteFilePath());

  QMap<int, int> counts;
  for (const QString& path : files)
  {
    QFile file(path);
    const QString relative = QDir(labels_directory).relativeFilePath(path);
    if (!file.open(QIODevice::ReadOnly))
    {
      dataset.warnings << QString("Cannot read %1: %2").arg(relative, file.errorString());
      continue;
    }
    ImportedImage image;
    image.name = relative.chopped(4);
    QMap<QString, int> skipped;
    bool labels = true;
    for (const QByteArray& raw : file.readAll().split('\n'))
    {
      const QList<QByteArray> tokens = raw.simplified().split(' ');
      if (tokens.first().isEmpty())
        continue;
      ++image.annotation_count;
      bool ok = false;
      const int id = tokens.first().toInt(&ok);
      if (!ok || id < 0)
      {
        labels = false;  // e.g. train.txt or README.txt
        break;
      }
      if (tokens.size() == 5)
      {
        ++skipped[kBoxLine];
        continue;
      }
      std::vector<Point2D> points;
      ok = tokens.size() % 2 == 1;
      for (qsizetype i = 1; ok && i + 1 < tokens.size(); i += 2)
      {
        bool ok_y = false;
        const double x = tokens[i].toDouble(&ok);
        const double y = tokens[i + 1].toDouble(&ok_y);
        ok = ok && ok_y;
        points.push_back({x, y});
      }
      if (!ok || !Normalize(&points, 1.0, 1.0))
      {
        ++skipped[kInvalidPolygon];
        continue;
      }
      ++counts[id];
      image.objects.append({id, std::move(points)});
    }
    if (!labels)
    {
      dataset.warnings << QString("%1 is not a label file; left out.").arg(relative);
      continue;
    }
    for (auto reason = skipped.cbegin(); reason != skipped.cend(); ++reason)
      dataset.skipped_objects[reason.key()] += reason.value();
    dataset.images.append(image);
  }
  if (dataset.images.isEmpty())
  {
    dataset.error = QString("No label files (*.txt) found in %1.").arg(labels_directory);
    return dataset;
  }
  for (auto count = counts.cbegin(); count != counts.cend(); ++count)
  {
    const QString name = names.value(count.key());
    if (name.isEmpty() && !names.isEmpty())
      dataset.warnings << QString("Class %1 has no name in the class file.").arg(count.key());
    dataset.classes.append(
        {count.key(), name.isEmpty() ? QString("class_%1").arg(count.key()) : name, count.value()});
  }
  return dataset;
}

ImportedDataset ReadLabelMeDataset(const QStringList& json_files)
{
  ImportedDataset dataset;
  QHash<QString, qsizetype> class_index;
  for (const QString& path : json_files)
  {
    const QString file_name = QFileInfo(path).fileName();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
      dataset.warnings << QString("Cannot read %1: %2").arg(file_name, file.errorString());
      continue;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (!root.value("shapes").isArray())
    {
      dataset.warnings << QString("%1 is not a LabelMe file; left out.").arg(file_name);
      continue;
    }
    ImportedImage image;
    image.name = root.value("imagePath").toString();
    if (image.name.isEmpty())
      image.name = QFileInfo(path).completeBaseName();
    double width = root.value("imageWidth").toDouble();
    double height = root.value("imageHeight").toDouble();
    if (!(width > 0.0) || !(height > 0.0))
    {
      // Older files have no size: read the image they refer to
      const QSize size =
          QImageReader(QFileInfo(path).dir().filePath(QString(image.name).replace('\\', '/')))
              .size();
      width = size.width();
      height = size.height();
    }
    for (const QJsonValue& value : root.value("shapes").toArray())
    {
      const QJsonObject shape = value.toObject();
      ++image.annotation_count;
      const QString type = shape.value("shape_type").toString("polygon");
      std::vector<Point2D> points;
      for (const QJsonValue& point : shape.value("points").toArray())
      {
        const std::vector<Point2D> pair = FlatPoints(point.toArray());
        if (pair.size() == 1)
          points.push_back(pair.front());
      }
      if (type == "rectangle" && points.size() == 2)
      {
        const Point2D a = points[0];
        const Point2D b = points[1];
        points = {a, {b.x, a.y}, b, {a.x, b.y}};
      }
      else if (type != "polygon")
      {
        ++dataset.skipped_objects[QString("LabelMe shape \"%1\"").arg(type)];
        continue;
      }
      if (!(width > 0.0) || !(height > 0.0))
      {
        ++dataset.skipped_objects[kNoImageSize];
        continue;
      }
      if (!Normalize(&points, width, height))
      {
        ++dataset.skipped_objects[kInvalidPolygon];
        continue;
      }
      const QString label = shape.value("label").toString();
      if (!class_index.contains(label))
      {
        class_index.insert(label, dataset.classes.size());
        dataset.classes.append({static_cast<int>(dataset.classes.size()), label, 0});
      }
      ImportedClass& cls = dataset.classes[class_index.value(label)];
      ++cls.object_count;
      image.objects.append({cls.id, std::move(points)});
    }
    dataset.images.append(image);
  }
  if (dataset.images.isEmpty())
    dataset.error =
        dataset.warnings.isEmpty() ? QString("No files were chosen.") : dataset.warnings.join("\n");
  return dataset;
}

LabelImportResult ImportLabels(const ImportedDataset& dataset, const LabelImportRequest& request)
{
  LabelImportResult result;
  result.skipped_objects = dataset.skipped_objects;
  result.warnings = dataset.warnings;
  const LabelStore labels(request.project_directory);
  const ImageMatcher matcher(request.images);
  QHash<QString, QString> used;  // project image -> dataset image
  for (const ImportedImage& source : dataset.images)
  {
    const QString image = matcher.Find(source.name);
    if (image.isEmpty())
    {
      result.unmatched << source.name;
      continue;
    }
    if (used.contains(image))
    {
      result.failed << QString("%1: its labels were already taken from %2")
                           .arg(source.name, used.value(image));
      continue;
    }
    used.insert(image, source.name);
    if (request.blocked_images.contains(image))
    {
      result.failed << image + ": shares its label file with another image";
      continue;
    }
    const bool labeled = labels.HasLabel(image);
    if (labeled && !request.replace_existing)
    {
      result.already_labeled << image;
      continue;
    }

    std::vector<segcore::Segment> segments;
    int unmapped = 0;
    for (const ImportedObject& object : source.objects)
    {
      const auto target = request.class_map.constFind(object.source_class);
      if (target == request.class_map.cend())
      {
        ++unmapped;
        continue;
      }
      segcore::Segment segment;
      segment.class_id = target.value();
      segment.points = object.points;
      segments.push_back(std::move(segment));
    }
    if (unmapped > 0)
      result.skipped_objects[kClassNotImported] += unmapped;
    if (segments.empty() && source.annotation_count > 0)
    {
      result.nothing_to_import << image;
      continue;
    }
    QString error;
    if (labeled)
    {
      if (labels.BackupLabelFile(image, &error).isEmpty())
      {
        result.failed << QString("%1: no backup, labels kept: %2").arg(image, error);
        continue;
      }
      ++result.backups;
    }
    // The points are normalized already: an image of 1 x 1
    if (!labels.WriteLabels(image, segments, 1, 1, LabelStore::SaveKind::kExplicit, &error))
    {
      result.failed << QString("%1: %2").arg(image, error);
      continue;
    }
    ++result.imported_images;
    result.empty_images += segments.empty() ? 1 : 0;
    result.imported_objects += static_cast<int>(segments.size());
  }
  return result;
}

int CountLabeledMatches(const ImportedDataset& dataset, const LabelImportRequest& request)
{
  const LabelStore labels(request.project_directory);
  const ImageMatcher matcher(request.images);
  QSet<QString> labeled;
  for (const ImportedImage& source : dataset.images)
  {
    const QString image = matcher.Find(source.name);
    if (!image.isEmpty() && labels.HasLabel(image))
      labeled.insert(image);
  }
  return static_cast<int>(labeled.size());
}

QString FormatImportSummary(const LabelImportResult& result)
{
  int skipped = 0;
  for (const int count : result.skipped_objects)
    skipped += count;
  QString text = QString("Imported %1 polygons into %2 images.")
                     .arg(result.imported_objects)
                     .arg(result.imported_images);
  const auto add = [&text](qsizetype count, const char* what)
  {
    if (count > 0)
      text += QString("\n%1 %2").arg(count).arg(what);
  };
  add(result.empty_images, "images imported as reviewed, without objects");
  add(result.backups, "existing label files replaced (copies: labels/*.txt.bak)");
  add(result.already_labeled.size(), "images already labeled, left unchanged");
  add(result.unmatched.size(), "dataset images not found in the project");
  add(result.nothing_to_import.size(), "images with no object that could be imported");
  add(result.failed.size(), "images failed");
  add(skipped, "annotations left out");
  return text;
}

QString FormatImportDetails(const LabelImportResult& result)
{
  QString text;
  QStringList reasons;
  for (auto it = result.skipped_objects.cbegin(); it != result.skipped_objects.cend(); ++it)
    reasons << QString("%1 x %2").arg(it.value()).arg(it.key());
  AddList(&text, "Annotations left out, by reason", reasons);
  AddList(&text, "Failed", result.failed);
  AddList(&text, "Not found in the project", result.unmatched);
  AddList(&text, "Already labeled, left unchanged", result.already_labeled);
  AddList(&text, "No object that could be imported", result.nothing_to_import);
  AddList(&text, "Notes", result.warnings);
  return text.trimmed();
}
