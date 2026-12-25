#include "labelstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

#include <segcore/normalized_format_serializer.h>

LabelStore::LabelStore(const QString& project_directory) : project_directory_(project_directory) {}

void LabelStore::SetProjectDirectory(const QString& project_directory)
{
  project_directory_ = project_directory;
}

QString LabelStore::LabelsDirectory() const
{
  return project_directory_ + "/labels";
}

QString LabelStore::ImagePath(const QString& image_file) const
{
  return project_directory_ + "/images/" + image_file;
}

QString LabelStore::LabelPath(const QString& image) const
{
  return LabelsDirectory() + "/" + QFileInfo(image).completeBaseName() + ".txt";
}

QString LabelStore::RelativeLabelPath(const QString& image) const
{
  return "labels/" + QFileInfo(image).completeBaseName() + ".txt";
}

bool LabelStore::HasLabel(const QString& image) const
{
  return QFile::exists(LabelPath(image));
}

std::string LabelStore::ReadLabelText(const QString& image) const
{
  QFile f(LabelPath(image));
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  return f.readAll().toStdString();
}

void LabelStore::WriteLabelText(const QString& image, const std::string& text) const
{
  const QString path = LabelPath(image);
  if (text.empty())
  {
    QFile::remove(path);
    return;
  }

  const QString labels_dir = LabelsDirectory();
  QDir dir;
  if (!dir.exists(labels_dir)) dir.mkpath(labels_dir);

  QFile f(path);
  if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(QByteArray::fromStdString(text));
}

std::optional<std::vector<segcore::Segment>> LabelStore::ReadLabels(const QString& image,
                                                                    int width, int height) const
{
  const std::string text = ReadLabelText(image);
  if (text.empty()) return std::nullopt;
  return segcore::NormalizedFormatToSegments(text, width, height);
}

void LabelStore::WriteLabels(const QString& image, const std::vector<segcore::Segment>& segments,
                             int width, int height) const
{
  WriteLabelText(image, segcore::SegmentsToNormalizedFormat(segments, width, height));
}

QString LabelStore::MetaPath(const QString& image) const
{
  return LabelsDirectory() + "/" + QFileInfo(image).baseName() + ".meta";
}

QString LabelStore::ApprovedLabelPath(const QString& image) const
{
  return LabelsDirectory() + "/" + QFileInfo(image).baseName() + ".txt";
}

bool LabelStore::HasMeta(const QString& image) const
{
  return QFile::exists(MetaPath(image));
}

bool LabelStore::HasApprovedLabel(const QString& image) const
{
  return QFile::exists(ApprovedLabelPath(image));
}

bool LabelStore::IsUnreviewed(const QString& image) const
{
  return !HasApprovedLabel(image);
}

LabelStore::PromoteResult LabelStore::PromoteMetaToApproved(const QString& image) const
{
  const QString meta_path = MetaPath(image);
  const QString label_path = ApprovedLabelPath(image);

  if (!QFile::exists(meta_path)) return PromoteResult::kNoMeta;

  if (QFile::exists(label_path)) QFile::remove(label_path);

  return QFile::rename(meta_path, label_path) ? PromoteResult::kPromoted : PromoteResult::kFailed;
}

bool LabelStore::DeleteMeta(const QString& image) const
{
  const QString meta_path = MetaPath(image);
  if (!QFile::exists(meta_path)) return false;
  QFile::remove(meta_path);
  return true;
}

int LabelStore::FindNextUnreviewed(const QStringList& images, int current_index) const
{
  const int count = static_cast<int>(images.size());
  const int start_index = current_index + 1;
  for (int i = 0; i < count; ++i)
  {
    const int idx = (start_index + i) % count;
    if (IsUnreviewed(ImagePath(images[idx]))) return idx;
  }
  return -1;
}

QStringList LabelStore::LabeledImages(const QStringList& images) const
{
  QStringList labeled;
  for (const QString& image : images)
  {
    if (HasLabel(image)) labeled.append(image);
  }
  return labeled;
}

int LabelStore::CountLabeled(const QStringList& images) const
{
  return static_cast<int>(LabeledImages(images).size());
}

int LabelStore::CountApproved(const QStringList& images) const
{
  int count = 0;
  for (const QString& image : images)
  {
    if (HasApprovedLabel(ImagePath(image))) count++;
  }
  return count;
}

int LabelStore::CountUnreviewed(const QStringList& images) const
{
  int count = 0;
  for (const QString& image : images)
  {
    if (IsUnreviewed(ImagePath(image))) count++;
  }
  return count;
}

// The statistics view has always derived the label name by replacing known
// image extensions anywhere in the file name. This differs from LabelPath() for
// unusual names (upper-case extensions, an extension-like part in the middle of
// the name); it is kept as is so that this refactor does not change the
// numbers the dialog shows.
QString LabelStore::StatisticsLabelPath(const QString& image_file) const
{
  QString label_path = LabelsDirectory() + "/" + image_file;
  label_path.replace(".bmp", ".txt")
      .replace(".jpg", ".txt")
      .replace(".png", ".txt")
      .replace(".jpeg", ".txt")
      .replace(".tiff", ".txt")
      .replace(".tif", ".txt");
  return label_path;
}

LabelStore::Statistics LabelStore::ComputeStatistics(const QStringList& images) const
{
  Statistics stats;
  for (const QString& img : images)
  {
    QFile file(StatisticsLabelPath(img));
    if (file.exists() && file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
      QTextStream in(&file);
      bool has_annotations = false;

      while (!in.atEnd())
      {
        const QString line = in.readLine().trimmed();
        if (!line.isEmpty())
        {
          has_annotations = true;
          const QStringList parts = line.split(' ', Qt::SkipEmptyParts);
          bool is_number = false;
          const int class_id = parts.isEmpty() ? -1 : parts[0].toInt(&is_number);
          // A malformed line (no integer class id) is not counted as class 0
          if (is_number && class_id >= 0)
          {
            stats.class_polygon_counts[class_id]++;
            stats.class_image_counts[class_id].insert(img);
          }
        }
      }
      file.close();

      if (has_annotations)
        stats.labeled_images++;
      else
        stats.unlabeled_images++;
    }
    else
    {
      stats.unlabeled_images++;
    }
  }
  return stats;
}
