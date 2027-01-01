#include "datasetexporter.h"

#include <segcore/coco_serializer.h>
#include <segcore/geometry.h>
#include <segcore/rasterize.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "atomicfile.h"
#include "labelstore.h"

namespace
{

// Largest value of an 8-bit mask pixel; 0 is the background.
constexpr int kMaxMaskClasses = 255;

// Writes the whole file or nothing, in a directory that is created on demand.
bool WriteFileAtomically(const QString& path, const std::function<bool(QIODevice&)>& writer,
                         QString* error)
{
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
  {
    *error = QString("Cannot create directory for %1").arg(path);
    return false;
  }
  return atomicfile::WriteFile(path, writer, atomicfile::Mode::kBinary, error);
}

bool WriteFileAtomically(const QString& path, const QByteArray& bytes, QString* error)
{
  return WriteFileAtomically(
      path, [&bytes](QIODevice& device) { return device.write(bytes) == bytes.size(); }, error);
}

QString MaskClassesPath(const QString& output_directory)
{
  return QDir(output_directory).filePath("mask_classes.json");
}

QStringList MaskFiles(const QString& output_directory)
{
  const QDir masks(output_directory + "/masks");
  QStringList files;
  for (const QString& name : masks.entryList({"*.png"}, QDir::Files, QDir::Name))
  {
    files.append(masks.filePath(name));
  }
  return files;
}

QString CanonicalOrClean(const QString& path)
{
  const QString canonical = QFileInfo(path).canonicalFilePath();
  return canonical.isEmpty() ? QDir::cleanPath(QFileInfo(path).absoluteFilePath()) : canonical;
}

// Non-empty when `folder`, which the export writes or cleans up, is a symbolic link or one of the
// `reserved` directories.
QString ValidateOutputFolder(const QString& folder, const QStringList& reserved)
{
  if (QFileInfo(folder).isSymLink())
    return QString("%1 is a symbolic link; choose an output directory without one").arg(folder);
  for (const QString& directory : reserved)
  {
    if (CanonicalOrClean(folder) == CanonicalOrClean(directory))
      return QString("%1 is the project directory %2").arg(folder, directory);
  }
  return {};
}

// Non-empty when the output could overwrite or delete the project's files.
QString ValidateOutputDirectory(const QString& project, const QString& output,
                                DatasetExportFormat format)
{
  if (CanonicalOrClean(output) == CanonicalOrClean(project))
  {
    return "The output directory must not be the project directory: its labels/ folder holds "
           "the project's own annotations";
  }
  QString error = ValidateOutputFolder(output + "/labels", {project + "/labels"});
  // Other exports leave masks/ alone unless it is from an export
  if (error.isEmpty() &&
      (format == DatasetExportFormat::kMaskPng || QFile::exists(MaskClassesPath(output))))
  {
    error = ValidateOutputFolder(output + "/masks",
                                 {project, project + "/labels", project + "/images"});
  }
  if (!error.isEmpty())
    return error;
  // Another PolySeg project keeps its annotations in labels/*.txt, which the
  // previous-export cleanup would otherwise delete.
  if (!QDir(output).entryList({"*.polyseg"}, QDir::Files).isEmpty())
  {
    return QString("%1 is a PolySeg project directory; choose an empty or export-only directory")
        .arg(output);
  }
  return {};
}

// Zero area up to the resolution of a label file: vertices are read back from
// 6-decimal normalized values, so a polygon drawn collinear is off by up to
// 0.5e-6 * image size. A polygon thinner than 1e-6 * image size (mean
// thickness: area / longest box side) counts as zero area.
bool IsZeroArea(const segcore::Segment& seg, int width, int height)
{
  const double tolerance = 1e-6 * std::max(width, height);
  const segcore::BoundingBox box = segcore::PolygonBoundingBox(seg.points);
  const double extent = std::max(box.width, box.height);
  if (box.width <= tolerance || box.height <= tolerance)
    return true;
  return segcore::PolygonDoubleArea(seg.points) / (2.0 * extent) <= tolerance;
}

// True when all vertices lie on one line, up to the resolution of a label file (see IsZeroArea).
// Unlike a zero area, this does not hold for an outline that crosses itself.
bool IsCollinear(const std::vector<segcore::Point2D>& points, int width, int height)
{
  const double tolerance = 2e-6 * std::max(width, height);
  double dx = 0.0;
  double dy = 0.0;
  for (const segcore::Point2D& p : points)
  {
    if (std::hypot(p.x - points[0].x, p.y - points[0].y) > std::hypot(dx, dy))
    {
      dx = p.x - points[0].x;
      dy = p.y - points[0].y;
    }
  }
  const double length = std::hypot(dx, dy);
  return length <= tolerance ||
         std::all_of(points.begin(), points.end(),
                     [&](segcore::Point2D p) {
                       return std::abs(dx * (p.y - points[0].y) - dy * (p.x - points[0].x)) <=
                              tolerance * length;
                     });
}

// Whether the polygon can be exported in `format`, see ExportDataset().
bool IsExportable(const segcore::Segment& seg, DatasetExportFormat format, int width, int height)
{
  if (seg.points.size() < static_cast<size_t>(segcore::kMinPolygonPoints))
    return false;
  switch (format)
  {
    case DatasetExportFormat::kBoundingBox:
    case DatasetExportFormat::kCocoJson:
      return !IsZeroArea(seg, width, height);
    case DatasetExportFormat::kMaskPng:
      return !IsCollinear(seg.points, width, height);
    case DatasetExportFormat::kSegmentation:
      break;
  }
  return true;
}

// Pixel-edge convention: the image spans [0, w] x [0, h].
void ClampToImage(const QSize& size, segcore::Segment* seg)
{
  for (segcore::Point2D& p : seg->points)
  {
    p.x = std::clamp(p.x, 0.0, static_cast<double>(size.width()));
    p.y = std::clamp(p.y, 0.0, static_cast<double>(size.height()));
  }
}

struct LabeledImage
{
  int id = 0;  // 1-based position in the request's image list
  QString file;
  QString split;  // empty without a split or for the .txt formats
  int width = 0;
  int height = 0;
  std::vector<segcore::Segment> segments;  // exportable polygons only; empty: reviewed as empty
};

// Reads every labeled image of the request, applying the skip rules of
// ExportDataset(). Skipped images and polygons are recorded in `result`.
std::vector<LabeledImage> CollectLabeledImages(const DatasetExportRequest& request,
                                               const LabelStore& store, DatasetExportResult* result)
{
  const bool is_coco = request.options.format == DatasetExportFormat::kCocoJson;
  const bool is_mask = request.options.format == DatasetExportFormat::kMaskPng;
  const bool use_splits = is_coco && !request.splits.isEmpty();
  const QStringList split_names = DatasetSplitNames();
  QMap<QString, QString> label_owner;  // label path -> first image using it

  std::vector<LabeledImage> labeled;
  for (int i = 0; i < request.images.size(); ++i)
  {
    const QString& image = request.images[i];
    if (!store.HasLabel(image))
      continue;
    auto skip = [&](const QString& reason) { result->skipped_images.append({image, reason}); };

    const QString label_path = store.LabelPath(image);
    if (label_owner.contains(label_path))
    {
      skip(QString("shares label file %1 with %2")
               .arg(store.RelativeLabelPath(image), label_owner.value(label_path)));
      continue;
    }
    label_owner.insert(label_path, image);

    QString split;
    if (use_splits)
    {
      split = request.splits.value(image);
      if (split.isEmpty())
      {
        skip("no split assignment");
        continue;
      }
      if (!split_names.contains(split))
      {
        skip(QString("split \"%1\" is not one of %2").arg(split, split_names.join("/")));
        continue;
      }
    }

    const QString image_path = store.ImagePath(image);
    const QSize size =
        request.image_size ? request.image_size(image_path) : QImageReader(image_path).size();
    if (!size.isValid() || size.isEmpty())
    {
      skip("image size could not be read");
      continue;
    }

    const std::string text = store.ReadLabelText(image);
    // An empty label file is a negative example; only masks can express one
    if (text.empty() && !(is_mask && QFileInfo(label_path).size() == 0))
    {
      skip("label file is empty or cannot be read");
      continue;
    }
    segcore::NormalizedParseReport report;
    std::vector<segcore::Segment> parsed =
        segcore::NormalizedFormatToSegments(text, size.width(), size.height(), &report);
    // Lines the parser could not read count as skipped polygons
    int skipped = report.SkippedLineCount();
    if (!report.IsLossless())
    {
      result->unreadable_label_lines.push_back(
          {image, QString::fromStdString(segcore::DescribeParseReport(report, 3))});
    }

    LabeledImage entry;
    for (segcore::Segment& seg : parsed)
    {
      // Masks are clipped when drawn, which keeps the direction of the edges
      if (!is_mask)
        ClampToImage(size, &seg);
      if (!IsExportable(seg, request.options.format, size.width(), size.height()))
      {
        ++skipped;
        continue;
      }
      entry.segments.push_back(std::move(seg));
    }
    result->skipped_polygons += skipped;
    if (entry.segments.empty() && (!is_mask || skipped > 0))
    {
      skip(QString("no exportable polygon (%1 skipped)").arg(skipped));
      continue;
    }

    entry.id = i + 1;
    entry.file = image;
    entry.split = split;
    entry.width = size.width();
    entry.height = size.height();
    labeled.push_back(std::move(entry));
  }
  return labeled;
}

std::vector<segcore::CocoCategory> BuildCategories(const DatasetExportRequest& request,
                                                   const std::vector<LabeledImage>& images)
{
  std::vector<segcore::CocoCategory> categories;
  QSet<int> known;
  for (const DatasetExportClass& cls : request.classes)
  {
    if (known.contains(cls.id))
      continue;
    known.insert(cls.id);
    categories.push_back({cls.id, cls.name.toStdString()});
  }
  // Class ids found in label files but not defined in the project still need a
  // category, otherwise their annotations would dangle.
  std::vector<int> unknown;
  for (const LabeledImage& img : images)
  {
    for (const segcore::Segment& seg : img.segments)
    {
      if (!known.contains(seg.class_id))
      {
        known.insert(seg.class_id);
        unknown.push_back(seg.class_id);
      }
    }
  }
  std::sort(unknown.begin(), unknown.end());
  for (int id : unknown)
  {
    categories.push_back({id, "class_" + std::to_string(id)});
  }
  return categories;
}

bool ExportText(const DatasetExportRequest& request, const std::vector<LabeledImage>& images,
                DatasetExportResult* result)
{
  const LabelStore output(request.output_directory);
  for (const LabeledImage& img : images)
  {
    const std::string text =
        request.options.format == DatasetExportFormat::kBoundingBox
            ? segcore::SegmentsToNormalizedBoxes(img.segments, img.width, img.height,
                                                 request.options.precision)
            : segcore::SegmentsToNormalizedFormat(img.segments, img.width, img.height,
                                                  request.options.precision);
    const QString path = output.LabelPath(img.file);
    if (!WriteFileAtomically(path, QByteArray::fromStdString(text), &result->error))
    {
      return false;
    }
    result->written_files.append(path);
    result->exported_images++;
    result->exported_polygons += static_cast<int>(img.segments.size());
  }
  return true;
}

bool ExportCoco(const DatasetExportRequest& request, const std::vector<LabeledImage>& images,
                DatasetExportResult* result)
{
  const std::vector<segcore::CocoCategory> categories = BuildCategories(request, images);

  // One group per split (empty name without a split), in DatasetSplitNames()
  // order, keeping the image order inside a group.
  QMap<QString, std::vector<segcore::CocoImage>> groups;
  for (const LabeledImage& img : images)
  {
    segcore::CocoImage coco;
    coco.id = img.id;
    coco.file_name = img.file.toStdString();
    coco.width = img.width;
    coco.height = img.height;
    coco.segments = img.segments;
    groups[img.split].push_back(std::move(coco));
  }
  QStringList group_names = DatasetSplitNames();
  group_names.prepend(QString());

  for (const QString& group : group_names)
  {
    if (!groups.contains(group))
      continue;
    const QString name = group.isEmpty() ? "instances.json" : "instances_" + group + ".json";
    const QString path = QDir(request.output_directory).filePath(name);
    const std::vector<segcore::CocoImage>& group_images = groups[group];
    const std::string json =
        segcore::ToCocoJson(group_images, categories, request.description.toStdString());
    if (!WriteFileAtomically(path, QByteArray::fromStdString(json), &result->error))
    {
      return false;
    }
    result->written_files.append(path);
    for (const segcore::CocoImage& img : group_images)
    {
      result->exported_images++;
      result->exported_polygons += static_cast<int>(img.segments.size());
    }
  }
  return true;
}

// Names the pixel values: value i + 1 is categories[i].
QByteArray MaskClassesJson(const std::vector<segcore::CocoCategory>& categories)
{
  QJsonArray classes;
  for (const segcore::CocoCategory& category : categories)
  {
    classes.append(QJsonObject{{"value", classes.size() + 1},
                               {"class_id", category.id},
                               {"name", QString::fromStdString(category.name)}});
  }
  return QJsonDocument(QJsonObject{{"background", 0}, {"classes", classes}}).toJson();
}

// Non-empty when the masks cannot be written.
QString MaskProblem(const DatasetExportRequest& request, const std::vector<LabeledImage>& images)
{
  const size_t classes = BuildCategories(request, images).size();
  if (classes > static_cast<size_t>(kMaxMaskClasses))
  {
    return QString("A mask can name at most %1 classes, but there are %2")
        .arg(kMaxMaskClasses)
        .arg(classes);
  }
  if (!QFile::exists(MaskClassesPath(request.output_directory)) &&
      !MaskFiles(request.output_directory).isEmpty())
  {
    return QString(
               "%1/masks holds PNG files that are not from an export; choose another output "
               "directory")
        .arg(request.output_directory);
  }
  return {};
}

// `images` have passed MaskProblem().
bool ExportMasks(const DatasetExportRequest& request, const std::vector<LabeledImage>& images,
                 DatasetExportResult* result)
{
  const std::vector<segcore::CocoCategory> categories = BuildCategories(request, images);
  QMap<int, uchar> values;
  for (size_t i = 0; i < categories.size(); ++i)
  {
    values.insert(categories[i].id, static_cast<uchar>(i + 1));
  }

  const LabelStore output(request.output_directory);
  for (const LabeledImage& img : images)
  {
    auto skip = [&](const QString& reason) { result->skipped_images.append({img.file, reason}); };
    QImage mask(img.width, img.height, QImage::Format_Grayscale8);
    if (mask.isNull())
    {
      skip(QString("not enough memory for a mask of %1x%2 pixels").arg(img.width).arg(img.height));
      continue;
    }
    mask.fill(0);
    uchar* const pixels = mask.bits();
    int drawn = 0;
    for (const segcore::Segment& seg : img.segments)
    {
      const std::vector<segcore::PixelSpan> spans =
          segcore::RasterizeOutline(seg.points, img.width, img.height);
      drawn += spans.empty() ? 0 : 1;
      for (const segcore::PixelSpan& span : spans)
      {
        std::memset(pixels + span.y * mask.bytesPerLine() + span.begin_x,
                    values.value(seg.class_id), static_cast<size_t>(span.end_x - span.begin_x));
      }
    }
    result->skipped_polygons += static_cast<int>(img.segments.size()) - drawn;
    if (drawn == 0 && !img.segments.empty())
    {
      skip("no polygon covers the centre of a pixel");  // not a negative example
      continue;
    }

    // Before the first mask: the file also marks the masks as exported ones
    if (result->written_files.isEmpty())
    {
      const QString path = MaskClassesPath(request.output_directory);
      if (!WriteFileAtomically(path, MaskClassesJson(categories), &result->error))
        return false;
      result->written_files.append(path);
    }
    const QString name = QFileInfo(output.LabelPath(img.file)).completeBaseName() + ".png";
    const QString path = QDir(request.output_directory).filePath("masks/" + name);
    if (!WriteFileAtomically(
            path, [&mask](QIODevice& device) { return mask.save(&device, "PNG"); }, &result->error))
      return false;
    result->written_files.append(path);
    result->exported_images++;
    result->exported_polygons += drawn;
  }
  if (result->exported_images == 0)
  {
    result->error = "Nothing to export: every labeled image was skipped";
    return false;
  }
  return true;
}

bool WriteDataset(const DatasetExportRequest& request, const std::vector<LabeledImage>& images,
                  DatasetExportResult* result)
{
  switch (request.options.format)
  {
    case DatasetExportFormat::kCocoJson:
      return ExportCoco(request, images, result);
    case DatasetExportFormat::kMaskPng:
      return ExportMasks(request, images, result);
    case DatasetExportFormat::kSegmentation:
    case DatasetExportFormat::kBoundingBox:
      break;
  }
  return ExportText(request, images, result);
}

}  // namespace

QStringList DatasetSplitNames()
{
  return {"train", "val", "test"};
}

QString FormatExportSkips(const QVector<DatasetExportSkip>& skips, int max_lines)
{
  QStringList lines;
  const int shown = std::min(static_cast<int>(skips.size()), std::max(0, max_lines));
  for (int i = 0; i < shown; ++i)
  {
    lines.append(skips[i].image + ": " + skips[i].reason);
  }
  if (skips.size() > shown)
    lines.append(QString("...and %1 more").arg(skips.size() - shown));
  return lines.join("\n");
}

QStringList FindPreviousExportFiles(const QString& output_directory)
{
  QStringList files;
  const QDir labels(output_directory + "/labels");
  for (const QString& name : labels.entryList({"*.txt"}, QDir::Files, QDir::Name))
  {
    files.append(labels.filePath(name));
  }
  const QDir out(output_directory);
  for (const QString& name :
       out.entryList({"instances.json", "instances_*.json"}, QDir::Files, QDir::Name))
  {
    files.append(out.filePath(name));
  }
  // The classes file last: while masks are left, it tells that they were exported
  const QString mask_classes = MaskClassesPath(output_directory);
  if (QFile::exists(mask_classes))
    files += MaskFiles(output_directory) + QStringList{mask_classes};
  return files;
}

DatasetExportResult ExportDataset(const DatasetExportRequest& request)
{
  DatasetExportResult result;
  if (request.project_directory.isEmpty() || request.output_directory.isEmpty())
  {
    result.error = "Project and output directories are required";
    return result;
  }
  result.error = ValidateOutputDirectory(request.project_directory, request.output_directory,
                                         request.options.format);
  if (!result.error.isEmpty())
    return result;

  const LabelStore store(request.project_directory);
  const std::vector<LabeledImage> images = CollectLabeledImages(request, store, &result);
  if (images.empty())
  {
    result.error = result.skipped_images.isEmpty()
                       ? "Nothing to export: no image has a label file"
                       : "Nothing to export: every labeled image was skipped";
    return result;
  }

  const QStringList previous = FindPreviousExportFiles(request.output_directory);
  if (!previous.isEmpty() && !request.replace_previous)
  {
    result.error = QString("The output directory contains %1 file(s) of a previous export")
                       .arg(previous.size());
    return result;
  }

  if (request.options.format == DatasetExportFormat::kMaskPng)
  {
    result.error = MaskProblem(request, images);
    if (!result.error.isEmpty())
      return result;
  }

  if (!QDir().mkpath(request.output_directory))
  {
    result.error = QString("Cannot create %1").arg(request.output_directory);
    return result;
  }
  // New files first (each replaced atomically), then remove only the previous files
  // this export did not rewrite: a failed write keeps the previous export usable.
  result.ok = WriteDataset(request, images, &result);
  if (!result.ok)
    return result;
  for (const QString& file : previous)
  {
    if (result.written_files.contains(QFileInfo(file).absoluteFilePath()) ||
        result.written_files.contains(file))
      continue;
    if (!QFile::remove(file))
    {
      result.ok = false;
      result.error = QString("Cannot remove previous export file %1").arg(file);
      return result;
    }
    result.removed_files.append(file);
  }
  return result;
}
