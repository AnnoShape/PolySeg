#ifndef DATAFILEIMPORT_H
#define DATAFILEIMPORT_H

#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

#include "metadataimporter.h"
#include "projectconfig.h"

// Widget-free "Import Data as Image" (File menu): renders numeric data files (thermal TXT
// frames) as grayscale PNGs in the project and keeps a copy of the temperature source next to
// them. MainWindow only adds the file dialog, the settings dialog and the progress dialog.
namespace datafileimport
{

struct Options
{
  MetadataImporter::ImportSettings settings{};
  QString images_dir;             // receives metadata_<base>_<W>x<H>.png
  QString thermal_dir;            // receives the temperature copy; empty = do not copy the source
  CropConfig project_crop;        // applied after rendering when enabled
  bool replace_existing = false;  // false: an image already in images_dir is skipped
  // Folder-prefix naming of Add Images: the source base becomes FilePrefix(source) + base, for
  // the image and the temperature copy (an image already imported under the plain base keeps
  // that name). Without a base path the plain base is used unless another file holds it, then
  // FolderPathPrefix(source) + base. Unset: the plain file name (no project).
  std::optional<ImportPathConfig> folder_prefix;
  // A new image whose label stem (LabelStore::LabelStemKey) equals the stem of another file in
  // images_dir, e.g. metadata_t_2x2.png next to metadata_t_2x2.jpg or METADATA_T_2x2.png, is
  // refused (PS-905): both would share labels/<stem>.txt. Off without a project.
  bool refuse_label_stem_collisions = false;
};

enum class Status
{
  kImported,
  kSkipped,
  kFailed
};

struct FileResult
{
  Status status = Status::kFailed;
  QString source_path;
  QString image_path;        // the PNG (also set when skipped because it already exists)
  QString temperature_path;  // the copy of the source, empty when not copied
  QString reason;            // why the file was skipped or failed
  QString note;              // extra information (a stale copy, a copy added to a skipped file)
  QImage image;              // the saved image (null unless imported; not kept in Results())
};

// Crops `image` with the project crop. Width/height 0 mean "to the image edge". Returns false
// (and sets `error`) when the rectangle does not fit inside the image.
bool ApplyProjectCrop(const QImage& image, const CropConfig& crop, QImage* out, QString* error);

// Text of the temperature matrix restricted to the data crop of `settings` ("W H" header, then
// the original values of the cropped cells), so that the copy matches the rendered image. The
// whole input is returned unchanged when cropping is off. A file with a text header (ESRI,
// "[Settings]", see HasTextHeader) is read with edgefit; its cropped copy holds the parsed
// values (NODATA cells already filled) in the "W H" format.
bool CropDataText(const QByteArray& text, const MetadataImporter::ImportSettings& settings,
                  QByteArray* out, QString* error);

// Writes `image` as PNG through atomicfile (never leaves a truncated file).
bool SaveImageAtomically(const QImage& image, const QString& path, QString* error);

// Imports a sequence of data files with shared options. Files are processed one at a time
// (Import()), so the caller can update a progress dialog and stop between files. Two files of
// one batch never overwrite each other's image or temperature copy.
class Batch
{
 public:
  explicit Batch(Options options);

  // Settings used for the next files (per-file settings mode).
  void SetSettings(const MetadataImporter::ImportSettings& settings);
  const Options& GetOptions() const { return options_; }

  FileResult Import(const QString& source_path);

  // Records a file that was not processed (e.g. its header could not be read).
  void AddFailure(const QString& source_path, const QString& reason);

  const QVector<FileResult>& Results() const { return results_; }
  int Count(Status status) const;

  // Counts for the final message box. `not_processed` is the number of files left when the
  // user cancelled.
  QString Summary(int not_processed) const;
  // One line per skipped or failed file with the reason and one per file with a note (empty
  // when all were imported without notes).
  QString Details() const;

 private:
  FileResult ImportOne(const QString& source_path);
  // Source base used in the image and temperature copy names (with the folder prefix).
  QString SourceBase(const QString& source_path) const;
  // Who holds the image and temperature copy names of source base `base` (Import Data without
  // a base path). `copy_text` caches the expected temperature copy of `source_path`.
  enum class Occupant
  {
    kFree,        // neither the image nor the copy exists
    kSameSource,  // they hold this source (same copy content, else same image pixels)
    kOther,       // they hold another file
    kThisBatch,   // written by another file of this batch
    kError        // the source could not be read (error set)
  };
  Occupant CheckBase(const QString& source_path, const QString& base, const QImage& image,
                     int width, int height, std::optional<QByteArray>* copy_text, QString* error);
  // Without a base path: the plain source base unless another file holds it, then the whole
  // folder path base (FolderPathPrefix). Sets `base` and result->image_path; false (with
  // result->reason) when both names hold other files and Replace is off.
  bool ChooseBaseWithoutBasePath(const QImage& image, int width, int height, QString* base,
                                 FileResult* result);
  // Creates the missing temperature copy of a file whose image was skipped (Replace off).
  void AddMissingCopy(const QString& source_base, FileResult* result);
  // The file in images_dir that already owns the label file of `image_path` (another file with
  // the same label stem); empty when there is none or the check is off.
  QString LabelStemOwner(const QString& image_path);

  Options options_;
  QVector<FileResult> results_;
  QHash<QString, QString> written_by_;  // output path -> source that wrote it in this batch
  // File names in images_dir, listed once on first use and extended by this batch's images.
  std::optional<QStringList> image_dir_files_;
};

}  // namespace datafileimport

#endif  // DATAFILEIMPORT_H
