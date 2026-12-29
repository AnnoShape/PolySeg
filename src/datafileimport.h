#ifndef DATAFILEIMPORT_H
#define DATAFILEIMPORT_H

#include <QHash>
#include <QImage>
#include <QString>
#include <QVector>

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
  QString note;              // warning for an imported file (e.g. a stale temperature copy)
  QImage image;              // the saved image (null unless imported; not kept in Results())
};

// Crops `image` with the project crop. Width/height 0 mean "to the image edge". Returns false
// (and sets `error`) when the rectangle does not fit inside the image.
bool ApplyProjectCrop(const QImage& image, const CropConfig& crop, QImage* out, QString* error);

// Text of the temperature matrix restricted to the data crop of `settings` ("W H" header, then
// the original values of the cropped cells), so that the copy matches the rendered image. The
// whole input is returned unchanged when cropping is off.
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
  // One line per skipped or failed file with the reason and one per imported file with a note
  // (empty when all were imported without notes).
  QString Details() const;

 private:
  FileResult ImportOne(const QString& source_path);

  Options options_;
  QVector<FileResult> results_;
  QHash<QString, QString> written_by_;  // output path -> source that wrote it in this batch
};

}  // namespace datafileimport

#endif  // DATAFILEIMPORT_H
