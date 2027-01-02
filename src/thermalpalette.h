#ifndef THERMALPALETTE_H
#define THERMALPALETTE_H

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QRgb>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

// Colour palettes for rendering temperatures as an image (File > Import Data as Image) and
// the check whether an image is greyscale (Selection Assistant uses grey levels as temperatures
// only for grey images).
//
// Palettes are JSON files, one palette per file (docs/thermal-data.md):
//   {
//     "name": "Body",
//     "mode": "absolute",                       // or "relative"
//     "stops": [{"temperature": 28.0, "color": "#200040"}, ...],  // "position" 0..1 if relative
//     "below": {"color": "#000000"},            // or "clamp" (default): colour under the stops
//     "above": "clamp",                         // colour over the stops
//     "min_temperature": 28.0,                  // optional cut in degrees C, uses "below"
//     "max_temperature": 45.0,                  // optional cut in degrees C, uses "above"
//     "nodata": "#000000",                      // optional colour of non-numeric cells (NaN)
//     "description": "free text"                // optional
//   }
// Relative stops are positions over the import's data range (minimum 0, maximum 1); absolute
// stops are temperatures and ignore the data range. Colours are interpolated linearly in RGB.
namespace thermalpalette
{

struct Stop
{
  double at = 0.0;  // position 0..1 (relative) or temperature in degrees C (absolute)
  QRgb color = 0;
};

struct Palette
{
  enum class Mode
  {
    kRelative,
    kAbsolute,
  };

  QString name;
  QString origin;  // "built-in", "user" or "project"
  QString path;    // file it was read from
  QString description;
  Mode mode = Mode::kRelative;
  std::vector<Stop> stops;    // at least 2, strictly increasing
  std::optional<QRgb> below;  // colour under the first stop; nullopt = clamp (first stop colour)
  std::optional<QRgb> above;  // colour over the last stop; nullopt = clamp (last stop colour)
  std::optional<double> min_temperature;  // values below are drawn like "below"
  std::optional<double> max_temperature;  // values above are drawn like "above"
  QRgb nodata = qRgb(0, 0, 0);

  // Colour of `value` (degrees C); [range_min, range_max] is the data range used by relative
  // palettes (a value at range_min is at position 0).
  QRgb Map(double value, double range_min, double range_max) const;
  // Gradient colour at stop coordinate `at` (between the first and the last stop, clamped).
  QRgb ColorAtStop(double at) const;
  // Horizontal bar of the gradient from the first to the last stop (low values left).
  QImage ColorBar(int width, int height) const;
};

// Parses one palette file. On error returns std::nullopt and sets *error to
// "<field>: <problem>" (the caller adds the file name).
std::optional<Palette> ParsePalette(const QByteArray& json, QString* error);

// The palette as the text of a palette file; ParsePalette() reads it back unchanged.
QByteArray ToJson(const Palette& palette);

// A relative palette from a picture of a colour bar: along its longer side, left or bottom = low.
// Only the middle of the bar is used, so a thin frame beside it does not matter. Without a name.
// On error (too small, or one colour) returns std::nullopt and sets *error.
std::optional<Palette> PaletteFromPicture(const QImage& picture, QString* error);

struct Source
{
  QString directory;
  QString origin;
};

// Built-in palettes (Qt resource ":/palettes"), the user's folder (UserPaletteDirectory()) and,
// with a project, <project>/palettes, in this order.
QList<Source> DefaultSources(const QString& project_dir);
// <config>/PolySeg/palettes (next to the user's PolySeg settings).
QString UserPaletteDirectory();
// <project>/palettes.
QString ProjectPaletteDirectory(const QString& project_dir);

struct Library
{
  QList<Palette> palettes;  // in source order; a later source replaces the same name
  QStringList errors;       // "<file>: <field>: <problem>" for every skipped file
  // Palette named `name` (case-insensitive), or nullptr.
  const Palette* Find(const QString& name) const;
};
// Reads every *.json file of the sources (missing folders are skipped). A palette whose name
// (case-insensitive) was already loaded replaces it, so project palettes override the user's,
// which override the built-in ones. Invalid files (also unreadable ones, files over 1 MiB and a
// second file with a name already used in the same folder) are skipped and listed in errors
// (and logged).
Library LoadPalettes(const QList<Source>& sources);

// Percentiles used by the automatic range (level/span) of an import.
constexpr double kAutoLowPercentile = 1.0;
constexpr double kAutoHighPercentile = 99.0;
struct Range
{
  double min = 0.0;
  double max = 0.0;
};
// [low, high] percentiles (0..100, nearest rank) of the finite values; std::nullopt when there
// is no finite value. min == max when the values are (nearly) constant.
std::optional<Range> PercentileRange(const std::vector<double>& values, double low_percentile,
                                     double high_percentile);

// True when every sampled pixel has R, G and B within `tolerance` of each other (JPEG noise).
// Grey formats (Grayscale8/16, Mono, Alpha8) return true without a scan; an Indexed8 image is
// grey when its colour table is. Large images are sampled on a regular grid of at most
// about `max_samples` pixels, read in place (the image is never converted, so the cost does not
// grow with its size). A null image counts as grey.
bool IsGreyImage(const QImage& image, int tolerance = 2, int max_samples = 1 << 20);

}  // namespace thermalpalette

#endif  // THERMALPALETTE_H
