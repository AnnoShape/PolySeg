#include "labelstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

#include "atomicfile.h"
#include "filestamp.h"

namespace
{

// True when `text` holds at least one non-blank line, i.e. one polygon.
bool HasPolygonLines(const QByteArray& text)
{
  for (const char c : text)
  {
    if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return true;
  }
  return false;
}

// True for the part of a backup name after "<label>.bak": "" or ".<digits>"
// (see BackupLabelFile()).
bool IsBackupSuffix(const QString& suffix)
{
  if (suffix.isEmpty())
    return true;
  if (suffix.size() < 2 || suffix[0] != '.')
    return false;
  for (qsizetype i = 1; i < suffix.size(); ++i)
  {
    if (!suffix[i].isDigit())
      return false;
  }
  return true;
}

}  // namespace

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

LabelStore::LabelState LabelStore::GetLabelState(const QString& image) const
{
  QFile f(LabelPath(image));
  if (!f.exists()) return LabelState::kUntouched;
  // An unreadable file still marks the image as reviewed; treat it as empty.
  if (!f.open(QIODevice::ReadOnly)) return LabelState::kReviewedEmpty;
  return HasPolygonLines(f.readAll()) ? LabelState::kAnnotated : LabelState::kReviewedEmpty;
}

std::string LabelStore::ReadLabelText(const QString& image) const
{
  QFile f(LabelPath(image));
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  return f.readAll().toStdString();
}

bool LabelStore::WriteLabelText(const QString& image, const std::string& text, SaveKind kind,
                                QString* error) const
{
  const QString path = LabelPath(image);
  // Auto-save never turns an untouched image into a reviewed one.
  if (text.empty() && kind == SaveKind::kAutoSave && !QFile::exists(path)) return true;

  const QString labels_dir = LabelsDirectory();
  QDir dir;
  if (!dir.exists(labels_dir) && !dir.mkpath(labels_dir))
  {
    if (error != nullptr) *error = QString("Cannot create labels directory %1").arg(labels_dir);
    return false;
  }

  return atomicfile::WriteFile(path, QByteArray::fromStdString(text), atomicfile::Mode::kText,
                               error);
}

std::optional<std::vector<segcore::Segment>> LabelStore::ReadLabels(
    const QString& image, int width, int height, segcore::NormalizedParseReport* report) const
{
  const std::string text = ReadLabelText(image);
  if (text.empty()) return std::nullopt;
  return segcore::NormalizedFormatToSegments(text, width, height, report);
}

QString LabelStore::NextBackupPath(const QString& image) const
{
  return ::NextBackupPath(LabelPath(image));
}

QString LabelStore::BackupLabelFile(const QString& image, QString* error) const
{
  const QString source = LabelPath(image);
  const QString target = NextBackupPath(image);
  QFile file(source);
  if (!file.copy(target))
  {
    if (error != nullptr)
      *error = QString("Cannot back up %1: %2").arg(source, file.errorString());
    return {};
  }
  return target;
}

QString LabelStore::BackupLabelText(const QString& image, const std::string& text,
                                    QString* error) const
{
  const QString labels_dir = LabelsDirectory();
  if (!QDir().mkpath(labels_dir))
  {
    if (error != nullptr)
      *error = QString("Cannot create labels directory %1").arg(labels_dir);
    return {};
  }
  const QString target = NextBackupPath(image);
  if (!atomicfile::WriteFile(target, QByteArray::fromStdString(text), atomicfile::Mode::kText,
                             error))
    return {};
  return target;
}

bool LabelStore::WriteLabels(const QString& image, const std::vector<segcore::Segment>& segments,
                             int width, int height, SaveKind kind, QString* error) const
{
  return WriteLabelText(image, segcore::SegmentsToNormalizedFormat(segments, width, height), kind,
                        error);
}

QString LabelStore::LabelStemKey(const QString& image, Qt::CaseSensitivity cs)
{
  const QString stem = QFileInfo(image).completeBaseName();
  return cs == Qt::CaseInsensitive ? stem.toCaseFolded() : stem;
}

QList<QStringList> LabelStore::FindLabelStemCollisions(const QStringList& images,
                                                       Qt::CaseSensitivity cs)
{
  QList<QStringList> groups;
  QMap<QString, qsizetype> group_of_key;
  for (const QString& image : images)
  {
    const QString key = LabelStemKey(image, cs);
    const auto found = group_of_key.constFind(key);
    if (found == group_of_key.constEnd())
    {
      group_of_key.insert(key, groups.size());
      groups.append(QStringList{image});
    }
    else
    {
      groups[*found].append(image);
    }
  }
  groups.removeIf([](const QStringList& group) { return group.size() < 2; });
  return groups;
}

QString LabelStore::FindLabelStemOwner(const QString& image, const QStringList& images)
{
  const QString name = QFileInfo(image).fileName();
  const QString key = LabelStemKey(image);
  for (const QString& other : images)
  {
    if (other != name && LabelStemKey(other) == key)
      return other;
  }
  return {};
}

QString LabelStore::FindLabelStemOwnerInProject(const QString& image) const
{
  return FindLabelStemOwner(image, QDir(project_directory_ + "/images").entryList(QDir::Files));
}

QString LabelStore::MetaPath(const QString& image) const
{
  return LabelsDirectory() + "/" + QFileInfo(image).completeBaseName() + ".meta";
}

QString LabelStore::LegacyMetaPath(const QString& image) const
{
  const QFileInfo info(image);
  const QString legacy_base = info.baseName();
  if (legacy_base == info.completeBaseName()) return {};

  const QString legacy_path = LabelsDirectory() + "/" + legacy_base + ".meta";
  if (!QFile::exists(legacy_path)) return {};

  // Under the old rule every image whose name starts with "<legacy_base>."
  // wrote to the same file, so it is only used when no other image could have
  // written it. This also excludes "<legacy_base>.png", whose current .meta
  // name is the legacy path itself. Known limit: if "<legacy_base>.png" is
  // imported only later, it then sees this file as its own .meta (it is not
  // renamed on import); approving either image consumes it.
  const QStringList entries = QDir(project_directory_ + "/images").entryList(QDir::Files);
  for (const QString& entry : entries)
  {
    if (entry != info.fileName() && QFileInfo(entry).baseName() == legacy_base) return {};
  }
  return legacy_path;
}

QString LabelStore::ReadableMetaPath(const QString& image) const
{
  const QString path = MetaPath(image);
  if (QFile::exists(path)) return path;
  const QString legacy_path = LegacyMetaPath(image);
  return legacy_path.isEmpty() ? path : legacy_path;
}

bool LabelStore::HasMeta(const QString& image) const
{
  return QFile::exists(ReadableMetaPath(image));
}

bool LabelStore::HasApprovedLabel(const QString& image) const
{
  return HasLabel(image);
}

bool LabelStore::IsUnreviewed(const QString& image) const
{
  return !HasApprovedLabel(image);
}

LabelStore::PromoteResult LabelStore::PromoteMetaToApproved(const QString& image,
                                                            QString* error) const
{
  const QString meta_path = ReadableMetaPath(image);
  const QString label_path = LabelPath(image);

  if (!QFile::exists(meta_path)) return PromoteResult::kNoMeta;

  // Copy instead of rename: QFile::rename() refuses to overwrite, and removing
  // the old .txt first would open a window in which a crash loses it.
  QFile meta(meta_path);
  if (!meta.open(QIODevice::ReadOnly))
  {
    if (error != nullptr)
      *error = QString("Cannot read %1: %2").arg(meta_path, meta.errorString());
    return PromoteResult::kFailed;
  }
  const QByteArray content = meta.readAll();
  meta.close();

  // Binary mode: the .meta bytes are copied unchanged.
  if (!atomicfile::WriteFile(label_path, content, atomicfile::Mode::kBinary, error))
    return PromoteResult::kFailed;

  RemoveMeta(image);
  return PromoteResult::kPromoted;
}

bool LabelStore::RemoveMeta(const QString& image, bool* removed, QString* error) const
{
  // The legacy path is looked up first: it is only used while it is unambiguous.
  const QString legacy_path = LegacyMetaPath(image);
  QStringList paths{MetaPath(image)};
  if (!legacy_path.isEmpty())
    paths.append(legacy_path);

  bool any_removed = false;
  QStringList failures;
  for (const QString& path : paths)
  {
    QFile file(path);
    if (!file.exists())
      continue;
    if (file.remove())
    {
      any_removed = true;
    }
    else
    {
      failures.append(QString("Cannot remove %1: %2").arg(path, file.errorString()));
    }
  }
  if (removed != nullptr)
    *removed = any_removed;
  if (failures.isEmpty())
    return true;
  if (error != nullptr)
    *error = failures.join('\n');
  return false;
}

bool LabelStore::DeleteMeta(const QString& image) const
{
  const bool existed = QFile::exists(MetaPath(image)) || !LegacyMetaPath(image).isEmpty();
  RemoveMeta(image);
  return existed;
}

QStringList LabelStore::ExistingLabelFiles(const QString& image) const
{
  QStringList files;
  const QString label_path = LabelPath(image);
  if (QFile::exists(label_path))
    files.append(label_path);

  const QString backup_prefix = QFileInfo(label_path).fileName() + ".bak";
  const QStringList entries = QDir(LabelsDirectory()).entryList(QDir::Files, QDir::Name);
  for (const QString& entry : entries)
  {
    if (entry.startsWith(backup_prefix) && IsBackupSuffix(entry.mid(backup_prefix.size())))
      files.append(LabelsDirectory() + "/" + entry);
  }

  const QString meta_path = MetaPath(image);
  if (QFile::exists(meta_path))
    files.append(meta_path);
  const QString legacy_meta_path = LegacyMetaPath(image);
  if (!legacy_meta_path.isEmpty())
    files.append(legacy_meta_path);
  return files;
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

LabelStore::Statistics LabelStore::ComputeStatistics(const QStringList& images) const
{
  Statistics stats;
  for (const QString& img : images)
  {
    QFile file(LabelPath(img));
    if (!file.exists())
    {
      stats.unlabeled_images++;
      continue;
    }

    // A label file marks the image as reviewed even without polygons (and even
    // when it cannot be read), as in HasLabel() and CountLabeled().
    stats.labeled_images++;
    bool has_annotations = false;
    if (file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
      QTextStream in(&file);
      while (!in.atEnd())
      {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;
        has_annotations = true;
        const QStringList parts = line.split(' ', Qt::SkipEmptyParts);
        bool is_number = false;
        const int class_id = parts.isEmpty() ? -1 : parts[0].toInt(&is_number);
        // A malformed line (no integer class id) is not counted as class 0
        if (!is_number || class_id < 0) continue;
        stats.class_polygon_counts[class_id]++;
        stats.class_image_counts[class_id].insert(img);
      }
    }
    if (!has_annotations) stats.empty_images++;
  }
  return stats;
}
