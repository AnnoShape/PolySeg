#ifndef LABELSTORE_H
#define LABELSTORE_H

#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>
#include <string>
#include <vector>

#include <segcore/segment.h>

// File-level access to the annotations of a project: label paths, reading and
// writing of approved labels (.txt) and AI detections awaiting review (.meta),
// approve/reject, and per-image label state.
//
// The class only depends on QtCore and segcore so that it can be unit tested
// without a QApplication or any widget. It holds no state besides the project
// directory: every query goes to the file system, so it never goes stale when
// another component writes a label file.
//
// Layout of a project directory:
//   <project>/images/<image file>
//   <project>/labels/<image base name>.txt   approved annotations
//   <project>/labels/<image base name>.meta  unreviewed AI detections
//
// The base name is QFileInfo::completeBaseName(): only the last extension is
// dropped, whatever its case ("a.b.png" -> "a.b.txt", "A.PNG" -> "A.txt").
// Every component (editor, AI review, batch detection, statistics) derives
// label names through this class, so they all use this one rule.
//
// Both files use the normalized format `class_id x1 y1 x2 y2 ...` (one polygon
// per line, coordinates in [0, 1]); see segcore/normalized_format_serializer.h.
//
// Legacy .meta names: before PS-015 the AI review derived .meta names from
// QFileInfo::baseName() ("a.b.png" -> "a.meta"). Such a file is still read,
// approved and rejected when the new name does not exist and the legacy name
// is unambiguous, i.e. no other image in <project>/images starts with "a.".
// Approved labels were always written under the editor name, so .txt files
// need no fallback.
class LabelStore
{
 public:
  // Outcome of PromoteMetaToApproved().
  enum class PromoteResult
  {
    kNoMeta,    // nothing to promote, no file was touched
    kPromoted,  // .txt now holds the .meta content, .meta removed
    kFailed     // reading .meta or writing .txt failed; both files are unchanged
  };

  // Aggregates computed by ComputeStatistics().
  struct Statistics
  {
    int labeled_images = 0;
    int unlabeled_images = 0;
    QMap<int, int> class_polygon_counts;
    QMap<int, QSet<QString>> class_image_counts;
  };

  LabelStore() = default;
  explicit LabelStore(const QString& project_directory);

  void SetProjectDirectory(const QString& project_directory);
  const QString& ProjectDirectory() const { return project_directory_; }
  bool HasProject() const { return !project_directory_.isEmpty(); }

  // Directory layout. `image` is either a bare file name from the image list or
  // a full path; only its file name matters for label paths.
  QString LabelsDirectory() const;
  QString ImagePath(const QString& image_file) const;

  // Approved label (.txt).
  QString LabelPath(const QString& image) const;
  QString RelativeLabelPath(const QString& image) const;
  bool HasLabel(const QString& image) const;

  // Raw label text; empty when the file is missing or cannot be read.
  std::string ReadLabelText(const QString& image) const;
  // Writes the label text atomically (see atomicfile.h): readers never see a
  // truncated file and a failed write keeps the previous label. Empty text
  // deletes the label file (an image without polygons has no label file);
  // otherwise the labels directory is created on demand. Returns false on
  // failure; `error`, when given, receives the reason.
  bool WriteLabelText(const QString& image, const std::string& text,
                      QString* error = nullptr) const;

  // Parsed labels in pixel coordinates of a `width` x `height` image. Returns
  // std::nullopt when there is no label file or it is empty.
  std::optional<std::vector<segcore::Segment>> ReadLabels(const QString& image, int width,
                                                          int height) const;
  bool WriteLabels(const QString& image, const std::vector<segcore::Segment>& segments, int width,
                   int height, QString* error = nullptr) const;

  // AI detections awaiting review (.meta). MetaPath() is where new detections
  // are written; ReadableMetaPath() is the file that holds the detections of
  // `image` now: MetaPath() if it exists, otherwise an unambiguous legacy name
  // if that exists, otherwise MetaPath().
  QString MetaPath(const QString& image) const;
  QString ReadableMetaPath(const QString& image) const;
  bool HasMeta(const QString& image) const;
  bool HasApprovedLabel(const QString& image) const;
  // An image is unreviewed until it has an approved label, whether or not AI
  // detections are waiting in a .meta file.
  bool IsUnreviewed(const QString& image) const;

  // Replaces the approved label with the content of the .meta file. The .txt is
  // replaced atomically first and the .meta is removed only afterwards, so at
  // every moment at least one of the two files holds the annotations. If the
  // .meta cannot be removed after a successful write the result is still
  // kPromoted (the image counts as approved; the stale .meta is harmless).
  PromoteResult PromoteMetaToApproved(const QString& image, QString* error = nullptr) const;
  // Removes the .meta file (and an unambiguous legacy .meta). Returns true when
  // a .meta file existed.
  bool DeleteMeta(const QString& image) const;

  // Image list queries. `images` are file names relative to <project>/images.
  // FindNextUnreviewed searches cyclically starting next to `current_index` and
  // return the index of the match, or -1.
  int FindNextUnreviewed(const QStringList& images, int current_index) const;
  QStringList LabeledImages(const QStringList& images) const;
  int CountLabeled(const QStringList& images) const;
  int CountApproved(const QStringList& images) const;
  int CountUnreviewed(const QStringList& images) const;

  // Per-class polygon and image counts read from the label files (LabelPath()).
  Statistics ComputeStatistics(const QStringList& images) const;

 private:
  // Legacy (pre PS-015) .meta path of `image` if that file exists and belongs
  // unambiguously to `image`; empty otherwise.
  QString LegacyMetaPath(const QString& image) const;
  // Removes the current and the legacy .meta file. True when one existed.
  bool RemoveMetaFiles(const QString& image) const;

  QString project_directory_;
};

#endif  // LABELSTORE_H
