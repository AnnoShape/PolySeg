#include "thermalpalette.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "logger.h"

// PolySeg_lib is a static library: its resources are linked only when registered explicitly
// (registering the same data twice is a no-op).
static void InitPaletteResources()
{
  static const bool initialized = []()
  {
    Q_INIT_RESOURCE(resources);
    return true;
  }();
  (void)initialized;
}

namespace thermalpalette
{
namespace
{

// Palette files are a few hundred bytes; anything this large is not one
constexpr qint64 kMaxPaletteFileSize = 1024 * 1024;

// Colours read from a picture of a colour bar, and the most stops made from them
constexpr int kMaxPictureSamples = 256;
constexpr size_t kMaxPictureStops = 24;

const QSet<QString> kKeys = {
    "name",   "mode",       "stops", "below", "above", "min_temperature", "max_temperature",
    "nodata", "description"};

int Lerp(int a, int b, double f)
{
  return static_cast<int>(std::lround(a + (b - a) * f));
}

QString ColorText(QRgb color)
{
  return QColor(color).name(QColor::HexRgb).toUpper();
}

// Largest channel difference of two colours.
int ColorDistance(QRgb a, QRgb b)
{
  return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
                   std::abs(qBlue(a) - qBlue(b))});
}

// Douglas-Peucker on a gradient: the samples that are needed to stay within `tolerance`.
std::vector<Stop> Simplify(const std::vector<Stop>& samples, int tolerance)
{
  std::vector<char> keep(samples.size(), 0);
  keep.front() = 1;
  keep.back() = 1;
  std::vector<std::pair<size_t, size_t>> open{{0, samples.size() - 1}};
  while (!open.empty())
  {
    const auto [from, to] = open.back();
    open.pop_back();
    const Stop& a = samples[from];
    const Stop& b = samples[to];
    int worst = tolerance;
    size_t split = 0;
    for (size_t i = from + 1; i < to; ++i)
    {
      const double f = (samples[i].at - a.at) / (b.at - a.at);
      const QRgb line =
          qRgb(Lerp(qRed(a.color), qRed(b.color), f), Lerp(qGreen(a.color), qGreen(b.color), f),
               Lerp(qBlue(a.color), qBlue(b.color), f));
      const int distance = ColorDistance(line, samples[i].color);
      if (distance > worst)
      {
        worst = distance;
        split = i;
      }
    }
    if (split == 0)
      continue;
    keep[split] = 1;
    open.emplace_back(from, split);
    open.emplace_back(split, to);
  }
  std::vector<Stop> stops;
  for (size_t i = 0; i < samples.size(); ++i)
  {
    if (keep[i] != 0)
      stops.push_back(samples[i]);
  }
  return stops;
}

bool IsGreyRgb(int r, int g, int b, int tolerance)
{
  return std::abs(r - g) <= tolerance && std::abs(r - b) <= tolerance &&
         std::abs(g - b) <= tolerance;
}

// "#RRGGBB" -> colour; error text otherwise.
std::optional<QRgb> ParseColor(const QJsonValue& value, const QString& field, QString* error)
{
  static const QRegularExpression kHex("^#[0-9A-Fa-f]{6}$");
  if (!value.isString() || !kHex.match(value.toString()).hasMatch())
  {
    *error = field + ": expected a colour \"#RRGGBB\"";
    return std::nullopt;
  }
  const QString text = value.toString();
  return qRgb(text.mid(1, 2).toInt(nullptr, 16), text.mid(3, 2).toInt(nullptr, 16),
              text.mid(5, 2).toInt(nullptr, 16));
}

std::optional<double> ParseNumber(const QJsonValue& value, const QString& field, QString* error)
{
  if (!value.isDouble() || !std::isfinite(value.toDouble()))
  {
    *error = field + ": expected a number";
    return std::nullopt;
  }
  return value.toDouble();
}

// "below" / "above": absent or "clamp" -> no colour (edge stop); {"color": "#RRGGBB"} -> colour.
bool ParseOutside(const QJsonObject& root, const QString& field, std::optional<QRgb>* out,
                  QString* error)
{
  out->reset();
  if (!root.contains(field))
    return true;
  const QJsonValue value = root.value(field);
  if (value.isString() && value.toString() == "clamp")
    return true;
  if (value.isObject() && value.toObject().size() == 1 && value.toObject().contains("color"))
  {
    const auto color = ParseColor(value.toObject().value("color"), field + ".color", error);
    if (!color.has_value())
      return false;
    *out = color;
    return true;
  }
  *error = field + ": expected \"clamp\" or {\"color\": \"#RRGGBB\"}";
  return false;
}

}  // namespace

QRgb Palette::ColorAtStop(double at) const
{
  if (stops.empty())
    return nodata;
  if (!(at > stops.front().at))
    return stops.front().color;  // also NaN
  if (at >= stops.back().at)
    return stops.back().color;
  const auto upper = std::upper_bound(stops.begin(), stops.end(), at,
                                      [](double v, const Stop& s) { return v < s.at; });
  const Stop& b = *upper;
  const Stop& a = *(upper - 1);
  const double f = (at - a.at) / (b.at - a.at);
  return qRgb(Lerp(qRed(a.color), qRed(b.color), f), Lerp(qGreen(a.color), qGreen(b.color), f),
              Lerp(qBlue(a.color), qBlue(b.color), f));
}

QRgb Palette::Map(double value, double range_min, double range_max) const
{
  if (!std::isfinite(value) || stops.empty())
    return nodata;
  const QRgb below_color = below.value_or(stops.front().color);
  const QRgb above_color = above.value_or(stops.back().color);
  if (min_temperature.has_value() && value < *min_temperature)
    return below_color;
  if (max_temperature.has_value() && value > *max_temperature)
    return above_color;
  double at = value;
  if (mode == Mode::kRelative)
  {
    const double span = range_max - range_min;
    at = span > 0.0 ? (value - range_min) / span : 0.0;
  }
  if (at < stops.front().at)
    return below_color;
  if (at > stops.back().at)
    return above_color;
  return ColorAtStop(at);
}

QImage Palette::ColorBar(int width, int height) const
{
  if (width <= 0 || height <= 0 || stops.empty())
    return QImage();
  QImage bar(width, height, QImage::Format_RGB32);
  const double first = stops.front().at;
  const double last = stops.back().at;
  for (int x = 0; x < width; ++x)
  {
    const double f = width > 1 ? static_cast<double>(x) / (width - 1) : 0.0;
    const QRgb color = ColorAtStop(first + (last - first) * f);
    for (int y = 0; y < height; ++y)
      reinterpret_cast<QRgb*>(bar.scanLine(y))[x] = color;
  }
  return bar;
}

std::optional<Palette> ParsePalette(const QByteArray& json, QString* error)
{
  QString local_error;
  if (error == nullptr)
    error = &local_error;
  QJsonParseError parse_error;
  const QJsonDocument doc = QJsonDocument::fromJson(json, &parse_error);
  if (parse_error.error != QJsonParseError::NoError)
  {
    *error = QString("not valid JSON (%1 at offset %2)")
                 .arg(parse_error.errorString())
                 .arg(parse_error.offset);
    return std::nullopt;
  }
  if (!doc.isObject())
  {
    *error = "expected a JSON object";
    return std::nullopt;
  }
  const QJsonObject root = doc.object();
  for (auto it = root.begin(); it != root.end(); ++it)
  {
    if (!kKeys.contains(it.key()))
    {
      *error = it.key() + ": unknown key";
      return std::nullopt;
    }
  }

  Palette palette;
  palette.name = root.value("name").toString().trimmed();
  if (!root.value("name").isString() || palette.name.isEmpty())
  {
    *error = "name: expected a non-empty string";
    return std::nullopt;
  }
  if (root.contains("description"))
  {
    if (!root.value("description").isString())
    {
      *error = "description: expected a string";
      return std::nullopt;
    }
    palette.description = root.value("description").toString();
  }
  const QString mode = root.value("mode").toString();
  if (mode == "relative")
  {
    palette.mode = Palette::Mode::kRelative;
  }
  else if (mode == "absolute")
  {
    palette.mode = Palette::Mode::kAbsolute;
  }
  else
  {
    *error = "mode: expected \"relative\" or \"absolute\"";
    return std::nullopt;
  }

  const bool relative = palette.mode == Palette::Mode::kRelative;
  const QString at_key = relative ? "position" : "temperature";
  const QString other_key = relative ? "temperature" : "position";
  if (!root.value("stops").isArray() || root.value("stops").toArray().size() < 2)
  {
    *error = "stops: expected an array of at least 2 stops";
    return std::nullopt;
  }
  const QJsonArray stops = root.value("stops").toArray();
  for (int i = 0; i < stops.size(); ++i)
  {
    const QString field = QString("stops[%1]").arg(i);
    if (!stops[i].isObject())
    {
      *error = field + ": expected an object";
      return std::nullopt;
    }
    const QJsonObject stop = stops[i].toObject();
    for (auto it = stop.begin(); it != stop.end(); ++it)
    {
      if (it.key() == other_key)
      {
        *error = QString("%1.%2: not allowed in %3 mode (use \"%4\")")
                     .arg(field, other_key, mode, at_key);
        return std::nullopt;
      }
      if (it.key() != at_key && it.key() != "color")
      {
        *error = field + "." + it.key() + ": unknown key";
        return std::nullopt;
      }
    }
    const auto at = ParseNumber(stop.value(at_key), field + "." + at_key, error);
    if (!at.has_value())
      return std::nullopt;
    if (relative && (*at < 0.0 || *at > 1.0))
    {
      *error = field + ".position: must be between 0 and 1";
      return std::nullopt;
    }
    if (!palette.stops.empty() && *at <= palette.stops.back().at)
    {
      *error = field + "." + at_key + ": stops must be in strictly increasing order";
      return std::nullopt;
    }
    const auto color = ParseColor(stop.value("color"), field + ".color", error);
    if (!color.has_value())
      return std::nullopt;
    palette.stops.push_back({*at, *color});
  }

  if (!ParseOutside(root, "below", &palette.below, error) ||
      !ParseOutside(root, "above", &palette.above, error))
    return std::nullopt;
  if (root.contains("min_temperature"))
  {
    palette.min_temperature = ParseNumber(root.value("min_temperature"), "min_temperature", error);
    if (!palette.min_temperature.has_value())
      return std::nullopt;
  }
  if (root.contains("max_temperature"))
  {
    palette.max_temperature = ParseNumber(root.value("max_temperature"), "max_temperature", error);
    if (!palette.max_temperature.has_value())
      return std::nullopt;
  }
  if (palette.min_temperature.has_value() && palette.max_temperature.has_value() &&
      *palette.min_temperature >= *palette.max_temperature)
  {
    *error = "max_temperature: must be greater than min_temperature";
    return std::nullopt;
  }
  if (root.contains("nodata"))
  {
    const auto color = ParseColor(root.value("nodata"), "nodata", error);
    if (!color.has_value())
      return std::nullopt;
    palette.nodata = *color;
  }
  return palette;
}

QByteArray ToJson(const Palette& palette)
{
  const bool relative = palette.mode == Palette::Mode::kRelative;
  const auto outside = [](const std::optional<QRgb>& color)
  {
    return color.has_value() ? QJsonValue(QJsonObject{{"color", ColorText(*color)}})
                             : QJsonValue("clamp");
  };
  QJsonArray stops;
  for (const Stop& stop : palette.stops)
  {
    stops.append(QJsonObject{{relative ? "position" : "temperature", stop.at},
                             {"color", ColorText(stop.color)}});
  }
  QJsonObject root{{"name", palette.name},
                   {"mode", relative ? "relative" : "absolute"},
                   {"stops", stops},
                   {"below", outside(palette.below)},
                   {"above", outside(palette.above)},
                   {"nodata", ColorText(palette.nodata)}};
  if (!palette.description.isEmpty())
    root["description"] = palette.description;
  if (palette.min_temperature.has_value())
    root["min_temperature"] = *palette.min_temperature;
  if (palette.max_temperature.has_value())
    root["max_temperature"] = *palette.max_temperature;
  return QJsonDocument(root).toJson();
}

std::optional<Palette> PaletteFromPicture(const QImage& picture, QString* error)
{
  const bool horizontal = picture.width() >= picture.height();
  const int length = horizontal ? picture.width() : picture.height();
  const int across = horizontal ? picture.height() : picture.width();
  if (length < 2)
  {
    *error = "the picture is too small";
    return std::nullopt;
  }
  const int count = std::min(length, kMaxPictureSamples);
  const int first = across / 3;
  const int last = std::max(first + 1, across - across / 3);
  std::vector<Stop> samples;
  for (int i = 0; i < count; ++i)
  {
    const double at = static_cast<double>(i) / (count - 1);
    const int along = static_cast<int>(std::lround(at * (length - 1)));
    int red = 0;
    int green = 0;
    int blue = 0;
    for (int k = first; k < last; ++k)
    {
      const QRgb c = horizontal ? picture.pixel(along, k) : picture.pixel(k, length - 1 - along);
      red += qRed(c);
      green += qGreen(c);
      blue += qBlue(c);
    }
    const int n = last - first;
    samples.push_back({at, qRgb(red / n, green / n, blue / n)});
  }
  Palette palette;
  // The fewest stops whose gradient stays close to the picture
  for (int tolerance = 6; palette.stops.empty() || palette.stops.size() > kMaxPictureStops;
       tolerance *= 2)
    palette.stops = Simplify(samples, tolerance);
  if (std::all_of(palette.stops.begin(), palette.stops.end(),
                  [&](const Stop& s) { return s.color == palette.stops.front().color; }))
  {
    *error = "the picture has only one colour";
    return std::nullopt;
  }
  return palette;
}

QString UserPaletteDirectory()
{
  return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
         "/PolySeg/palettes";
}

QString ProjectPaletteDirectory(const QString& project_dir)
{
  return QDir(project_dir).filePath("palettes");
}

QList<Source> DefaultSources(const QString& project_dir)
{
  QList<Source> sources{{":/palettes", "built-in"}, {UserPaletteDirectory(), "user"}};
  if (!project_dir.isEmpty())
    sources.append({ProjectPaletteDirectory(project_dir), "project"});
  return sources;
}

const Palette* Library::Find(const QString& name) const
{
  for (const Palette& palette : palettes)
  {
    if (palette.name.compare(name, Qt::CaseInsensitive) == 0)
      return &palette;
  }
  return nullptr;
}

Library LoadPalettes(const QList<Source>& sources)
{
  InitPaletteResources();
  Library library;
  for (const Source& source : sources)
  {
    const QDir dir(source.directory);
    if (source.directory.isEmpty() || !dir.exists())
      continue;
    // Unreadable files are listed too: they are reported instead of silently missing
    const QStringList files = dir.entryList({"*.json"}, QDir::Files, QDir::Name);
    QStringList names_in_source;  // a name may appear once per folder
    for (const QString& file_name : files)
    {
      const QString path = dir.filePath(file_name);
      QFile file(path);
      QString error;
      std::optional<Palette> palette;
      if (!file.open(QIODevice::ReadOnly))
        error = "cannot read the file";
      else if (file.size() > kMaxPaletteFileSize)
        error = QString("file larger than %1 KiB, not a palette").arg(kMaxPaletteFileSize / 1024);
      else
        palette = ParsePalette(file.readAll(), &error);
      if (palette.has_value() && names_in_source.contains(palette->name, Qt::CaseInsensitive))
      {
        error = QString("name: \"%1\" is already used by another file in this folder")
                    .arg(palette->name);
        palette.reset();
      }
      if (!palette.has_value())
      {
        const QString message = QDir::toNativeSeparators(path) + ": " + error;
        spdlog::warn("[Palette] skipped {}", message.toStdString());
        library.errors << message;
        continue;
      }
      names_in_source << palette->name;
      palette->origin = source.origin;
      palette->path = path;
      bool replaced = false;
      for (Palette& existing : library.palettes)
      {
        if (existing.name.compare(palette->name, Qt::CaseInsensitive) == 0)
        {
          existing = *palette;
          replaced = true;
          break;
        }
      }
      if (!replaced)
        library.palettes.append(*palette);
    }
  }
  return library;
}

std::optional<Range> PercentileRange(const std::vector<double>& values, double low_percentile,
                                     double high_percentile)
{
  std::vector<double> finite;
  finite.reserve(values.size());
  for (double v : values)
  {
    if (std::isfinite(v))
      finite.push_back(v);
  }
  if (finite.empty())
    return std::nullopt;
  const auto rank = [&finite](double percentile)
  {
    const double p = std::clamp(percentile, 0.0, 100.0) / 100.0;
    return static_cast<size_t>(std::lround(p * static_cast<double>(finite.size() - 1)));
  };
  const size_t low = rank(std::min(low_percentile, high_percentile));
  const size_t high = rank(std::max(low_percentile, high_percentile));
  Range range;
  std::nth_element(finite.begin(), finite.begin() + static_cast<std::ptrdiff_t>(low), finite.end());
  range.min = finite[low];
  // Everything after `low` is >= range.min, so the high rank is found in that part
  std::nth_element(finite.begin() + static_cast<std::ptrdiff_t>(low),
                   finite.begin() + static_cast<std::ptrdiff_t>(high), finite.end());
  range.max = finite[high];
  return range;
}

bool IsGreyImage(const QImage& image, int tolerance, int max_samples)
{
  if (image.isNull())
    return true;
  switch (image.format())
  {
    case QImage::Format_Grayscale8:
    case QImage::Format_Grayscale16:
    case QImage::Format_Mono:
    case QImage::Format_MonoLSB:
    case QImage::Format_Alpha8:
      return true;
    case QImage::Format_Indexed8:
      for (QRgb c : image.colorTable())
      {
        if (!IsGreyRgb(qRed(c), qGreen(c), qBlue(c), tolerance))
          return false;
      }
      return true;
    default:
      break;
  }
  const qint64 pixels = static_cast<qint64>(image.width()) * image.height();
  const qint64 samples = std::max(1, max_samples);
  int step = std::max(1, static_cast<int>(std::sqrt(static_cast<double>(pixels) / samples)));
  while (pixels / (static_cast<qint64>(step) * step) > samples)
    ++step;
  const bool rgb32 = image.format() == QImage::Format_RGB32 ||
                     image.format() == QImage::Format_ARGB32 ||
                     image.format() == QImage::Format_ARGB32_Premultiplied;
  for (int y = 0; y < image.height(); y += step)
  {
    // 32-bit pixels are read in place; other formats pixel by pixel, never converting the
    // whole image (only the samples are read)
    const QRgb* line = rgb32 ? reinterpret_cast<const QRgb*>(image.constScanLine(y)) : nullptr;
    for (int x = 0; x < image.width(); x += step)
    {
      const QRgb c = line != nullptr ? line[x] : image.pixel(x, y);
      if (!IsGreyRgb(qRed(c), qGreen(c), qBlue(c), tolerance))
        return false;
    }
  }
  return true;
}

}  // namespace thermalpalette
