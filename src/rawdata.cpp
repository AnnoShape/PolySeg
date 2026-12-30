#include "rawdata.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QSet>
#include <QTextStream>

#include <algorithm>

#include "datafileimport.h"
#include "imageextensions.h"
#include "importedimagename.h"
#include "metadataimporter.h"

namespace rawdata
{

namespace
{

// PNG text key that says from which file and settings a rendered image was made.
constexpr char kSourceKey[] = "PolySegSource";

MetadataImporter::ImportSettings RenderSettings(const RawDataConfig& config)
{
  MetadataImporter::ImportSettings settings{};
  settings.range_min = config.range_min;
  settings.range_max = config.range_max;
  settings.auto_range = config.auto_range;
  settings.out_of_range_handling = MetadataImporter::ImportSettings::CLAMP_TO_BOUNDS;
  return settings;
}

QString RenderKey(const QString& path, const RawDataConfig& config)
{
  const QFileInfo info(path);
  const QString range = config.auto_range
                            ? QStringLiteral("auto")
                            : QString("%1..%2").arg(config.range_min).arg(config.range_max);
  return QString("%1|%2|%3|%4")
      .arg(info.fileName())
      .arg(info.size())
      .arg(info.lastModified().toMSecsSinceEpoch())
      .arg(range);
}

}  // namespace

bool IsRawFile(const QString& file, const RawDataConfig& config)
{
  return imageextensions::Matches(file, config.extensions);
}

QStringList ListImages(const QString& project_directory, const ProjectConfig& config)
{
  const RawDataConfig& raw = config.GetRawDataConfig();
  const QString images_dir = project_directory + "/images";
  QStringList images;
  QSet<QString> sources;  // stems of the data files that belong to a raster image
  for (const QString& name :
       imageextensions::ListImageFiles(images_dir, config.GetImageExtensions()))
  {
    if (IsRawFile(name, raw))
      continue;
    images.append(name);
    const QString stem = QFileInfo(name).completeBaseName();
    sources.insert(stem);
    sources.insert(ImportedSourceBaseName(stem));
  }
  const QString labels_dir = QFileInfo(project_directory + "/labels").canonicalFilePath();
  if (raw.extensions.isEmpty() || QFileInfo(images_dir).canonicalFilePath() == labels_dir)
    return images;
  for (const QString& name : imageextensions::ListImageFiles(images_dir, raw.extensions))
  {
    if (!sources.contains(QFileInfo(name).completeBaseName()))
      images.append(name);
  }
  std::sort(images.begin(), images.end());
  return images;
}

QString HeaderProblem(const QString& path, const RawDataConfig& config)
{
  if (!IsRawFile(path, config))
    return {};
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return "Cannot open file: " + file.errorString();
  const QString line = QTextStream(&file).readLine();
  if (HasTextHeader(line))
    return {};
  const QStringList parts = MetadataImporter::SplitValues(line.trimmed());
  bool width_ok = false;
  bool height_ok = false;
  if (parts.size() == 2 && parts[0].toInt(&width_ok) >= 2 && parts[1].toInt(&height_ok) >= 2 &&
      width_ok && height_ok)
    return {};
  return "The first line is not \"width height\"";
}

QImage LoadImage(const QString& path, const RawDataConfig& config, QString* error)
{
  if (!IsRawFile(path, config))
  {
    QImageReader reader(path);
    const QImage image = reader.read();
    if (image.isNull())
      *error = reader.errorString();
    return image;
  }
  MetadataImporter::ImportError import_error{};
  const QImage image =
      MetadataImporter::ImportMetadataFileWithError(path, RenderSettings(config), import_error);
  if (image.isNull())
    *error = import_error.message;
  return image;
}

QSize ImageSize(const QString& path, const RawDataConfig& config)
{
  if (!IsRawFile(path, config))
    return QImageReader(path).size();
  int width = 0;
  int height = 0;
  MetadataImporter::ImportError error{};
  return MetadataImporter::ParseHeaderWithError(path, width, height, error) ? QSize(width, height)
                                                                            : QSize();
}

QString RenderedDirectory(const QString& project_directory)
{
  return project_directory + "/rendered/images";
}

QString PluginImagePath(const QString& project_directory, const QString& path,
                        const RawDataConfig& config, QString* error)
{
  if (!IsRawFile(path, config))
    return path;
  const QString directory = RenderedDirectory(project_directory);
  const QString rendered = directory + "/" + QFileInfo(path).completeBaseName() + ".png";
  const QString key = RenderKey(path, config);
  if (QFile::exists(rendered) && QImageReader(rendered).text(kSourceKey) == key)
    return rendered;
  QImage image = LoadImage(path, config, error);
  if (image.isNull())
    return {};
  if (!QDir().mkpath(directory))
  {
    *error = "Cannot create " + directory;
    return {};
  }
  image.setText(kSourceKey, key);
  return datafileimport::SaveImageAtomically(image, rendered, error) ? rendered : QString();
}

bool LinkRenderedLabels(const QString& project_directory, QString* error)
{
  const QString link = project_directory + "/rendered/labels";
  const QFileInfo info(link);
  if (info.exists() &&
      info.canonicalFilePath() == QFileInfo(project_directory + "/labels").canonicalFilePath())
    return true;
  // A relative target keeps the link valid when the project is moved
  if (!info.isSymLink() && !info.exists() && QDir().mkpath(project_directory + "/rendered") &&
      QFile::link("../labels", link) && QFileInfo::exists(link))
    return true;
  *error = QString("Cannot link %1 to the labels folder").arg(link);
  return false;
}

}  // namespace rawdata
