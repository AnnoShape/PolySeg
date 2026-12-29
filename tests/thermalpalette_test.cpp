#include "thermalpalette.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <limits>

#include "datafileimport.h"
#include "metadataimporter.h"

namespace
{

using thermalpalette::Library;
using thermalpalette::Palette;
using thermalpalette::ParsePalette;

const QByteArray kRelative = R"({
  "name": "Test",
  "mode": "relative",
  "stops": [{"position": 0.0, "color": "#000000"},
            {"position": 0.5, "color": "#FF0000"},
            {"position": 1.0, "color": "#FFFFFF"}]
})";

const QByteArray kAbsolute = R"({
  "name": "Cut",
  "mode": "absolute",
  "stops": [{"temperature": 30.0, "color": "#0000FF"},
            {"temperature": 40.0, "color": "#FF0000"}],
  "min_temperature": 32.0,
  "below": {"color": "#00FF00"},
  "above": {"color": "#FFFFFF"},
  "nodata": "#123456"
})";

Palette Parse(const QByteArray& json)
{
  QString error;
  const auto palette = ParsePalette(json, &error);
  EXPECT_TRUE(palette.has_value()) << error.toStdString();
  return palette.value_or(Palette{});
}

QString ParseError(const QByteArray& json)
{
  QString error;
  EXPECT_FALSE(ParsePalette(json, &error).has_value());
  return error;
}

void WriteFile(const QString& path, const QByteArray& content)
{
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write(content);
}

QByteArray Named(const QString& name, const QString& color)
{
  return QString(R"({"name": "%1", "mode": "relative",
      "stops": [{"position": 0, "color": "%2"}, {"position": 1, "color": "%2"}]})")
      .arg(name, color)
      .toUtf8();
}

MetadataImporter::ImportSettings Settings(double min, double max)
{
  MetadataImporter::ImportSettings settings{};
  settings.range_min = min;
  settings.range_max = max;
  settings.out_of_range_handling = MetadataImporter::ImportSettings::CLAMP_TO_BOUNDS;
  settings.enable_cropping = false;
  return settings;
}

// The grey level written before palettes existed (ProcessRangeValue + ConvertToGrayscale)
uint8_t OldGrey(double v, const MetadataImporter::ImportSettings& s)
{
  using S = MetadataImporter::ImportSettings;
  if (v < s.range_min)
    v = s.out_of_range_handling == S::SET_TO_MAX ? s.range_max : s.range_min;
  else if (v > s.range_max)
    v = s.out_of_range_handling == S::CLAMP_TO_BOUNDS || s.out_of_range_handling == S::SET_TO_MAX
            ? s.range_max
            : s.range_min;
  const double range = s.range_max - s.range_min;
  if (range <= 0.0)
    return 0;
  return static_cast<uint8_t>(std::clamp((v - s.range_min) / range, 0.0, 1.0) * 255);
}

TEST(ThermalPaletteTest, ParsesRelativeStopsAndInterpolates)
{
  const Palette p = Parse(kRelative);
  EXPECT_EQ(p.name, "Test");
  EXPECT_EQ(p.mode, Palette::Mode::kRelative);
  ASSERT_EQ(p.stops.size(), 3u);
  // Range 20..40: 20 -> black, 30 -> red, 40 -> white, 25 halfway black..red
  EXPECT_EQ(p.Map(20.0, 20.0, 40.0), qRgb(0, 0, 0));
  EXPECT_EQ(p.Map(30.0, 20.0, 40.0), qRgb(255, 0, 0));
  EXPECT_EQ(p.Map(40.0, 20.0, 40.0), qRgb(255, 255, 255));
  EXPECT_EQ(p.Map(25.0, 20.0, 40.0), qRgb(128, 0, 0));
  // Outside the range with the default "clamp": the edge colours
  EXPECT_EQ(p.Map(-100.0, 20.0, 40.0), qRgb(0, 0, 0));
  EXPECT_EQ(p.Map(100.0, 20.0, 40.0), qRgb(255, 255, 255));
  // Non-numeric cells use the nodata colour (default black)
  EXPECT_EQ(p.Map(std::numeric_limits<double>::quiet_NaN(), 20.0, 40.0), qRgb(0, 0, 0));
}

TEST(ThermalPaletteTest, AbsolutePaletteIgnoresRangeAndCutsLowTemperatures)
{
  const Palette p = Parse(kAbsolute);
  EXPECT_EQ(p.mode, Palette::Mode::kAbsolute);
  // The data range does not matter
  EXPECT_EQ(p.Map(35.0, 0.0, 1.0), p.Map(35.0, 30.0, 300.0));
  EXPECT_EQ(p.Map(35.0, 0.0, 1.0), qRgb(128, 0, 128));
  EXPECT_EQ(p.Map(40.0, 0.0, 1.0), qRgb(255, 0, 0));
  // 31 C is inside the stops but under min_temperature: "below" colour
  EXPECT_EQ(p.Map(31.0, 0.0, 1.0), qRgb(0, 255, 0));
  EXPECT_EQ(p.Map(29.0, 0.0, 1.0), qRgb(0, 255, 0));
  EXPECT_EQ(p.Map(41.0, 0.0, 1.0), qRgb(255, 255, 255));
  EXPECT_EQ(p.Map(std::numeric_limits<double>::infinity(), 0.0, 1.0), qRgb(0x12, 0x34, 0x56));
}

TEST(ThermalPaletteTest, InvalidFilesNameTheField)
{
  EXPECT_TRUE(ParseError("{").startsWith("not valid JSON"));
  EXPECT_EQ(ParseError("[]"), "expected a JSON object");
  EXPECT_EQ(ParseError(R"({"mode": "relative", "stops": []})"),
            "name: expected a non-empty string");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "log"})"),
            "mode: expected \"relative\" or \"absolute\"");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "relative",
                           "stops": [{"position": 0, "color": "#000000"}]})"),
            "stops: expected an array of at least 2 stops");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "relative",
                           "stops": [{"position": 0, "color": "#000000"},
                                     {"position": 1.5, "color": "#FFFFFF"}]})"),
            "stops[1].position: must be between 0 and 1");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "relative",
                           "stops": [{"position": 0.5, "color": "#000000"},
                                     {"position": 0.5, "color": "#FFFFFF"}]})"),
            "stops[1].position: stops must be in strictly increasing order");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "relative",
                           "stops": [{"position": 0, "color": "red"},
                                     {"position": 1, "color": "#FFFFFF"}]})"),
            "stops[0].color: expected a colour \"#RRGGBB\"");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "absolute",
                           "stops": [{"position": 0, "color": "#000000"},
                                     {"position": 1, "color": "#FFFFFF"}]})"),
            "stops[0].position: not allowed in absolute mode (use \"temperature\")");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "absolute", "bellow": "clamp",
                           "stops": [{"temperature": 0, "color": "#000000"},
                                     {"temperature": 1, "color": "#FFFFFF"}]})"),
            "bellow: unknown key");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "absolute", "below": "black",
                           "stops": [{"temperature": 0, "color": "#000000"},
                                     {"temperature": 1, "color": "#FFFFFF"}]})"),
            "below: expected \"clamp\" or {\"color\": \"#RRGGBB\"}");
  EXPECT_EQ(ParseError(R"({"name": "x", "mode": "absolute",
                           "min_temperature": 30, "max_temperature": 20,
                           "stops": [{"temperature": 0, "color": "#000000"},
                                     {"temperature": 1, "color": "#FFFFFF"}]})"),
            "max_temperature: must be greater than min_temperature");
}

TEST(ThermalPaletteTest, BuiltInPalettesAreValid)
{
  const Library library = thermalpalette::LoadPalettes({{":/palettes", "built-in"}});
  EXPECT_TRUE(library.errors.isEmpty()) << library.errors.join("\n").toStdString();
  for (const char* name : {"Iron", "Rainbow", "Body"})
  {
    const Palette* palette = library.Find(name);
    ASSERT_NE(palette, nullptr) << name;
    EXPECT_EQ(palette->origin, "built-in");
  }
  // Body: background under 28 C is black
  EXPECT_EQ(library.Find("body")->Map(25.0, 0.0, 0.0), qRgb(0, 0, 0));
}

TEST(ThermalPaletteTest, ProjectOverridesUserOverridesBuiltInAndBadFilesAreSkipped)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  WriteFile(dir.filePath("user/iron.json"), Named("Iron", "#010101"));
  WriteFile(dir.filePath("user/mine.json"), Named("Mine", "#020202"));
  WriteFile(dir.filePath("project/palettes/my_iron.json"), Named("IRON", "#030303"));
  WriteFile(dir.filePath("project/palettes/broken.json"), "{\"name\": \"Broken\"}");
  WriteFile(dir.filePath("project/palettes/notes.txt"), "ignored");
  // The same name twice in one folder: the first file (by name) wins, the second is reported
  WriteFile(dir.filePath("user/zz_mine_copy.json"), Named("MINE", "#040404"));

  const Library library = thermalpalette::LoadPalettes(
      {{":/palettes", "built-in"},
       {dir.filePath("user"), "user"},
       {dir.filePath("missing"), "user"},
       {thermalpalette::ProjectPaletteDirectory(dir.filePath("project")), "project"}});
  const Palette* iron = library.Find("iron");
  ASSERT_NE(iron, nullptr);
  EXPECT_EQ(iron->origin, "project");
  EXPECT_EQ(iron->stops.front().color, qRgb(3, 3, 3));
  ASSERT_NE(library.Find("Mine"), nullptr);
  EXPECT_EQ(library.Find("Mine")->origin, "user");
  EXPECT_EQ(library.Find("Rainbow")->origin, "built-in");
  EXPECT_EQ(library.Find("Broken"), nullptr);
  EXPECT_EQ(library.Find("Mine")->stops.front().color, qRgb(2, 2, 2));
  ASSERT_EQ(library.errors.size(), 2) << library.errors.join("\n").toStdString();
  EXPECT_TRUE(library.errors[0].contains("zz_mine_copy.json: name: \"MINE\" is already used"))
      << library.errors[0].toStdString();
  EXPECT_TRUE(library.errors[1].contains("broken.json: mode: expected"))
      << library.errors[1].toStdString();
  // One entry per name
  EXPECT_EQ(std::count_if(library.palettes.begin(), library.palettes.end(), [](const Palette& p)
                          { return p.name.compare("iron", Qt::CaseInsensitive) == 0; }),
            1);
}

TEST(ThermalPaletteTest, OversizedAndEmptyFilesAreReportedNotRead)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  WriteFile(dir.filePath("big.json"), QByteArray(2 * 1024 * 1024, ' '));
  WriteFile(dir.filePath("empty.json"), QByteArray());
  const Library library = thermalpalette::LoadPalettes({{dir.path(), "user"}});
  EXPECT_TRUE(library.palettes.isEmpty());
  ASSERT_EQ(library.errors.size(), 2);
  EXPECT_TRUE(library.errors[0].contains("big.json: file larger than 1024 KiB"))
      << library.errors[0].toStdString();
  EXPECT_TRUE(library.errors[1].contains("empty.json: not valid JSON"))
      << library.errors[1].toStdString();
}

TEST(ThermalPaletteTest, DefaultSourcesOrder)
{
  const auto sources = thermalpalette::DefaultSources("/data/project");
  ASSERT_EQ(sources.size(), 3);
  EXPECT_EQ(sources[0].origin, "built-in");
  EXPECT_EQ(sources[1].directory, thermalpalette::UserPaletteDirectory());
  EXPECT_EQ(sources[2].directory, QDir::cleanPath("/data/project/palettes"));
  EXPECT_EQ(thermalpalette::DefaultSources(QString()).size(), 2);
}

TEST(ThermalPaletteTest, PercentileRange)
{
  std::vector<double> values;
  for (int i = 0; i <= 100; ++i)
    values.push_back(i);
  values.push_back(std::numeric_limits<double>::quiet_NaN());
  const auto range = thermalpalette::PercentileRange(values, 1.0, 99.0);
  ASSERT_TRUE(range.has_value());
  EXPECT_DOUBLE_EQ(range->min, 1.0);
  EXPECT_DOUBLE_EQ(range->max, 99.0);
  EXPECT_FALSE(thermalpalette::PercentileRange({}, 1.0, 99.0).has_value());
  const auto flat = thermalpalette::PercentileRange({5.0, 5.0}, 1.0, 99.0);
  EXPECT_DOUBLE_EQ(flat->min, 5.0);
  EXPECT_DOUBLE_EQ(flat->max, 5.0);
}

TEST(ThermalPaletteTest, IsGreyImage)
{
  EXPECT_TRUE(thermalpalette::IsGreyImage(QImage()));
  QImage gray8(4, 4, QImage::Format_Grayscale8);
  gray8.fill(100);
  EXPECT_TRUE(thermalpalette::IsGreyImage(gray8));

  QImage rgb(64, 48, QImage::Format_RGB32);
  rgb.fill(qRgb(90, 90, 90));
  EXPECT_TRUE(thermalpalette::IsGreyImage(rgb));
  rgb.setPixel(3, 5, qRgb(91, 90, 92));  // JPEG noise stays within the tolerance
  EXPECT_TRUE(thermalpalette::IsGreyImage(rgb));
  EXPECT_FALSE(thermalpalette::IsGreyImage(rgb, 0));
  rgb.setPixel(10, 20, qRgb(200, 40, 0));
  EXPECT_FALSE(thermalpalette::IsGreyImage(rgb));
  // RGB888 is converted, indexed images are judged by their colour table
  EXPECT_FALSE(thermalpalette::IsGreyImage(rgb.convertToFormat(QImage::Format_RGB888)));
  QImage indexed(2, 2, QImage::Format_Indexed8);
  indexed.setColorTable({qRgb(0, 0, 0), qRgb(255, 255, 255)});
  indexed.fill(0);
  EXPECT_TRUE(thermalpalette::IsGreyImage(indexed));
  indexed.setColorTable({qRgb(0, 0, 0), qRgb(255, 0, 0)});
  EXPECT_FALSE(thermalpalette::IsGreyImage(indexed));

  // Large image: sampled on a grid, a palette image is still found at once
  QImage big(4000, 3000, QImage::Format_RGB32);
  big.fill(qRgb(10, 20, 200));
  EXPECT_FALSE(thermalpalette::IsGreyImage(big));
  big.fill(qRgb(7, 7, 7));
  EXPECT_TRUE(thermalpalette::IsGreyImage(big, 2, 1000));
  // Other formats are sampled without converting the image (16-bit PNG, 24-bit images)
  QImage big64(4000, 3000, QImage::Format_RGBA64);
  big64.fill(QColor(120, 120, 120));
  EXPECT_TRUE(thermalpalette::IsGreyImage(big64, 2, 1000));
  big64.fill(QColor(200, 40, 0));
  EXPECT_FALSE(thermalpalette::IsGreyImage(big64, 2, 1000));
  QImage big888(4000, 3000, QImage::Format_RGB888);
  big888.fill(QColor(30, 30, 31));
  EXPECT_TRUE(thermalpalette::IsGreyImage(big888, 2, 1000));
}

class PaletteImportTest : public ::testing::Test
{
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.isValid()); }

  QString Write(const QString& name, const QByteArray& content)
  {
    const QString path = dir_.filePath(name);
    WriteFile(path, content);
    return path;
  }

  QTemporaryDir dir_;
};

// 4 x 2 frame with values inside and outside 20..40
const QByteArray kFrame = "4 2\n10 20 25,5 30\n33.3 39.9 40 55\n";
const double kValues[] = {10, 20, 25.5, 30, 33.3, 39.9, 40, 55};

TEST_F(PaletteImportTest, NoPaletteWritesTheSameGreyBytesAsBefore)
{
  const QString path = Write("frame.txt", kFrame);
  using S = MetadataImporter::ImportSettings;
  for (auto handling : {S::CLAMP_TO_BOUNDS, S::SET_TO_ZERO, S::SET_TO_MAX})
  {
    MetadataImporter::ImportSettings settings = Settings(20.0, 40.0);
    settings.out_of_range_handling = handling;
    MetadataImporter::ImportError error;
    const QImage image = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
    ASSERT_FALSE(image.isNull()) << error.message.toStdString();
    EXPECT_EQ(image.format(), QImage::Format_Grayscale8);
    for (int i = 0; i < 8; ++i)
    {
      EXPECT_EQ(image.constScanLine(i / 4)[i % 4], OldGrey(kValues[i], settings))
          << "value " << kValues[i] << " handling " << handling;
    }
    // The path without error reporting renders the same image
    EXPECT_EQ(MetadataImporter::ImportMetadataFile(path, settings), image);
  }
}

TEST_F(PaletteImportTest, PaletteWritesColourForKnownTemperatures)
{
  const QString path = Write("frame.txt", kFrame);
  MetadataImporter::ImportSettings settings = Settings(20.0, 40.0);
  settings.palette = Parse(kRelative);
  MetadataImporter::ImportError error;
  const QImage image = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
  ASSERT_FALSE(image.isNull()) << error.message.toStdString();
  EXPECT_EQ(image.format(), QImage::Format_RGB32);
  EXPECT_EQ(image.pixel(0, 0), qRgb(0, 0, 0));        // 10: below the range, clamped
  EXPECT_EQ(image.pixel(3, 0), qRgb(255, 0, 0));      // 30: middle stop
  EXPECT_EQ(image.pixel(2, 1), qRgb(255, 255, 255));  // 40: last stop
  EXPECT_EQ(image.pixel(3, 1), qRgb(255, 255, 255));  // 55: above, clamped

  settings.palette = Parse(kAbsolute);
  const QImage cut = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
  EXPECT_EQ(cut.pixel(3, 0), qRgb(0, 255, 0));      // 30 C < min_temperature 32: below colour
  EXPECT_EQ(cut.pixel(2, 1), qRgb(255, 0, 0));      // 40 C: last stop
  EXPECT_EQ(cut.pixel(3, 1), qRgb(255, 255, 255));  // 55 C: above colour
}

TEST_F(PaletteImportTest, NonNumericCellsGetTheNodataColour)
{
  const QString path = Write("nan.txt", "2 2\nnan 35\n-inf 30\n");
  MetadataImporter::ImportSettings settings = Settings(20.0, 40.0);
  settings.palette = Parse(kAbsolute);
  MetadataImporter::ImportError error;
  const QImage image = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
  ASSERT_FALSE(image.isNull()) << error.message.toStdString();
  EXPECT_EQ(image.pixel(0, 0), qRgb(0x12, 0x34, 0x56));
  EXPECT_EQ(image.pixel(0, 1), qRgb(0x12, 0x34, 0x56));
  EXPECT_EQ(image.pixel(1, 0), qRgb(128, 0, 128));
}

TEST_F(PaletteImportTest, TextHeaderFilesUseThePaletteToo)
{
  // ESRI grid 4 x 3, 30 at (0, 0), 41 at (3, 2) (tests/data/thermal/esri_4x3.asc)
  const QString path = QString(POLYSEG_TEST_DATA_DIR) + "/thermal/esri_4x3.asc";
  MetadataImporter::ImportSettings settings = Settings(30.0, 40.0);
  MetadataImporter::ImportError error;
  const QImage grey = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
  ASSERT_FALSE(grey.isNull()) << error.message.toStdString();
  EXPECT_EQ(grey.format(), QImage::Format_Grayscale8);

  settings.palette = Parse(kAbsolute);
  const QImage colour = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
  ASSERT_FALSE(colour.isNull()) << error.message.toStdString();
  EXPECT_EQ(colour.format(), QImage::Format_RGB32);
  EXPECT_EQ(colour.pixel(0, 0), qRgb(0, 255, 0));      // 30 C < 32 C cut: below colour
  EXPECT_EQ(colour.pixel(3, 2), qRgb(255, 255, 255));  // 41 C: above colour
}

TEST_F(PaletteImportTest, AutoRangeUsesPercentilesOfTheFile)
{
  QByteArray frame = "10 10\n";
  for (int y = 0; y < 10; ++y)
  {
    QStringList row;
    for (int x = 0; x < 10; ++x)
      row << QString::number(y * 10 + x);
    frame += row.join(' ').toUtf8() + "\n";
  }
  const QString path = Write("ramp.txt", frame);
  MetadataImporter::ImportSettings settings = Settings(0.0, 1000.0);  // ignored
  settings.auto_range = true;
  MetadataImporter::ImportError error;
  const QImage grey = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
  ASSERT_FALSE(grey.isNull());
  // 1st percentile = 1, 99th = 98: 0 and 1 are black, 98 and 99 white
  EXPECT_EQ(grey.constScanLine(0)[0], 0);
  EXPECT_EQ(grey.constScanLine(0)[1], 0);
  EXPECT_EQ(grey.constScanLine(9)[8], 255);
  EXPECT_EQ(grey.constScanLine(9)[9], 255);
  EXPECT_GT(grey.constScanLine(5)[0], 100);

  settings.palette = Parse(kRelative);
  const QImage colour = MetadataImporter::ImportMetadataFileWithError(path, settings, error);
  EXPECT_EQ(colour.pixel(1, 0), qRgb(0, 0, 0));
  EXPECT_EQ(colour.pixel(8, 9), qRgb(255, 255, 255));
}

TEST_F(PaletteImportTest, BatchImportWithAProjectPaletteKeepsRawTemperatureCopy)
{
  WriteFile(dir_.filePath("project/palettes/cut.json"), kAbsolute);
  const Library library =
      thermalpalette::LoadPalettes(thermalpalette::DefaultSources(dir_.filePath("project")));
  ASSERT_NE(library.Find("Cut"), nullptr);
  EXPECT_EQ(library.Find("Cut")->origin, "project");

  const QString source = Write("src/frame.txt", kFrame);
  datafileimport::Options options;
  options.settings = Settings(20.0, 40.0);
  options.settings.palette = *library.Find("Cut");
  options.images_dir = dir_.filePath("project/images");
  options.thermal_dir = dir_.filePath("project/thermal");
  datafileimport::Batch batch(options);
  const auto result = batch.Import(source);
  ASSERT_EQ(result.status, datafileimport::Status::kImported) << result.reason.toStdString();
  const QImage saved(result.image_path);
  ASSERT_FALSE(saved.isNull());
  EXPECT_FALSE(saved.isGrayscale());
  EXPECT_EQ(saved.pixel(2, 1), qRgb(255, 0, 0));
  QFile copy(result.temperature_path);
  ASSERT_TRUE(copy.open(QIODevice::ReadOnly));
  EXPECT_EQ(copy.readAll(), kFrame);
}

}  // namespace
