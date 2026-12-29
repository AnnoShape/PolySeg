#ifndef IMAGEREMOVAL_H
#define IMAGEREMOVAL_H

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <functional>

class LabelStore;
class ProjectConfig;

// Removal of an image from a project (PS-909), without widgets.
//
// Nothing is deleted: the image and every file that belongs to it move to a new
// folder <project>/.trash/<timestamp>/ that keeps the project layout
// (images/<image>, labels/<label files>), so moving the folder content back
// into the project restores the image with its annotations. The trash folder
// is outside images/ and labels/, so no scan, export or statistic sees it.
namespace imageremoval
{

// Project-relative name of the trash folder.
inline constexpr char kTrashDirectory[] = ".trash";

// Existing files of `image_file` (a file name in <project>/images), as absolute
// paths, the image first: the image, LabelStore::ExistingLabelFiles() (label,
// label backups, .meta) and the temperature statistics CSVs kept next to the
// label (EdgeAssist::StatsCsvPathForLabel() and ManualStatsCsvPath()).
// Temperature matrices are source data that may be shared, so they stay.
// Label files that another project image maps to as well (same label stem,
// e.g. x.png and x.jpg) also stay: they hold that image's annotations too.
QStringList RelatedFiles(const LabelStore& labels, const QString& image_file);

// <project>/.trash/<yyyyMMdd-HHmmss-zzz> for `now`, with "-2", "-3", ...
// appended while that path exists. The folder is not created.
QString NewTrashDirectory(const QString& project_directory, const QDateTime& now);

struct RemovalResult
{
  bool ok = false;
  // The trash folder that received the files; empty on failure.
  QString trash_directory;
  // Project-relative paths of the moved files, in RelatedFiles() order.
  QStringList moved_files;
  // Reason of a failure.
  QString error;
};

// Moves one file; returns false (reason in `error`) on failure. The default
// is QFile::rename(); tests pass one that fails on purpose.
using FileMover =
    std::function<bool(const QString& source, const QString& target, QString* error)>;

// Moves RelatedFiles() of `image_file` into NewTrashDirectory() and drops the
// split assignment of the image from `config`; the caller saves the project
// file. All or nothing: when a move fails, the files moved so far go back and
// `config` is left unchanged.
RemovalResult MoveImageToTrash(const LabelStore& labels, const QString& image_file,
                               const QDateTime& now, ProjectConfig* config,
                               const FileMover& mover = nullptr);

// Index of the image to show after the one at `removed_index` left the list:
// the image that took its place, the first one when the last image was
// removed (Next wraps around too), -1 when `remaining_count` is 0.
int IndexAfterRemoval(int removed_index, int remaining_count);

}  // namespace imageremoval

#endif  // IMAGEREMOVAL_H
