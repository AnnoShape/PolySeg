#include "imageremoval.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "edgeassist.h"
#include "labelstore.h"
#include "projectconfig.h"

namespace imageremoval
{
namespace
{

bool RenameFile(const QString& source, const QString& target, QString* error)
{
  QFile file(source);
  if (file.rename(target))
    return true;
  if (error != nullptr)
    *error = file.errorString();
  return false;
}

// True when another image in <project>/images uses the label path of `image_file`.
bool LabelPathIsShared(const LabelStore& labels, const QString& image_file)
{
  const QString name = QFileInfo(image_file).fileName();
  const QString label_path = labels.LabelPath(name);
  const QStringList entries = QDir(labels.ProjectDirectory() + "/images").entryList(QDir::Files);
  for (const QString& entry : entries)
  {
    if (entry != name && labels.LabelPath(entry) == label_path)
      return true;
  }
  return false;
}

}  // namespace

QStringList RelatedFiles(const LabelStore& labels, const QString& image_file)
{
  QStringList files;
  const QString image_path = labels.ImagePath(QFileInfo(image_file).fileName());
  if (QFile::exists(image_path))
    files.append(image_path);
  // A shared label belongs to the image that stays as well.
  if (LabelPathIsShared(labels, image_file))
    return files;
  files.append(labels.ExistingLabelFiles(image_file));

  const QString label_path = labels.LabelPath(image_file);
  for (const QString& csv_path :
       {EdgeAssist::StatsCsvPathForLabel(label_path), EdgeAssist::ManualStatsCsvPath(label_path),
        EdgeAssist::ManualStatsCsvPath(label_path, true)})
  {
    if (QFile::exists(csv_path))
      files.append(QDir::cleanPath(csv_path));
  }
  return files;
}

QString NewTrashDirectory(const QString& project_directory, const QDateTime& now)
{
  const QString base =
      QString("%1/%2/%3")
          .arg(project_directory, kTrashDirectory, now.toString("yyyyMMdd-HHmmss-zzz"));
  QString path = base;
  for (int i = 2; QFileInfo::exists(path); ++i)
  {
    path = QString("%1-%2").arg(base).arg(i);
  }
  return path;
}

RemovalResult MoveImageToTrash(const LabelStore& labels, const QString& image_file,
                               const QDateTime& now, ProjectConfig* config, const FileMover& mover)
{
  const FileMover move = mover ? mover : FileMover(RenameFile);
  RemovalResult result;
  const QDir project(labels.ProjectDirectory());
  const QStringList files = RelatedFiles(labels, image_file);
  // RelatedFiles() lists the image first when it exists.
  if (files.isEmpty() || files.first() != labels.ImagePath(QFileInfo(image_file).fileName()))
  {
    result.error = QString("%1 is not in the project").arg(image_file);
    return result;
  }

  const QString trash = NewTrashDirectory(labels.ProjectDirectory(), now);
  // Pairs of (source, target) already moved, for the rollback.
  QList<QPair<QString, QString>> moved;
  for (const QString& source : files)
  {
    const QString relative = project.relativeFilePath(source);
    const QString target = trash + "/" + relative;
    if (!QDir().mkpath(QFileInfo(target).absolutePath()))
    {
      result.error = QString("Cannot create %1").arg(QFileInfo(target).absolutePath());
    }
    else
    {
      QString reason;
      if (move(source, target, &reason))
      {
        moved.append({source, target});
        result.moved_files.append(relative);
        continue;
      }
      result.error = QString("Cannot move %1: %2").arg(relative, reason);
    }

    // Undo the moves done so far. The trash folder (new, so it holds only
    // these files) is removed only when every file went back.
    bool restored = true;
    for (auto it = moved.crbegin(); it != moved.crend(); ++it)
    {
      if (RenameFile(it->second, it->first, nullptr))
        continue;
      restored = false;
      result.error += QString("\nCould not move %1 back from %2").arg(it->first, it->second);
    }
    if (restored)
      QDir(trash).removeRecursively();
    result.moved_files.clear();
    return result;
  }

  if (config != nullptr)
    config->RemoveImageSplit(QFileInfo(image_file).fileName());
  result.ok = true;
  result.trash_directory = trash;
  return result;
}

int IndexAfterRemoval(int removed_index, int remaining_count)
{
  if (remaining_count <= 0)
    return -1;
  return removed_index >= 0 && removed_index < remaining_count ? removed_index : 0;
}

}  // namespace imageremoval
