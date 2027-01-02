#include "rawdata.h"

#include <edgefit/temperature_file.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QProcess>
#include <QSet>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "datafileimport.h"
#include "edgeassist.h"
#include "flirimage.h"
#include "imageextensions.h"
#include "importedimagename.h"
#include "logger.h"
#include "metadataimporter.h"
#include "npyfile.h"
#include "numericpng.h"
#include "numerictiff.h"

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
  const QString key = QString("%1|%2|%3|%4")
                          .arg(info.fileName())
                          .arg(info.size())
                          .arg(info.lastModified().toMSecsSinceEpoch())
                          .arg(range);
  if (!numerictiff::HasTiffSuffix(path) && !numericpng::HasPngSuffix(path) &&
      !npyfile::HasNpySuffix(path) && !flirimage::HasJpegSuffix(path))
    return key;
  const auto exact = [](double value) { return QString::number(value, 'g', 17); };
  return QString("%1|%2..%3|%4|%5|%6")
      .arg(key, exact(config.range_min), exact(config.range_max), exact(config.scale),
           exact(config.offset),
           config.nodata ? exact(*config.nodata) + "+lowest" : QString("file"));
}

// True when the project has a text file with the temperatures of the picture. The folder of Edge
// Assist Settings is left out: it belongs to the user, not to the project.
bool HasTemperatureFile(const QString& path)
{
  const QFileInfo folder(QFileInfo(path).absolutePath());
  // With the labels in the image folder, a text file there is the label file
  const bool holds_labels =
      QFileInfo(folder.filePath() + "/../labels").canonicalFilePath() == folder.canonicalFilePath();
  const QStringList candidates = EdgeAssist::TemperatureFileCandidates(path, QString());
  return std::any_of(
      candidates.begin(), candidates.end(),
      [&](const QString& file)
      {
        return QFileInfo::exists(file) &&
               !(holds_labels && QFileInfo(file).absolutePath() == folder.filePath());
      });
}

// The header of a 16-bit PNG when the project shows its values; kOther for every other file.
numerictiff::Header PngHeader(const QString& path, const RawDataConfig& config)
{
  if (!config.png16 || !numericpng::HasPngSuffix(path))
    return {};
  const numerictiff::Header header = numericpng::ReadHeader(path);
  return header.kind == numerictiff::Kind::kOther || HasTemperatureFile(path)
             ? numerictiff::Header()
             : header;
}

// True when the content of a file with this suffix decides, not the list of extensions.
bool DecidedByContent(const QString& path, const RawDataConfig& config)
{
  return numerictiff::HasTiffSuffix(path) || (config.png16 && numericpng::HasPngSuffix(path));
}

// True when the raw data extensions list the file and the content does not say otherwise.
bool IsListedRawFile(const QString& path, const RawDataConfig& config)
{
  return imageextensions::Matches(path, config.extensions) &&
         (!DecidedByContent(path, config) || IsRawFile(path, config));
}

// Range of the display: the project's, or the percentiles used for thermal frames. When the
// percentiles coincide (a few bright spots on a constant background) the full range is used.
thermalpalette::Range DisplayRange(const std::vector<double>& values, const RawDataConfig& config)
{
  if (!config.auto_range)
    return {config.range_min, config.range_max};
  auto range = thermalpalette::PercentileRange(values, thermalpalette::kAutoLowPercentile,
                                               thermalpalette::kAutoHighPercentile);
  if (range.has_value() && !(range->min < range->max))
    range = thermalpalette::PercentileRange(values, 0.0, 100.0);
  return range.value_or(thermalpalette::Range{});
}

// About ten isolines over the display range, at a step of 1, 2 or 5 times a power of ten.
double AutoIsolineStep(const thermalpalette::Range& range)
{
  const double raw = (range.max - range.min) / 10.0;
  if (!(raw > 0.0) || !std::isfinite(raw))
    return 1.0;
  const double power = std::pow(10.0, std::floor(std::log10(raw)));
  for (const double factor : {1.0, 2.0, 5.0})
  {
    if (raw <= factor * power)
      return factor * power;
  }
  return 10.0 * power;
}

// Applies NoData, scale and offset in place: missing values become NaN.
void ApplyScale(const RawDataConfig& config, const numerictiff::Header& header,
                std::vector<float>* values)
{
  std::optional<double> nodata = config.nodata.has_value() ? config.nodata : header.nodata;
  if (nodata.has_value() && header.type == numerictiff::SampleType::kFloat32)
  {
    // Compared as float32; the text of the lowest float may round to just outside its range
    constexpr double kMax = std::numeric_limits<float>::max();
    nodata = static_cast<double>(static_cast<float>(std::clamp(*nodata, -kMax, kMax)));
  }
  // Default float32 NoData of GDAL and QGIS: never a measurement, so a NoData value of the project
  // that is meant for its other files does not turn it into one.
  constexpr float kLowest = std::numeric_limits<float>::lowest();
  constexpr float kMissing = std::numeric_limits<float>::quiet_NaN();
  const bool scaled = config.scale != 1.0 || config.offset != 0.0;
  for (float& value : *values)
  {
    const auto stored = static_cast<double>(value);
    if (!std::isfinite(value) || value == kLowest || (nodata.has_value() && stored == *nodata))
      value = kMissing;
    else if (scaled)
      value = static_cast<float>(stored * config.scale + config.offset);
    if (!std::isfinite(value))  // scaled out of the float range
      value = kMissing;
  }
}

// The picture of the values over `range`, NaN in kNoDataColor: grey, or in the colours of
// `palette`.
QImage DrawValues(const std::vector<double>& numbers, int width, int height,
                  const thermalpalette::Range& range, const RawDataConfig& config,
                  const std::optional<thermalpalette::Palette>& palette)
{
  MetadataImporter::ImportSettings settings = RenderSettings(config);
  settings.auto_range = false;
  settings.range_min = range.min;
  settings.range_max = range.max;
  settings.palette = palette;
  QImage image = MetadataImporter::RenderValues(numbers, width, height, settings);
  if (std::none_of(numbers.begin(), numbers.end(), [](double v) { return std::isnan(v); }))
    return image;
  image = image.convertToFormat(QImage::Format_RGB32);
  for (int y = 0; y < height; ++y)
  {
    auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
    const double* row = numbers.data() + static_cast<size_t>(y) * width;
    for (int x = 0; x < width; ++x)
    {
      if (std::isnan(row[x]))
        line[x] = kNoDataColor;
    }
  }
  return image;
}

// The grey picture of the values, NaN in kNoDataColor. Sets the isoline step of `pixels` and
// hands it over to `values`, which may be null.
QImage Render(std::shared_ptr<PixelValues> pixels, const RawDataConfig& config, QString* error,
              std::shared_ptr<const PixelValues>* values)
{
  if (std::all_of(pixels->values.begin(), pixels->values.end(),
                  [](float v) { return std::isnan(v); }))
  {
    *error = "Every pixel is NoData";
    return {};
  }

  const std::vector<double> numbers(pixels->values.begin(), pixels->values.end());
  const thermalpalette::Range range = DisplayRange(numbers, config);
  pixels->isoline_step = config.isoline_step > 0.0 ? config.isoline_step : AutoIsolineStep(range);
  QImage image = DrawValues(numbers, pixels->width, pixels->height, range, config, std::nullopt);
  if (values != nullptr)
    *values = std::move(pixels);
  return image;
}

// A numeric TIFF or a 16-bit PNG.
QImage LoadNumericFile(const QString& path, numerictiff::Header header, const RawDataConfig& config,
                       QString* error, std::shared_ptr<const PixelValues>* values)
{
  auto pixels = std::make_shared<PixelValues>();
  pixels->values = numerictiff::HasTiffSuffix(path) ? numerictiff::ReadValues(path, header, error)
                                                    : numericpng::ReadValues(path, &header, error);
  if (pixels->values.empty())
    return {};
  pixels->width = header.size.width();
  pixels->height = header.size.height();
  pixels->unit = config.unit;
  ApplyScale(config, header, &pixels->values);
  return Render(std::move(pixels), config, error, values);
}

QImage LoadNpy(const QString& path, const RawDataConfig& config, QString* error,
               std::shared_ptr<const PixelValues>* values)
{
  const npyfile::Header header = npyfile::ReadHeader(path);
  if (!header.problem.isEmpty())
  {
    *error = header.problem;
    return {};
  }
  auto pixels = std::make_shared<PixelValues>();
  pixels->values = npyfile::ReadValues(path, header, config.nodata, error);
  if (pixels->values.empty())
    return {};
  pixels->width = header.size.width();
  pixels->height = header.size.height();
  pixels->unit = config.unit;
  // NoData was compared with the stored numbers. As float32 an int32 or float64 number next to it
  // could be equal to it.
  RawDataConfig scale_only = config;
  scale_only.nodata.reset();
  ApplyScale(scale_only, numerictiff::Header(), &pixels->values);
  return Render(std::move(pixels), config, error, values);
}

QImage LoadFlirImage(const flirimage::Frame& frame, const RawDataConfig& config, QString* error,
                     std::shared_ptr<const PixelValues>* values)
{
  auto pixels = std::make_shared<PixelValues>();
  pixels->values = flirimage::Temperatures(frame, error);
  if (pixels->values.empty())
    return {};
  pixels->width = frame.size.width();
  pixels->height = frame.size.height();
  pixels->unit = QStringLiteral("\u00b0C");
  return Render(std::move(pixels), config, error, values);
}

// The sensor data of a FLIR JPEG when the project shows it.
std::optional<flirimage::Frame> FlirFrame(const QString& path, const RawDataConfig& config)
{
  return config.flir_jpeg ? flirimage::ReadFrame(path) : std::nullopt;
}

}  // namespace

bool IsRawFile(const QString& path, const RawDataConfig& config)
{
  if (numerictiff::HasTiffSuffix(path))
    return numerictiff::ReadHeader(path).kind != numerictiff::Kind::kOther;
  if (flirimage::HasJpegSuffix(path))
    return FlirFrame(path, config).has_value();
  if (DecidedByContent(path, config))
    return PngHeader(path, config).kind != numerictiff::Kind::kOther;
  if (npyfile::HasNpySuffix(path))
    return true;
  return imageextensions::Matches(path, config.extensions);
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
    if (IsListedRawFile(images_dir + "/" + name, raw))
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
    if (!sources.contains(QFileInfo(name).completeBaseName()) &&
        IsListedRawFile(images_dir + "/" + name, raw))
      images.append(name);
  }
  std::sort(images.begin(), images.end());
  return images;
}

QString HeaderProblem(const QString& path, const RawDataConfig& config)
{
  if (numerictiff::HasTiffSuffix(path))
    return numerictiff::ReadHeader(path).problem;
  if (DecidedByContent(path, config))
    return PngHeader(path, config).problem;
  if (npyfile::HasNpySuffix(path))
    return npyfile::ReadHeader(path).problem;
  if (flirimage::HasJpegSuffix(path) || !IsRawFile(path, config))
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

QImage LoadImage(const QString& path, const RawDataConfig& config, QString* error,
                 std::shared_ptr<const PixelValues>* values)
{
  if (values != nullptr)
    values->reset();
  if (npyfile::HasNpySuffix(path))
    return LoadNpy(path, config, error, values);
  const bool tiff = numerictiff::HasTiffSuffix(path);
  const numerictiff::Header header = tiff ? numerictiff::ReadHeader(path) : PngHeader(path, config);
  if (header.kind == numerictiff::Kind::kUnsupported)
  {
    *error = header.problem;
    return {};
  }
  if (header.kind == numerictiff::Kind::kNumeric)
    return LoadNumericFile(path, header, config, error, values);
  if (const auto frame = FlirFrame(path, config))
    return LoadFlirImage(*frame, config, error, values);
  if (tiff || !IsRawFile(path, config))
  {
    QImageReader reader(path);
    const QImage image = reader.read();
    if (image.isNull())
    {
      *error = reader.errorString();
      if (!header.description.isEmpty())
        *error += " (TIFF with " + header.description + ")";
    }
    return image;
  }
  MetadataImporter::ImportError import_error{};
  const QImage image =
      MetadataImporter::ImportMetadataFileWithError(path, RenderSettings(config), import_error);
  if (image.isNull())
    *error = import_error.message;
  return image;
}

std::shared_ptr<const PixelValues> FrameValues(const QString& path, const RawDataConfig& config)
{
  if (DecidedByContent(path, config) || npyfile::HasNpySuffix(path) ||
      flirimage::HasJpegSuffix(path) || !IsRawFile(path, config))
    return nullptr;
  std::string error;
  edgefit::TemperatureMatrix matrix =
      edgefit::LoadTemperatureFile(path.toStdString(), 0, 0, &error);
  if (!matrix.IsValid())
  {
    spdlog::warn("[RawData] {}: {}", path.toStdString(), error);
    return nullptr;
  }
  auto pixels = std::make_shared<PixelValues>();
  pixels->width = matrix.width;
  pixels->height = matrix.height;
  pixels->values = std::move(matrix.values);
  pixels->unit = QStringLiteral("\u00b0C");
  return pixels;
}

thermalpalette::Range DisplayRange(const PixelValues& values, const RawDataConfig& config)
{
  return DisplayRange(std::vector<double>(values.values.begin(), values.values.end()), config);
}

QImage ColourImage(const PixelValues& values, const thermalpalette::Range& range,
                   const thermalpalette::Palette& palette)
{
  const std::vector<double> numbers(values.values.begin(), values.values.end());
  return DrawValues(numbers, values.width, values.height, range, RawDataConfig(), palette);
}

QSize ImageSize(const QString& path, const RawDataConfig& config)
{
  if (numerictiff::HasTiffSuffix(path))
  {
    const numerictiff::Header header = numerictiff::ReadHeader(path);
    if (header.kind == numerictiff::Kind::kUnsupported)
      return {};
    return header.kind == numerictiff::Kind::kNumeric ? header.size : QImageReader(path).size();
  }
  const numerictiff::Header png = PngHeader(path, config);
  if (png.kind != numerictiff::Kind::kOther)
    return png.size;  // invalid when the file is refused
  if (npyfile::HasNpySuffix(path))
  {
    const npyfile::Header header = npyfile::ReadHeader(path);
    return header.problem.isEmpty() ? header.size : QSize();
  }
  if (const auto frame = FlirFrame(path, config))
    return frame->size;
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

namespace
{

// Makes `link` lead to the folder labels/ next to its parent folder.
bool CreateLabelsLink(const QString& project_directory, const QString& link)
{
#ifdef Q_OS_WIN
  // A junction: symbolic links need special rights, and QFile::link() makes a .lnk file that
  // training tools do not follow. Its target is absolute, so after the project was moved the
  // old junction is replaced; rmdir removes the junction, never the labels.
  if (QFileInfo(link).isJunction())
    QDir().rmdir(link);
  QProcess process;
  process.setProgram("cmd.exe");
  process.setNativeArguments(QString("/d /c mklink /J \"%1\" \"%2\"")
                                 .arg(QDir::toNativeSeparators(link),
                                      QDir::toNativeSeparators(project_directory + "/labels")));
  process.start();
  return process.waitForFinished() && process.exitStatus() == QProcess::NormalExit &&
         process.exitCode() == 0;
#else
  Q_UNUSED(project_directory);
  // A relative target keeps the link valid when the project is moved
  return QFile::link("../labels", link);
#endif
}

}  // namespace

bool LinkRenderedLabels(const QString& project_directory, QString* error)
{
  const QString link = project_directory + "/rendered/labels";
  const QFileInfo info(link);
  if (info.exists() &&
      info.canonicalFilePath() == QFileInfo(project_directory + "/labels").canonicalFilePath())
    return true;
  if (!info.isSymLink() && (!info.exists() || info.isJunction()) &&
      QDir().mkpath(project_directory + "/rendered") && CreateLabelsLink(project_directory, link) &&
      QFileInfo::exists(link))
    return true;
  *error = QString("Cannot link %1 to the labels folder").arg(link);
  return false;
}

}  // namespace rawdata
