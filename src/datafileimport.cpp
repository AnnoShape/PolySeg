#include "datafileimport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <utility>

#include "atomicfile.h"
#include "importedimagename.h"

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

}  // namespace

bool ApplyProjectCrop(const QImage& image, const CropConfig& crop, QImage* out, QString* error)
{
  const int width = crop.width > 0 ? crop.width : image.width() - crop.x;
  const int height = crop.height > 0 ? crop.height : image.height() - crop.y;
  if (crop.x < 0 || crop.y < 0 || width <= 0 || height <= 0 ||
      crop.x + width > image.width() || crop.y + height > image.height())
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
    if (result.status == status) ++count;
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
              (status == Status::kSkipped ? "Skipped:\n" : "Failed:\n") + lines.join('\n') +
              '\n';
    }
  }
  return text;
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
  const QString base = ImportedSourceBase(source_path);
  result.image_path = QDir(options_.images_dir)
                          .filePath(ImportedImageFileName(base, image.width(), image.height()));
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

  if (written_by_.contains(result.image_path))
  {
    result.reason = QString("same image name as %1 (%2)")
                        .arg(FileName(written_by_.value(result.image_path)),
                             FileName(result.image_path));
    return result;
  }
  if (QFileInfo::exists(result.image_path) && !options_.replace_existing)
  {
    result.status = Status::kSkipped;
    result.reason = QString("%1 is already in the project").arg(FileName(result.image_path));
    return result;
  }

  QString temperature_path;
  bool temperature_created = false;
  if (!options_.thermal_dir.isEmpty())
  {
    temperature_path =
        QDir(options_.thermal_dir).filePath(ImportedTemperatureFileName(source_path));
    if (written_by_.contains(temperature_path))
    {
      result.reason = QString("same temperature file name as %1 (%2)")
                          .arg(FileName(written_by_.value(temperature_path)),
                               FileName(temperature_path));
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
      if (!QDir().mkpath(options_.thermal_dir) ||
          !atomicfile::WriteFile(temperature_path, copy_text, atomicfile::Mode::kBinary,
                                 &result.reason))
      {
        if (result.reason.isEmpty())
        {
          result.reason = QString("cannot create %1").arg(options_.thermal_dir);
        }
        return result;
      }
      temperature_created = !exists;
    }
  }

  QString save_error;
  if (!QDir().mkpath(options_.images_dir) ||
      !SaveImageAtomically(image, result.image_path, &save_error))
  {
    result.reason = save_error.isEmpty() ? QString("cannot create %1").arg(options_.images_dir)
                                         : save_error;
    if (temperature_created)
    {
      QFile::remove(temperature_path);  // do not leave a copy without its image
    }
    return result;
  }

  written_by_.insert(result.image_path, source_path);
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
