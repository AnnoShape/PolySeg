#ifndef CLASSIDREWRITE_H
#define CLASSIDREWRITE_H

#include <QByteArray>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

// Class ids in the label files of a project (PS-901): how many polygons and
// images use a class, and rewriting or deleting the polygons of a class when
// the class is removed from the project.
//
// Both kinds of label files are covered, in <project>/labels:
//   *.txt   approved annotations (one file per image)
//   *.meta  AI detections awaiting review; they are rewritten the same way, so
//           approving them later cannot bring a removed class id back. A .meta
//           left with no polygon line is removed (nothing waits for review).
//           A .txt left without polygons stays as an empty file: the image
//           remains reviewed (see labelstore.h).
// Backups (*.txt.bak, *.txt.bak.N, PS-904) and other files are left as they are.
//
// Only the class id token at the start of a polygon line is touched; the rest
// of the line, the line endings and lines that cannot be read (no integer class
// id) are kept byte for byte, so the label format (`class_id x1 y1 ...`) does
// not change. Each file is replaced atomically (atomicfile.h) and only when its
// content changes.
//
// QtCore only, no widgets: unit tested in tests/classidrewrite_test.cpp.
namespace classids
{

// Target in a class id mapping: the polygons of the class are deleted.
constexpr int kDeletePolygons = -1;

// Polygons and files per class id, read from the label files.
struct ClassUsage
{
  // Approved labels (.txt): polygon count and label file names per class id.
  QMap<int, int> label_polygons;
  QMap<int, QSet<QString>> label_files;
  // Detections awaiting review (.meta).
  QMap<int, int> meta_polygons;
  QMap<int, QSet<QString>> meta_files;
};

// Usage of one class after a pending mapping (see ResolveClassId) is applied.
struct ClassCount
{
  int label_polygons = 0;
  int label_files = 0;  // = images with approved polygons of the class
  int meta_polygons = 0;
  int meta_files = 0;  // = images with detections of the class

  bool IsUsed() const { return label_polygons > 0 || meta_polygons > 0; }
};

// Outcome of RewriteClassIds().
struct RewriteResult
{
  int files_changed = 0;
  int polygons_reassigned = 0;
  int polygons_deleted = 0;
  // One entry per file that could not be read or written; such a file keeps
  // its previous content.
  QStringList errors;
};

// Class id of a polygon line ("<id> x1 y1 ..."), or -1 when the line is blank
// or does not start with a non-negative integer.
int LineClassId(const QByteArray& line);

// Reads every .txt and .meta file in `labels_directory`. A missing directory
// gives an empty result.
ClassUsage CountClassUsage(const QString& labels_directory);

// Where the polygons of `class_id` end up under `mapping` (old id -> new id or
// kDeletePolygons): mapping.value(class_id), or class_id itself when it is not
// mapped. Mappings built with ComposeRemoval() never chain.
int ResolveClassId(const QMap<int, int>& mapping, int class_id);

// Usage of `class_id` once `mapping` is applied: its own polygons (unless it is
// mapped away) plus those of every class mapped onto it.
ClassCount CountFor(const ClassUsage& usage, int class_id,
                    const QMap<int, int>& mapping = QMap<int, int>());

// Adds "remove `removed_id`, its polygons go to `target_id`" (a class id or
// kDeletePolygons) to `mapping`. Earlier entries that pointed at `removed_id`
// are redirected to `target_id`, so every entry maps straight to its final id.
QMap<int, int> ComposeRemoval(QMap<int, int> mapping, int removed_id, int target_id);

// Rewrites the polygon lines of `text` according to `mapping`; counts the
// changed lines in `reassigned` and `deleted` when given.
QByteArray RewriteText(const QByteArray& text, const QMap<int, int>& mapping,
                       int* reassigned = nullptr, int* deleted = nullptr);

// Applies `mapping` to every .txt and .meta file in `labels_directory`. An empty
// mapping touches nothing.
RewriteResult RewriteClassIds(const QString& labels_directory, const QMap<int, int>& mapping);

}  // namespace classids

#endif  // CLASSIDREWRITE_H
