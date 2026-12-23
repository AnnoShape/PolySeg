#include "datasetexporter.h"

#include <segcore/coco_serializer.h>
#include <segcore/geometry.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <string>
#include <vector>

#include "labelstore.h"

namespace
{

// Writes the whole file or nothing (QSaveFile commits by rename). Text mode
// converts '\n' like LabelStore::WriteLabelText does.
// TODO(PS-003): switch to atomicfile::WriteFile once it is merged.
bool WriteFileAtomically(const QString& path, const QByteArray& bytes, bool text_mode,
                         QString* error)
{
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
  {
    *error = QString("Cannot create directory for %1").arg(path);
    return false;
  }
  QSaveFile file(path);
  QIODevice::OpenMode mode = QIODevice::WriteOnly;
  if (text_mode)
    mode |= QIODevice::Text;
  if (!file.open(mode) || file.write(bytes) != bytes.size() || !file.commit())
  {
    *error = QString("Cannot write %1: %2").arg(path, file.errorString());
    return false;
  }
  return true;
}

QString CanonicalOrClean(const QString& path)
{
  const QString canonical = QFileInfo(path).canonicalFilePath();
  return canonical.isEmpty() ? QDir::cleanPath(QFileInfo(path).absoluteFilePath()) : canonical;
}

// Non-empty when the output could overwrite or delete the project's labels.
QString ValidateOutputDirectory(const QString& project, const QString& output)
{
  if (CanonicalOrClean(output) == CanonicalOrClean(project))
  {
    return "The output directory must not be the project directory: its labels/ folder holds "
           "the project's own annotations";
  }
  const QString output_labels = output + "/labels";
  if (QFileInfo(output_labels).isSymLink())
  {
    return QString("%1 is a symbolic link; choose an output directory without one")
        .arg(output_labels);
  }
  if (CanonicalOrClean(output_labels) == CanonicalOrClean(project + "/labels"))
  {
    return QString("%1 is the project's labels directory").arg(output_labels);
  }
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

// Label lines with content: each one is meant to be a polygon.
int CountPolygonLines(const std::string& text)
{
  int count = 0;
  size_t start = 0;
  while (start < text.size())
  {
    size_t end = text.find('\n', start);
    if (end == std::string::npos)
      end = text.size();
    if (text.find_first_not_of(" \t\r", start) < end)
      ++count;
    start = end + 1;
  }
  return count;
}

struct LabeledImage
{
  int id = 0;  // 1-based position in the request's image list
  QString file;
  QString split;  // empty without a split or for the .txt formats
  int width = 0;
  int height = 0;
  std::vector<segcore::Segment> segments;  // exportable polygons only
};

// Reads every labeled image of the request, applying the skip rules of
// ExportDataset(). Skipped images and polygons are recorded in `result`.
std::vector<LabeledImage> CollectLabeledImages(const DatasetExportRequest& request,
                                               const LabelStore& store, DatasetExportResult* result)
{
  const bool is_coco = request.options.format == DatasetExportFormat::kCocoJson;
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

    const QSize size = QImageReader(store.ImagePath(image)).size();
    if (!size.isValid() || size.isEmpty())
    {
      skip("image size could not be read");
      continue;
    }

    const std::string text = store.ReadLabelText(image);
    if (text.empty())
    {
      skip("label file is empty or cannot be read");
      continue;
    }
    std::vector<segcore::Segment> parsed =
        segcore::NormalizedFormatToSegments(text, size.width(), size.height());
    // Lines the parser dropped had fewer than kMinPolygonPoints vertices.
    int skipped = std::max(0, CountPolygonLines(text) - static_cast<int>(parsed.size()));

    LabeledImage entry;
    for (segcore::Segment& seg : parsed)
    {
      for (segcore::Point2D& p : seg.points)
      {
        // Pixel-edge convention: the image spans [0, w] x [0, h]
        p.x = std::clamp(p.x, 0.0, static_cast<double>(size.width()));
        p.y = std::clamp(p.y, 0.0, static_cast<double>(size.height()));
      }
      if (seg.points.size() < static_cast<size_t>(segcore::kMinPolygonPoints) ||
          (request.options.format != DatasetExportFormat::kSegmentation &&
           IsZeroArea(seg, size.width(), size.height())))
      {
        ++skipped;
        continue;
      }
      entry.segments.push_back(std::move(seg));
    }
    result->skipped_polygons += skipped;
    if (entry.segments.empty())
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
    if (!WriteFileAtomically(path, QByteArray::fromStdString(text), true, &result->error))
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
    if (!WriteFileAtomically(path, QByteArray::fromStdString(json), false, &result->error))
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
  result.error = ValidateOutputDirectory(request.project_directory, request.output_directory);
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

  if (!QDir().mkpath(request.output_directory))
  {
    result.error = QString("Cannot create %1").arg(request.output_directory);
    return result;
  }
  // New files first (each replaced atomically), then remove only the previous files
  // this export did not rewrite: a failed write keeps the previous export usable.
  result.ok = request.options.format == DatasetExportFormat::kCocoJson
                  ? ExportCoco(request, images, &result)
                  : ExportText(request, images, &result);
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
