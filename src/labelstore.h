#ifndef LABELSTORE_H
#define LABELSTORE_H

#include <segcore/normalized_format_serializer.h>
#include <segcore/segment.h>

#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>
#include <string>
#include <vector>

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
// Review state ("reviewed, empty"). The existence of the .txt file,
// not its content, says whether an image was reviewed:
//   no .txt                       untouched (kUntouched): never saved, never
//                                 approved; Next/Previous Unlabeled stop here,
//                                 batch detection processes it;
//   .txt with no polygon lines    reviewed, no objects (kReviewedEmpty): a
//                                 negative example; counts as labeled and
//                                 approved, batch detection skips it;
//   .txt with polygon lines       annotated (kAnnotated).
// An empty file is zero lines of the normalized format, so the format itself
// is unchanged. Whitespace-only lines count as no polygons.
//
// Writing rule (SaveKind):
//   kExplicit  (Save, Approve): always writes the file, so saving an image
//              without polygons writes an empty .txt and marks it reviewed;
//   kAutoSave  (every edit, navigation): writes polygons as usual; without
//              polygons it truncates an existing .txt to empty (deleting the
//              last polygon keeps the image reviewed) and creates nothing when
//              there is no .txt (an untouched image stays untouched).
// No write ever deletes a label file; an image only returns to untouched when
// its .txt is removed outside the editor.
//
// Legacy .meta names: in old versions the AI review derived .meta names from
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

  // Review state of one image; see the class comment.
  enum class LabelState
  {
    kUntouched,
    kReviewedEmpty,
    kAnnotated
  };

  // Who asks for a write; decides what an empty polygon list does (see the
  // class comment).
  enum class SaveKind
  {
    kAutoSave,
    kExplicit
  };

  // Aggregates computed by ComputeStatistics().
  struct Statistics
  {
    // Images with a label file (annotated or reviewed empty); always equal to
    // CountLabeled().
    int labeled_images = 0;
    // Subset of labeled_images whose label file holds no polygon.
    int empty_images = 0;
    // Images without a label file.
    int unlabeled_images = 0;
    QMap<int, int> class_polygon_counts;
    QMap<int, QSet<QString>> class_image_counts;

    // Polygons with a valid class id, summed over all classes.
    int TotalPolygons() const
    {
      int total = 0;
      for (const int count : class_polygon_counts)
        total += count;
      return total;
    }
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
  // True when the image was reviewed, i.e. its .txt exists (even if empty).
  bool HasLabel(const QString& image) const;
  LabelState GetLabelState(const QString& image) const;

  // Raw label text; empty when the file is missing or cannot be read.
  std::string ReadLabelText(const QString& image) const;
  // Writes the label text atomically (see atomicfile.h): readers never see a
  // truncated file and a failed write keeps the previous label. The labels
  // directory is created on demand. Empty text follows the writing rule of
  // the class comment: kExplicit writes an empty file, kAutoSave empties an
  // existing file and otherwise touches nothing. Returns false on failure;
  // `error`, when given, receives the reason.
  bool WriteLabelText(const QString& image, const std::string& text,
                      SaveKind kind = SaveKind::kAutoSave, QString* error = nullptr) const;

  // Parsed labels in pixel coordinates of a `width` x `height` image. Returns
  // std::nullopt when there is no label file or it is empty (use
  // GetLabelState() to tell the two apart). `report`, when given, receives the
  // lines that could not be read exactly (see NormalizedParseReport).
  std::optional<std::vector<segcore::Segment>> ReadLabels(
      const QString& image, int width, int height,
      segcore::NormalizedParseReport* report = nullptr) const;

  // Copies the label file of `image` to labels/<name>.txt.bak (or .txt.bak.1,
  // .txt.bak.2, ... when that exists; a backup is never overwritten). The
  // editor calls it before it rewrites a label file that had unreadable lines,
  // so those lines stay recoverable. Returns the backup path, or an
  // empty string on failure with the reason in `error`.
  QString BackupLabelFile(const QString& image, QString* error = nullptr) const;
  // The path BackupLabelFile() would write now.
  QString NextBackupPath(const QString& image) const;
  // Writes `text` (e.g. the editor's version of a label file that another
  // program changed) to NextBackupPath() without touching the label
  // file. Returns the backup path, or an empty string with the reason in
  // `error`.
  QString BackupLabelText(const QString& image, const std::string& text,
                          QString* error = nullptr) const;
  bool WriteLabels(const QString& image, const std::vector<segcore::Segment>& segments, int width,
                   int height, SaveKind kind = SaveKind::kAutoSave,
                   QString* error = nullptr) const;

  // AI detections awaiting review (.meta). MetaPath() is where new detections
  // are written; ReadableMetaPath() is the file that holds the detections of
  // `image` now: MetaPath() if it exists, otherwise an unambiguous legacy name
  // if that exists, otherwise MetaPath().
  QString MetaPath(const QString& image) const;
  QString ReadableMetaPath(const QString& image) const;
  bool HasMeta(const QString& image) const;
  bool HasApprovedLabel(const QString& image) const;
  // An image is unreviewed until it has an approved label (an empty .txt
  // counts), whether or not AI detections are waiting in a .meta file.
  bool IsUnreviewed(const QString& image) const;

  // Replaces the approved label with the content of the .meta file. The .txt is
  // replaced atomically first and the .meta is removed only afterwards, so at
  // every moment at least one of the two files holds the annotations. If the
  // .meta cannot be removed after a successful write the result is still
  // kPromoted (the image counts as approved; the stale .meta is harmless).
  PromoteResult PromoteMetaToApproved(const QString& image, QString* error = nullptr) const;
  // Removes the .meta file (and an unambiguous legacy .meta). Returns true when
  // a .meta file existed, whether or not it could be removed (see RemoveMeta()).
  bool DeleteMeta(const QString& image) const;
  // Like DeleteMeta(), but reports the outcome: returns false, with the reason
  // in `error`, when a .meta file is still there because it could not be
  // removed. `removed` is set to whether a file was actually removed. True
  // when there was nothing to remove.
  bool RemoveMeta(const QString& image, bool* removed = nullptr, QString* error = nullptr) const;

  // Existing files in labels/ that belong to `image` under the naming rules of
  // this class: the approved label (.txt), its backups (.txt.bak, .txt.bak.N),
  // the .meta file and an unambiguous legacy .meta (absolute paths). Files of
  // other components, such as the statistics CSV, are not included.
  QStringList ExistingLabelFiles(const QString& image) const;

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

  // Label stem collisions. Images whose base names differ only in the
  // extension ("x.png", "x.jpg") or in case ("X.PNG", "x.png", one file on a
  // case-insensitive file system) would share one label, .meta and statistics
  // file. The naming rule stays as it is (existing projects open unchanged);
  // callers refuse to create such images and refuse to save labels for them.
  //
  //
  // Case-only collisions (X.png / x.png) use separate label files on a
  // case-sensitive file system, but not once the project is copied to a
  // case-insensitive one; Qt::CaseSensitive finds only the exact-stem
  // collisions that share a file on every system.

  // Case rule of the platform's usual file system: which images share one
  // label file here.
#if defined(Q_OS_WIN)
  static constexpr Qt::CaseSensitivity kLabelFileCase = Qt::CaseInsensitive;
#else
  static constexpr Qt::CaseSensitivity kLabelFileCase = Qt::CaseSensitive;
#endif

  // Base name, case-folded for Qt::CaseInsensitive: two images collide when
  // their keys are equal.
  static QString LabelStemKey(const QString& image, Qt::CaseSensitivity cs = Qt::CaseInsensitive);
  // Groups of at least two `images` that share a stem key, each group and the
  // groups themselves in the order of `images`.
  static QList<QStringList> FindLabelStemCollisions(const QStringList& images,
                                                    Qt::CaseSensitivity cs = Qt::CaseInsensitive);
  // The entry of `images` other than `image` itself whose stem key equals the
  // key of `image`; empty when there is none.
  static QString FindLabelStemOwner(const QString& image, const QStringList& images);

 private:
  // Legacy .meta path of `image` if that file exists and belongs
  // unambiguously to `image`; empty otherwise.
  QString LegacyMetaPath(const QString& image) const;
  QString project_directory_;
};

#endif  // LABELSTORE_H
