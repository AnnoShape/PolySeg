#include "datafileimport.h"

#include <edgefit/temperature_file.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

#include <charconv>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "atomicfile.h"
#include "importedimagename.h"
#include "labelstore.h"

namespace datafileimport
{

namespace
{

bool ReadAll(const QString& path, QByteArray* out, QString* error)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    *error = QString("cannot read %1: %2").arg(path, file.errorString());
    return false;
  }
  *out = file.readAll();
  return true;
}

QString FileName(const QString& path)
{
  return QFileInfo(path).fileName();
}

// Temperature file that edge assist would pick up from <project>/thermal for the image of
// source base `base` (any of the extensions it searches), or an empty string.
QString ExistingTemperatureCopy(const QString& images_dir, const QString& base)
{
  const QDir thermal(QDir(images_dir).filePath(QString("../%1").arg(kImportedTemperatureDir)));
  for (const char* ext : {"txt", "TXT", "asc", "ASC"})
  {
    const QString path = QDir::cleanPath(thermal.filePath(base + "." + ext));
    if (QFileInfo::exists(path))
      return path;
  }
  return QString();
}

// Writes `data` to a hidden temporary file next to `target`. The caller renames it over the
// target once the image is saved, so a failed import never changes an existing copy.
std::unique_ptr<QTemporaryFile> StageCopy(const QString& target, const QByteArray& data,
                                          QString* error)
{
  const QFileInfo info(target);
  auto file = std::make_unique<QTemporaryFile>(
      info.absoluteDir().filePath(QString(".%1.XXXXXX").arg(info.fileName())));
  if (!file->open() || file->write(data) != data.size() || !file->flush())
  {
    *error = QString("cannot write a temporary copy of %1: %2").arg(target, file->errorString());
    return nullptr;
  }
  file->close();
  return file;
}

// Moves the staged copy over `target`, replacing an existing file in one step (QFile::rename
// refuses to overwrite). Without success the staged copy is removed.
bool CommitCopy(std::unique_ptr<QTemporaryFile> staged, const QString& target, QString* error)
{
  const QString staged_path = staged->fileName();
  staged->setAutoRemove(false);
  // QTemporaryFile::close() keeps the file open; Windows does not rename an open file.
  staged.reset();
  std::error_code ec;
  std::filesystem::rename(std::filesystem::path(staged_path.toStdWString()),
                          std::filesystem::path(target.toStdWString()), ec);
  if (ec)
  {
    *error = QString::fromStdString(ec.message());
    QFile::remove(staged_path);
    return false;
  }
  return true;
}

// CropDataText for a file with a text header or one line per image column: the matrix as edgefit
// reads it, cropped, written as "W H" and rows of values (shortest text that reads back as the same
// float).
bool CropParsedMatrix(const QByteArray& text, int x, int y, int width, int height, QByteArray* out,
                      QString* error)
{
  std::string parse_error;
  const edgefit::TemperatureMatrix matrix =
      edgefit::ParseTemperatureText(text.toStdString(), 0, 0, &parse_error);
  if (!matrix.IsValid())
  {
    *error =
        QString("cannot read the temperature matrix: %1").arg(QString::fromStdString(parse_error));
    return false;
  }
  std::vector<float> cells;
  if (!edgefit::CropTemperature(matrix, x, y, width, height, &cells))
  {
    *error = "data crop does not fit the temperature matrix";
    return false;
  }
  QByteArray result = QString("%1 %2\n").arg(width).arg(height).toUtf8();
  char buffer[32];
  for (int row = 0; row < height; ++row)
  {
    for (int col = 0; col < width; ++col)
    {
      const float value = cells[static_cast<size_t>(row) * width + col];
      const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value).ptr;
      result.append(buffer, static_cast<qsizetype>(end - buffer));
      result.append(col + 1 < width ? ' ' : '\n');
    }
  }
  *out = result;
  return true;
}

}  // namespace

bool ApplyProjectCrop(const QImage& image, const CropConfig& crop, QImage* out, QString* error)
{
  const int width = crop.width > 0 ? crop.width : image.width() - crop.x;
  const int height = crop.height > 0 ? crop.height : image.height() - crop.y;
  if (crop.x < 0 || crop.y < 0 || width <= 0 || height <= 0 || crop.x + width > image.width() ||
      crop.y + height > image.height())
  {
    *error = QString("project crop (x %1, y %2, %3 x %4) does not fit the %5 x %6 image")
                 .arg(crop.x)
                 .arg(crop.y)
                 .arg(width)
                 .arg(height)
                 .arg(image.width())
                 .arg(image.height());
    return false;
  }
  *out = image.copy(crop.x, crop.y, width, height);
  return true;
}

bool CropDataText(const QByteArray& text, const MetadataImporter::ImportSettings& settings,
                  QByteArray* out, QString* error)
{
  if (!settings.enable_cropping)
  {
    *out = text;
    return true;
  }
  const QStringList lines = QString::fromUtf8(text).split('\n');
  const int start_x = settings.crop_start_x;
  const int start_y = settings.crop_start_y;
  const int width = settings.crop_end_x - start_x;
  const int height = settings.crop_end_y - start_y;
  if (HasTextHeader(lines.first()) || (lines.size() > 1 && HoldsColumns(lines[0], lines[1])))
  {
    return CropParsedMatrix(text, start_x, start_y, width, height, out, error);
  }
  // Line 0 is the "W H" header; data row y is line y + 1.
  if (start_x < 0 || start_y < 0 || width <= 0 || height <= 0 ||
      settings.crop_end_y + 1 > lines.size())
  {
    *error = "data crop does not fit the temperature matrix";
    return false;
  }
  QByteArray result = QString("%1 %2\n").arg(width).arg(height).toUtf8();
  for (int y = start_y; y < settings.crop_end_y; ++y)
  {
    const QStringList values = MetadataImporter::SplitValues(lines[y + 1].trimmed());
    if (values.size() < settings.crop_end_x)
    {
      *error = QString("row %1 has %2 values, the data crop needs %3")
                   .arg(y + 1)
                   .arg(values.size())
                   .arg(settings.crop_end_x);
      return false;
    }
    result += values.mid(start_x, width).join(' ').toUtf8() + '\n';
  }
  *out = result;
  return true;
}

bool SaveImageAtomically(const QImage& image, const QString& path, QString* error)
{
  return atomicfile::WriteFile(
      path, [&image](QIODevice& device) { return image.save(&device, "PNG"); },
      atomicfile::Mode::kBinary, error);
}

Batch::Batch(Options options) : options_(std::move(options)) {}

void Batch::SetSettings(const MetadataImporter::ImportSettings& settings)
{
  options_.settings = settings;
}

FileResult Batch::Import(const QString& source_path)
{
  FileResult result = ImportOne(source_path);
  results_.append(result);
  results_.last().image = QImage();  // a long batch must not keep every frame in memory
  return result;
}

void Batch::AddFailure(const QString& source_path, const QString& reason)
{
  FileResult result;
  result.source_path = source_path;
  result.reason = reason;
  results_.append(result);
}

int Batch::Count(Status status) const
{
  int count = 0;
  for (const auto& result : results_)
  {
    if (result.status == status)
      ++count;
  }
  return count;
}

QString Batch::Summary(int not_processed) const
{
  QString text = QString("Imported: %1\nSkipped: %2\nFailed: %3\n")
                     .arg(Count(Status::kImported))
                     .arg(Count(Status::kSkipped))
                     .arg(Count(Status::kFailed));
  if (not_processed > 0)
  {
    text += QString("Not processed (cancelled): %1\n").arg(not_processed);
  }
  int notes = 0;
  for (const auto& result : results_)
  {
    if (!result.note.isEmpty())
      ++notes;
  }
  if (notes > 0)
  {
    text += QString("With notes (see details): %1\n").arg(notes);
  }
  return text;
}

QString Batch::Details() const
{
  QString text;
  for (const Status status : {Status::kSkipped, Status::kFailed})
  {
    QStringList lines;
    for (const auto& result : results_)
    {
      if (result.status == status)
      {
        lines << QString("  %1: %2").arg(FileName(result.source_path), result.reason);
      }
    }
    if (!lines.isEmpty())
    {
      text += QString(text.isEmpty() ? "" : "\n") +
              (status == Status::kSkipped ? "Skipped:\n" : "Failed:\n") + lines.join('\n') + '\n';
    }
  }
  QStringList notes;
  for (const auto& result : results_)
  {
    if (!result.note.isEmpty())
    {
      notes << QString("  %1: %2").arg(FileName(result.source_path), result.note);
    }
  }
  if (!notes.isEmpty())
  {
    text += QString(text.isEmpty() ? "" : "\n") + "Notes:\n" + notes.join('\n') + '\n';
  }
  return text;
}

QString Batch::SourceBase(const QString& source_path) const
{
  const QString prefix =
      options_.folder_prefix ? options_.folder_prefix->FilePrefix(source_path) : QString();
  return prefix + ImportedSourceBase(source_path);
}

void Batch::AddMissingCopy(const QString& source_base, FileResult* result)
{
  if (options_.thermal_dir.isEmpty())
    return;
  const QString target =
      QDir(options_.thermal_dir)
          .filePath(ImportedTemperatureFileName(source_base, result->source_path));
  // Any copy edge assist would use (also another extension) is left alone: without Replace
  // nothing that belongs to the existing image is changed.
  if (QFileInfo::exists(target) || written_by_.contains(target) ||
      !ExistingTemperatureCopy(options_.images_dir, source_base).isEmpty())
    return;

  QString error;
  QByteArray source_text;
  QByteArray copy_text;
  std::unique_ptr<QTemporaryFile> staged;
  if (!ReadAll(result->source_path, &source_text, &error) ||
      !CropDataText(source_text, options_.settings, &copy_text, &error))
  {
    result->note = "temperature copy not added: " + error;
    return;
  }
  if (!QDir().mkpath(options_.thermal_dir))
  {
    result->note =
        QString("temperature copy not added: cannot create %1").arg(options_.thermal_dir);
    return;
  }
  staged = StageCopy(target, copy_text, &error);
  if (!staged || !CommitCopy(std::move(staged), target, &error))
  {
    result->note = "temperature copy not added: " + error;
    return;
  }
  written_by_.insert(target, result->source_path);
  result->temperature_path = target;
  result->note = "temperature copy added";
}

Batch::Occupant Batch::CheckBase(const QString& source_path, const QString& base,
                                 const QImage& image, int width, int height,
                                 std::optional<QByteArray>* copy_text, QString* error)
{
  const QString image_path =
      QDir(options_.images_dir).filePath(ImportedImageFileName(base, width, height));
  const QString copy_path =
      options_.thermal_dir.isEmpty()
          ? QString()
          : QDir(options_.thermal_dir).filePath(ImportedTemperatureFileName(base, source_path));
  if (written_by_.contains(image_path) || (!copy_path.isEmpty() && written_by_.contains(copy_path)))
    return Occupant::kThisBatch;
  // The temperature copy holds the source values, so it identifies the source also after a
  // change of the render settings; without one the rendered pixels are compared.
  if (!copy_path.isEmpty() && QFileInfo::exists(copy_path))
  {
    if (!copy_text->has_value())
    {
      QByteArray source_text;
      QByteArray cropped_text;
      if (!ReadAll(source_path, &source_text, error) ||
          !CropDataText(source_text, options_.settings, &cropped_text, error))
        return Occupant::kError;
      *copy_text = cropped_text;
    }
    QByteArray existing;
    if (!ReadAll(copy_path, &existing, error))
      return Occupant::kError;
    return existing == **copy_text ? Occupant::kSameSource : Occupant::kOther;
  }
  if (!QFileInfo::exists(image_path))
    return Occupant::kFree;
  const QImage existing(image_path);
  return !existing.isNull() && existing.convertToFormat(image.format()) == image
             ? Occupant::kSameSource
             : Occupant::kOther;
}

bool Batch::ChooseBaseWithoutBasePath(const QImage& image, int width, int height, QString* base,
                                      FileResult* result)
{
  const QString& source_path = result->source_path;
  const QString plain = ImportedSourceBase(source_path);
  QStringList candidates{plain};
  const QString full = options_.folder_prefix->FolderPathPrefix(source_path) + plain;
  if (full != plain)
    candidates << full;

  std::optional<QByteArray> copy_text;
  QString chosen;
  Occupant last = Occupant::kFree;
  for (const QString& candidate : candidates)
  {
    last = CheckBase(source_path, candidate, image, width, height, &copy_text, &result->reason);
    if (last == Occupant::kError)
      return false;
    if (last == Occupant::kSameSource)
    {
      chosen = candidate;
      break;
    }
    if (last == Occupant::kFree && chosen.isEmpty())
      chosen = candidate;
  }
  const QDir images_dir(options_.images_dir);
  if (chosen.isEmpty())
  {
    // Every name holds another file. Replace overwrites the last one (the whole folder path
    // name); a name written by this batch is reported by ImportOne.
    chosen = candidates.last();
    if (last == Occupant::kOther && !options_.replace_existing)
    {
      QStringList names;
      for (const QString& candidate : candidates)
        names << ImportedImageFileName(candidate, width, height);
      result->image_path = images_dir.filePath(ImportedImageFileName(chosen, width, height));
      result->reason =
          QString("%1 already in the project from other files").arg(names.join(" and "));
      return false;
    }
  }
  *base = chosen;
  result->image_path = images_dir.filePath(ImportedImageFileName(chosen, width, height));
  return true;
}

QString Batch::LabelStemOwner(const QString& image_path)
{
  if (!options_.refuse_label_stem_collisions)
    return {};
  if (!image_dir_files_)
    image_dir_files_ = QDir(options_.images_dir).entryList(QDir::Files);
  // Every file, not only the listed image extensions: an extension may be listed later.
  return LabelStore::FindLabelStemOwner(FileName(image_path), *image_dir_files_);
}

FileResult Batch::ImportOne(const QString& source_path)
{
  FileResult result;
  result.source_path = source_path;

  MetadataImporter::ImportError import_error;
  QImage image =
      MetadataImporter::ImportMetadataFileWithError(source_path, options_.settings, import_error);
  if (image.isNull())
  {
    result.reason = import_error.message.simplified();
    return result;
  }

  // The name keeps the size before the project crop, as single-file import always did.
  const int name_width = image.width();
  const int name_height = image.height();
  QString base = SourceBase(source_path);
  const QDir images_dir(options_.images_dir);
  result.image_path =
      images_dir.filePath(ImportedImageFileName(base, image.width(), image.height()));
  // Images imported before the folder prefix are named after the plain source base.
  // Such an image (not written by this batch) is this file, already in the project: it keeps
  // its name and so does its temperature copy, so no second image is created.
  const QString legacy_base = ImportedSourceBase(source_path);
  if (base != legacy_base && !QFileInfo::exists(result.image_path))
  {
    const QString legacy_path =
        images_dir.filePath(ImportedImageFileName(legacy_base, image.width(), image.height()));
    if (QFileInfo::exists(legacy_path) && !written_by_.contains(legacy_path))
    {
      base = legacy_base;
      result.image_path = legacy_path;
    }
  }
  if (options_.project_crop.enabled)
  {
    // Not imported uncropped: LoadImageAtIndex would still shift the temperatures by the
    // crop offset and edge assist would read them at the wrong pixels.
    QImage cropped;
    if (!ApplyProjectCrop(image, options_.project_crop, &cropped, &result.reason))
    {
      return result;
    }
    image = cropped;
  }
  if (options_.folder_prefix && options_.folder_prefix->base_path.isEmpty() &&
      !ChooseBaseWithoutBasePath(image, name_width, name_height, &base, &result))
  {
    return result;
  }

  if (written_by_.contains(result.image_path))
  {
    result.reason =
        QString("same image name as %1 (%2)")
            .arg(FileName(written_by_.value(result.image_path)), FileName(result.image_path));
    return result;
  }
  if (QFileInfo::exists(result.image_path) && !options_.replace_existing)
  {
    result.status = Status::kSkipped;
    result.reason = QString("%1 is already in the project").arg(FileName(result.image_path));
    AddMissingCopy(base, &result);
    return result;
  }
  const QString stem_owner = LabelStemOwner(result.image_path);
  if (!stem_owner.isEmpty())
  {
    result.reason =
        QString("%1 would share its label file with %2 (same name, other extension or case)")
            .arg(FileName(result.image_path), stem_owner);
    return result;
  }

  QString temperature_path;
  std::unique_ptr<QTemporaryFile> staged_copy;  // renamed over temperature_path after the PNG
  if (!options_.thermal_dir.isEmpty())
  {
    temperature_path =
        QDir(options_.thermal_dir).filePath(ImportedTemperatureFileName(base, source_path));
    if (written_by_.contains(temperature_path))
    {
      result.reason =
          QString("same temperature file name as %1 (%2)")
              .arg(FileName(written_by_.value(temperature_path)), FileName(temperature_path));
      return result;
    }
    QByteArray source_text;
    QByteArray copy_text;
    if (!ReadAll(source_path, &source_text, &result.reason) ||
        !CropDataText(source_text, options_.settings, &copy_text, &result.reason))
    {
      return result;
    }
    const bool exists = QFileInfo::exists(temperature_path);
    QByteArray existing_text;
    if (exists && !ReadAll(temperature_path, &existing_text, &result.reason))
    {
      return result;
    }
    if (!exists || existing_text != copy_text)
    {
      if (exists && !options_.replace_existing)
      {
        result.reason = QString("%1/%2 already exists with different content")
                            .arg(kImportedTemperatureDir, FileName(temperature_path));
        return result;
      }
      if (!QDir().mkpath(options_.thermal_dir))
      {
        result.reason = QString("cannot create %1").arg(options_.thermal_dir);
        return result;
      }
      staged_copy = StageCopy(temperature_path, copy_text, &result.reason);
      if (!staged_copy)
        return result;
    }
  }
  else
  {
    const QString stale = ExistingTemperatureCopy(options_.images_dir, base);
    if (!stale.isEmpty())
    {
      result.note = QString("existing %1/%2 kept; it may not match this import")
                        .arg(kImportedTemperatureDir, FileName(stale));
    }
  }

  QString save_error;
  if (!QDir().mkpath(options_.images_dir) ||
      !SaveImageAtomically(image, result.image_path, &save_error))
  {
    // The staged copy is removed with its QTemporaryFile; an existing copy stays untouched.
    result.reason =
        save_error.isEmpty() ? QString("cannot create %1").arg(options_.images_dir) : save_error;
    return result;
  }
  QString commit_error;
  if (staged_copy && !CommitCopy(std::move(staged_copy), temperature_path, &commit_error))
  {
    result.reason =
        QString("image saved, but %1 could not be written: %2").arg(temperature_path, commit_error);
    return result;
  }

  written_by_.insert(result.image_path, source_path);
  if (image_dir_files_ && !image_dir_files_->contains(FileName(result.image_path)))
    image_dir_files_->append(FileName(result.image_path));
  if (!temperature_path.isEmpty())
  {
    written_by_.insert(temperature_path, source_path);
    result.temperature_path = temperature_path;
  }
  result.status = Status::kImported;
  result.image = image;
  return result;
}

}  // namespace datafileimport
