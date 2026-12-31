#include "edgeassist.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>

#include <cmath>
#include <functional>
#include <limits>
#include <memory>

#include "skiponwindows.h"

namespace
{

constexpr int kWidth = 40;
constexpr int kHeight = 30;
constexpr int kBoundaryX = 20;  // first hot column of the step images
constexpr float kCold = 22.0f;
constexpr float kHot = 32.0f;

using GrayFn = std::function<int(int x, int y)>;
using TemperatureFn = std::function<float(int x, int y)>;

QImage MakeGray(int w, int h, const GrayFn& fn)
{
  QImage image(w, h, QImage::Format_Grayscale8);
  for (int y = 0; y < h; ++y)
  {
    uchar* row = image.scanLine(y);
    for (int x = 0; x < w; ++x)
      row[x] = static_cast<uchar>(fn(x, y));
  }
  return image;
}

// Grey value that encodes the pixel position, so the fallback temperature identifies the pixel.
int PositionGray(int x, int y)
{
  return (x * 3 + y * 5) % 256;
}

float GrayFallback(int gray, double t_min, double t_max)
{
  return static_cast<float>(t_min + gray * (t_max - t_min) / 255.0);
}

// Temperature that encodes the pixel position in the matrix: 100 * y + x.
float PositionTemperature(int x, int y)
{
  return static_cast<float>(100 * y + x);
}

float StepTemperature(int x, int /*y*/)
{
  return x < kBoundaryX ? kCold : kHot;
}

bool WriteTemperature(const QString& path, int w, int h, const TemperatureFn& fn)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    return false;
  QTextStream out(&file);
  for (int y = 0; y < h; ++y)
  {
    for (int x = 0; x < w; ++x)
    {
      if (x > 0)
        out << ' ';
      out << fn(x, y);
    }
    out << '\n';
  }
  return true;
}

bool WriteText(const QString& path, const QByteArray& text)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
    return false;
  return file.write(text) == text.size();
}

// Number of pixels with non-zero alpha.
int OpaquePixels(const QImage& image, const QRect& area)
{
  int count = 0;
  for (int y = area.top(); y <= area.bottom(); ++y)
    for (int x = area.left(); x <= area.right(); ++x)
      if (qAlpha(image.pixel(x, y)) > 0)
        ++count;
  return count;
}

int OpaquePixels(const QImage& image)
{
  return OpaquePixels(image, image.rect());
}

class EdgeAssistTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    settings_ = EdgeAssistSettings{};
    assist_.SetSettings(settings_);
  }

  QString Path(const QString& name) const { return dir_.filePath(name); }

  // Saves a grey image as <name>.png and returns its path.
  QString SaveImage(const QString& name, const QImage& image) const
  {
    const QString path = Path(name + ".png");
    EXPECT_TRUE(image.save(path));
    return path;
  }

  QImage PositionImage() const { return MakeGray(kWidth, kHeight, PositionGray); }

  QTemporaryDir dir_;
  EdgeAssistSettings settings_;
  EdgeAssist assist_;
};

// --- Temperature lookup ---------------------------------------------------------------------

TEST_F(EdgeAssistTest, NoImage)
{
  EXPECT_FALSE(assist_.HasImage());
  EXPECT_FALSE(assist_.EnsureField());
  EXPECT_FALSE(assist_.TemperatureAt(QPoint(0, 0)).has_value());
  EXPECT_EQ(assist_.FieldSourceDescription(), "no image");
  EXPECT_TRUE(assist_.IsothermOverlay(1.0f).isNull());
  EXPECT_TRUE(assist_.RenderIsotherms(QRect(0, 0, 10, 10), 1.0f).isNull());
}

TEST_F(EdgeAssistTest, MatchingTemperatureFileIsUsed)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, PositionTemperature));

  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.HasImage());
  ASSERT_TRUE(assist_.EnsureField());

  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_EQ(assist_.TemperatureFilePath(), QDir::cleanPath(Path("frame.txt")));
  EXPECT_EQ(assist_.FieldSourceDescription(), "temperature: frame.txt");
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(0, 0)), 0.0f);
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), 307.0f);
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(kWidth - 1, kHeight - 1)),
                  PositionTemperature(kWidth - 1, kHeight - 1));
  EXPECT_EQ(assist_.Field().width, kWidth);
  EXPECT_EQ(assist_.Field().height, kHeight);
}

TEST_F(EdgeAssistTest, TemperatureAtOutsideImageIsEmpty)
{
  const QString image_path = SaveImage("frame", PositionImage());
  assist_.SetImage(QImage(image_path), image_path);
  EXPECT_FALSE(assist_.TemperatureAt(QPoint(-1, 0)).has_value());
  EXPECT_FALSE(assist_.TemperatureAt(QPoint(0, -1)).has_value());
  EXPECT_FALSE(assist_.TemperatureAt(QPoint(kWidth, 0)).has_value());
  EXPECT_FALSE(assist_.TemperatureAt(QPoint(0, kHeight)).has_value());
  EXPECT_TRUE(assist_.TemperatureAt(QPoint(kWidth - 1, kHeight - 1)).has_value());
}

TEST_F(EdgeAssistTest, MissingTemperatureFileFallsBackToGrey)
{
  const QString image_path = SaveImage("frame", PositionImage());
  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());

  EXPECT_FALSE(assist_.UsesTemperatureFile());
  EXPECT_TRUE(assist_.TemperatureFilePath().isEmpty());
  EXPECT_EQ(assist_.FieldSourceDescription(), "grey levels (10..35 C)");
  for (const QPoint p : {QPoint(0, 0), QPoint(7, 3), QPoint(kWidth - 1, kHeight - 1)})
  {
    EXPECT_FLOAT_EQ(*assist_.TemperatureAt(p), GrayFallback(PositionGray(p.x(), p.y()), 10.0, 35.0))
        << p.x() << "," << p.y();
  }
}

TEST_F(EdgeAssistTest, ImageWithoutSourcePathUsesGrey)
{
  assist_.SetImage(PositionImage(), QString());
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_FALSE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(4, 2)),
                  GrayFallback(PositionGray(4, 2), 10.0, 35.0));
}

TEST_F(EdgeAssistTest, ColourImageIsConvertedToGrey)
{
  QImage colour(kWidth, kHeight, QImage::Format_RGB32);
  colour.fill(QColor(128, 128, 128));
  assist_.SetImage(colour, QString());
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(5, 5)), GrayFallback(128, 10.0, 35.0));
}

// Luminance of a palette image does not follow the temperature: no grey fallback, no field
TEST_F(EdgeAssistTest, ColourImageWithoutTemperatureFileHasNoTemperatures)
{
  QImage colour(kWidth, kHeight, QImage::Format_RGB32);
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      colour.setPixel(x, y, qRgb(x * 10 % 256, 0, 255 - y));
  const QString image_path = SaveImage("palette", colour);
  assist_.SetImage(QImage(image_path), image_path);

  EXPECT_FALSE(assist_.IsGreyImage());
  EXPECT_FALSE(assist_.EnsureField());
  EXPECT_FALSE(assist_.TemperatureAt(QPoint(5, 5)).has_value());
  EXPECT_EQ(assist_.Source(), EdgeAssist::TemperatureSource::kNone);
  EXPECT_TRUE(assist_.FallbackReason().startsWith("colour image without a temperature file"))
      << assist_.FallbackReason().toStdString();
  EXPECT_EQ(assist_.FieldSourceDescription(), "none (colour image without a temperature file)");
  EXPECT_FALSE(assist_.PolygonStats({}).has_value());
  // Snap and livewire leave the input unchanged
  EXPECT_EQ(assist_.Snap(QPointF(3.5, 2.5), std::nullopt), QPointF(3.5, 2.5));
  EXPECT_EQ(assist_.LiveWire(QPointF(1, 1), QPointF(9, 9)).size(), 2);
}

TEST_F(EdgeAssistTest, ColourImageWithTemperatureFileUsesTheFile)
{
  QImage colour(kWidth, kHeight, QImage::Format_RGB32);
  colour.fill(qRgb(200, 40, 0));
  const QString image_path = SaveImage("frame", colour);
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, PositionTemperature));
  assist_.SetImage(QImage(image_path), image_path);

  EXPECT_FALSE(assist_.IsGreyImage());
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), 307.0f);
}

TEST_F(EdgeAssistTest, SizeMismatchWithoutCropFallsBackToGrey)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth + 4, kHeight + 3, PositionTemperature));

  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_FALSE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)),
                  GrayFallback(PositionGray(7, 3), 10.0, 35.0));
}

TEST_F(EdgeAssistTest, SizeMismatchWithCropOffsetCutsMatrix)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth + 4, kHeight + 3, PositionTemperature));

  assist_.SetImage(QImage(image_path), image_path, QPoint(3, 2));
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  // Image pixel (x, y) is matrix pixel (x + 3, y + 2).
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(0, 0)), PositionTemperature(3, 2));
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(10, 5));
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(kWidth - 1, kHeight - 1)),
                  PositionTemperature(kWidth + 2, kHeight + 1));
}

TEST_F(EdgeAssistTest, CropOffsetAtMatrixCornerIsAccepted)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth + 4, kHeight + 3, PositionTemperature));

  // The image ends exactly at the bottom-right corner of the matrix.
  assist_.SetImage(QImage(image_path), image_path, QPoint(4, 3));
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(kWidth - 1, kHeight - 1)),
                  PositionTemperature(kWidth + 3, kHeight + 2));
}

TEST_F(EdgeAssistTest, CropOffsetOutsideMatrixFallsBackToGrey)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth + 4, kHeight + 3, PositionTemperature));

  for (const QPoint offset : {QPoint(5, 0), QPoint(0, 4), QPoint(-1, 0), QPoint(0, -1)})
  {
    assist_.SetImage(QImage(image_path), image_path, offset);
    ASSERT_TRUE(assist_.EnsureField());
    EXPECT_FALSE(assist_.UsesTemperatureFile()) << offset.x() << "," << offset.y();
    EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)),
                    GrayFallback(PositionGray(7, 3), 10.0, 35.0));
  }
}

TEST_F(EdgeAssistTest, CropOffsetIsIgnoredForMatchingMatrix)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, PositionTemperature));

  assist_.SetImage(QImage(image_path), image_path, QPoint(3, 2));
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(7, 3));
}

TEST_F(EdgeAssistTest, CropFromMatrixOneColumnWider)
{
  // A matrix exactly one column wider than the image must not be mistaken for a matrix with a
  // leading row-index column.
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth + 1, kHeight + 1, PositionTemperature));

  assist_.SetImage(QImage(image_path), image_path, QPoint(1, 1));
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(0, 0)), PositionTemperature(1, 1));
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(8, 4));
}

TEST_F(EdgeAssistTest, UnparsableFileIsSkippedForNextCandidate)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteText(Path("frame.txt"), "not a temperature matrix\n"));
  ASSERT_TRUE(WriteTemperature(Path("frame.asc"), kWidth, kHeight, PositionTemperature));

  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_EQ(assist_.TemperatureFilePath(), QDir::cleanPath(Path("frame.asc")));
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(7, 3));
}

TEST_F(EdgeAssistTest, MismatchedFileIsSkippedForNextCandidate)
{
  // images/frame.txt has the wrong size, ../thermal/frame.txt matches.
  ASSERT_TRUE(QDir().mkpath(dir_.filePath("thermal")));
  ASSERT_TRUE(QDir().mkpath(dir_.filePath("images")));
  const QString nested_image = dir_.filePath("images/frame.png");
  ASSERT_TRUE(PositionImage().save(nested_image));
  ASSERT_TRUE(WriteTemperature(dir_.filePath("images/frame.txt"), 5, 5, PositionTemperature));
  ASSERT_TRUE(
      WriteTemperature(dir_.filePath("thermal/frame.txt"), kWidth, kHeight, PositionTemperature));

  assist_.SetImage(QImage(nested_image), nested_image);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_EQ(assist_.TemperatureFilePath(), QDir::cleanPath(dir_.filePath("thermal/frame.txt")));
}

TEST_F(EdgeAssistTest, ExtraTemperatureDirectoryIsSearchedLast)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, PositionTemperature));
  ASSERT_TRUE(QDir().mkpath(Path("extra")));
  ASSERT_TRUE(WriteTemperature(Path("extra/frame.txt"), kWidth, kHeight,
                               [](int x, int y) { return PositionTemperature(x, y) + 0.5f; }));

  settings_.temperature_dir = Path("extra");
  assist_.SetSettings(settings_);
  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());
  // A file next to the image wins over the extra directory.
  EXPECT_EQ(assist_.TemperatureFilePath(), QDir::cleanPath(Path("frame.txt")));
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(7, 3));

  // Without it, the extra directory is used.
  ASSERT_TRUE(QFile::remove(Path("frame.txt")));
  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_EQ(assist_.TemperatureFilePath(), QDir::cleanPath(Path("extra/frame.txt")));
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(7, 3) + 0.5f);
}

TEST_F(EdgeAssistTest, ImportedImageNameFindsOriginalTemperatureFile)
{
  const QString image_path = SaveImage("metadata_frame_40x30", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, PositionTemperature));

  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_EQ(assist_.TemperatureFilePath(), QDir::cleanPath(Path("frame.txt")));
}

TEST_F(EdgeAssistTest, TemperatureFileCandidates)
{
  SKIP_ON_WINDOWS("uses absolute paths without a drive");
  EXPECT_TRUE(EdgeAssist::TemperatureFileCandidates(QString(), "/extra").isEmpty());

  const QStringList plain = EdgeAssist::TemperatureFileCandidates("/data/img/a.png", QString());
  ASSERT_EQ(plain.size(), 12);  // 3 directories x 4 extensions
  EXPECT_EQ(plain[0], "/data/img/a.txt");
  EXPECT_EQ(plain[1], "/data/img/a.TXT");
  EXPECT_EQ(plain[2], "/data/img/a.asc");
  EXPECT_EQ(plain[3], "/data/img/a.ASC");
  EXPECT_EQ(plain[4], "/data/thermal/a.txt");
  EXPECT_EQ(plain[8], "/data/temperature/a.txt");

  const QStringList extra = EdgeAssist::TemperatureFileCandidates("/data/img/a.png", "/extra");
  ASSERT_EQ(extra.size(), 16);
  EXPECT_EQ(extra[0], "/data/img/a.txt");
  EXPECT_EQ(extra[12], "/extra/a.txt");  // the extra directory comes last

  const QStringList imported =
      EdgeAssist::TemperatureFileCandidates("/data/img/metadata_cam_1_320x240.png", QString());
  ASSERT_EQ(imported.size(), 24);  // two base names per directory
  EXPECT_EQ(imported[0], "/data/img/metadata_cam_1_320x240.txt");
  EXPECT_EQ(imported[4], "/data/img/cam_1.txt");
}

// --- Settings invalidation ------------------------------------------------------------------

TEST_F(EdgeAssistTest, GreyMappingChangeInvalidatesCachedTemperatures)
{
  const QString image_path = SaveImage("frame", PositionImage());
  assist_.SetImage(QImage(image_path), image_path);
  const float before = *assist_.TemperatureAt(QPoint(7, 3));
  EXPECT_FLOAT_EQ(before, GrayFallback(PositionGray(7, 3), 10.0, 35.0));

  settings_.gray_t_min = 0.0;
  settings_.gray_t_max = 255.0;
  assist_.SetSettings(settings_);
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), static_cast<float>(PositionGray(7, 3)));
  EXPECT_EQ(assist_.FieldSourceDescription(), "grey levels (0..255 C)");

  settings_.gray_t_max = 127.5;
  assist_.SetSettings(settings_);
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), 0.5f * PositionGray(7, 3));
}

TEST_F(EdgeAssistTest, GreyMappingChangeKeepsTemperatureFile)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, PositionTemperature));
  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());

  settings_.gray_t_min = -50.0;
  assist_.SetSettings(settings_);
  EXPECT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(7, 3));
}

TEST_F(EdgeAssistTest, TemperatureDirectoryChangeReloadsTemperatures)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(QDir().mkpath(Path("extra")));
  ASSERT_TRUE(WriteTemperature(Path("extra/frame.txt"), kWidth, kHeight, PositionTemperature));
  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_FALSE(assist_.UsesTemperatureFile());

  settings_.temperature_dir = Path("extra");
  assist_.SetSettings(settings_);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_TRUE(assist_.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(7, 3)), PositionTemperature(7, 3));
}

TEST_F(EdgeAssistTest, SmoothingChangeRebuildsField)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, StepTemperature));
  settings_.smoothing_sigma = 0.0;
  assist_.SetSettings(settings_);
  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());
  const size_t next_to_edge = static_cast<size_t>(10) * kWidth + kBoundaryX - 1;
  EXPECT_FLOAT_EQ(assist_.Field().value[next_to_edge], kCold);

  settings_.smoothing_sigma = 2.0;
  assist_.SetSettings(settings_);
  ASSERT_TRUE(assist_.EnsureField());
  EXPECT_GT(assist_.Field().value[next_to_edge], kCold + 0.5f);
  // The raw temperature is not smoothed.
  EXPECT_FLOAT_EQ(*assist_.TemperatureAt(QPoint(kBoundaryX - 1, 10)), kCold);
}

TEST_F(EdgeAssistTest, NullImageDropsPreviousImage)
{
  const QString image_path = SaveImage("frame", PositionImage());
  ASSERT_TRUE(WriteTemperature(Path("frame.txt"), kWidth, kHeight, PositionTemperature));
  assist_.SetImage(QImage(image_path), image_path);
  ASSERT_TRUE(assist_.EnsureField());

  assist_.SetImage(QImage(), QString());
  EXPECT_FALSE(assist_.HasImage());
  EXPECT_FALSE(assist_.UsesTemperatureFile());
  EXPECT_TRUE(assist_.TemperatureFilePath().isEmpty());
  EXPECT_FALSE(assist_.EnsureField());
  EXPECT_EQ(assist_.FieldSourceDescription(), "no image");
}

// --- Isotherm rendering ---------------------------------------------------------------------

class EdgeAssistIsothermTest : public EdgeAssistTest
{
 protected:
  void SetUp() override
  {
    EdgeAssistTest::SetUp();
    const QString image_path = SaveImage("step", PositionImage());
    ASSERT_TRUE(WriteTemperature(Path("step.txt"), kWidth, kHeight, StepTemperature));
    settings_.isotherm_step = 1.0;
    settings_.scale_with_image = false;  // pixel parameters as given, not scaled to 40 px
    assist_.SetSettings(settings_);
    assist_.SetImage(QImage(image_path), image_path);
    ASSERT_TRUE(assist_.EnsureField());
    ASSERT_TRUE(assist_.UsesTemperatureFile());
  }
};

TEST_F(EdgeAssistIsothermTest, RenderFullImageAtScale)
{
  const QImage image = assist_.RenderIsotherms(QRect(0, 0, kWidth, kHeight), 2.0f);
  ASSERT_FALSE(image.isNull());
  EXPECT_EQ(image.size(), QSize(2 * kWidth, 2 * kHeight));
  // Isotherms run along the temperature step only.
  const int boundary = 2 * kBoundaryX;
  EXPECT_GT(OpaquePixels(image, QRect(boundary - 8, 0, 16, image.height())), 0);
  EXPECT_EQ(OpaquePixels(image, QRect(0, 0, boundary - 12, image.height())), 0);
  EXPECT_EQ(
      OpaquePixels(image, QRect(boundary + 12, 0, image.width() - boundary - 12, image.height())),
      0);
}

TEST_F(EdgeAssistIsothermTest, RenderRoiIsTranslatedAndScaled)
{
  const QRect roi(kBoundaryX - 6, 5, 12, 10);
  const QImage image = assist_.RenderIsotherms(roi, 3.0f);
  ASSERT_FALSE(image.isNull());
  EXPECT_EQ(image.size(), QSize(36, 30));
  // The step lies in the middle of the ROI: (kBoundaryX - roi.x()) * 3 = 18.
  EXPECT_GT(OpaquePixels(image, QRect(12, 0, 12, image.height())), 0);
  EXPECT_EQ(OpaquePixels(image, QRect(0, 0, 6, image.height())), 0);
  EXPECT_EQ(OpaquePixels(image, QRect(30, 0, 6, image.height())), 0);
}

TEST_F(EdgeAssistIsothermTest, RenderRoiWithoutIsothermsIsTransparent)
{
  const QImage image = assist_.RenderIsotherms(QRect(0, 0, 10, kHeight), 1.5f);
  ASSERT_FALSE(image.isNull());
  EXPECT_EQ(image.size(), QSize(15, 45));
  EXPECT_EQ(OpaquePixels(image), 0);
}

TEST_F(EdgeAssistIsothermTest, RenderRoiIsClippedToImage)
{
  const QImage image = assist_.RenderIsotherms(QRect(30, 20, 50, 50), 2.0f);
  EXPECT_EQ(image.size(), QSize(2 * (kWidth - 30), 2 * (kHeight - 20)));

  EXPECT_TRUE(assist_.RenderIsotherms(QRect(kWidth + 5, 0, 10, 10), 1.0f).isNull());
}

TEST_F(EdgeAssistIsothermTest, RenderWithZeroScaleIsEmpty)
{
  EXPECT_TRUE(assist_.RenderIsotherms(QRect(0, 0, kWidth, kHeight), 0.0f).isNull());
}

TEST_F(EdgeAssistIsothermTest, BoldIsothermsUseSecondColour)
{
  auto has_colour = [](const QImage& image, int red_min, int blue_max)
  {
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x)
      {
        const QColor c = QColor::fromRgba(image.pixel(x, y));
        if (c.alpha() == 255 && c.red() >= red_min && c.blue() <= blue_max)
          return true;
      }
    return false;
  };
  settings_.bold_every = 1;  // every isotherm bold (orange)
  assist_.SetSettings(settings_);
  EXPECT_TRUE(has_colour(assist_.RenderIsotherms(QRect(0, 0, kWidth, kHeight), 4.0f), 200, 50));

  settings_.bold_every = 1000;  // only level 0 bold; the step from 22 to 32 C never hits it
  assist_.SetSettings(settings_);
  EXPECT_FALSE(has_colour(assist_.RenderIsotherms(QRect(0, 0, kWidth, kHeight), 4.0f), 200, 50));
}

TEST_F(EdgeAssistIsothermTest, OverlayIsCachedPerScale)
{
  const QImage& first = assist_.IsothermOverlay(2.0f);
  ASSERT_FALSE(first.isNull());
  EXPECT_EQ(first.size(), QSize(2 * kWidth, 2 * kHeight));
  const qint64 key = first.cacheKey();
  EXPECT_EQ(assist_.IsothermOverlay(2.0f).cacheKey(), key);

  const QImage& second = assist_.IsothermOverlay(0.5f);
  EXPECT_EQ(second.size(), QSize(kWidth / 2, kHeight / 2));

  // A new isotherm step invalidates the cached overlay.
  const qint64 half_key = assist_.IsothermOverlay(0.5f).cacheKey();
  settings_.isotherm_step = 2.0;
  assist_.SetSettings(settings_);
  EXPECT_NE(assist_.IsothermOverlay(0.5f).cacheKey(), half_key);
}

TEST_F(EdgeAssistIsothermTest, OverlayRespectsSizeLimit)
{
  const int max_long_side = 60;
  const float scale = EdgeAssist::OverlayRenderScale(QSize(kWidth, kHeight), 8.0f, max_long_side);
  const QImage& overlay = assist_.IsothermOverlay(scale);
  EXPECT_EQ(overlay.width(), max_long_side);
  EXPECT_LE(overlay.height(), max_long_side);
}

TEST(EdgeAssistOverlayScaleTest, ZoomBelowLimitIsKept)
{
  EXPECT_FLOAT_EQ(EdgeAssist::OverlayRenderScale(QSize(320, 240), 2.0f, 4096), 2.0f);
  EXPECT_FLOAT_EQ(EdgeAssist::OverlayRenderScale(QSize(320, 240), 0.25f, 4096), 0.25f);
}

TEST(EdgeAssistOverlayScaleTest, ZoomIsCappedByLongSide)
{
  // 320 * 16 = 5120 > 4096: capped to 4096 / 320.
  EXPECT_FLOAT_EQ(EdgeAssist::OverlayRenderScale(QSize(320, 240), 16.0f, 4096), 12.8f);
  // Portrait image: the height is the long side.
  EXPECT_FLOAT_EQ(EdgeAssist::OverlayRenderScale(QSize(1000, 8192), 1.0f, 4096), 0.5f);
}

TEST(EdgeAssistOverlayScaleTest, EmptyImageKeepsZoom)
{
  EXPECT_FLOAT_EQ(EdgeAssist::OverlayRenderScale(QSize(0, 0), 3.0f, 4096), 3.0f);
}

// --- Pixel parameters and edge tools ----------------------------------------------------------

TEST(EdgeAssistSettingsTest, PixelScale)
{
  EdgeAssistSettings s;
  EXPECT_DOUBLE_EQ(s.PixelScale(320), 1.0);
  EXPECT_DOUBLE_EQ(s.PixelScale(640), 2.0);
  EXPECT_DOUBLE_EQ(s.PixelScale(0), 1.0);
  s.reference_width = 0;
  EXPECT_DOUBLE_EQ(s.PixelScale(640), 1.0);
  s.reference_width = 320;
  s.scale_with_image = false;
  EXPECT_DOUBLE_EQ(s.PixelScale(640), 1.0);
}

TEST(EdgeAssistSettingsTest, SaveLoadRoundTrip)
{
  EdgeAssistSettings s;
  s.isotherm_step = 0.25;
  s.bold_every = 3;
  s.opacity = 0.4;
  s.smoothing_sigma = 1.5;
  s.gray_t_min = 5.0;
  s.gray_t_max = 40.0;
  s.temperature_dir = "/tmp/thermal";
  s.snap_radius = 6.0;
  s.livewire_epsilon = 0.1;
  s.livewire_length_penalty = 0.2;
  s.livewire_margin = 12.0;
  s.simplify_tolerance = 0.75;
  s.fit_max_offset = 8.0;
  s.scale_with_image = false;
  s.reference_width = 640;
  s.Save();

  const EdgeAssistSettings loaded = EdgeAssistSettings::Load();
  EXPECT_DOUBLE_EQ(loaded.isotherm_step, 0.25);
  EXPECT_EQ(loaded.bold_every, 3);
  EXPECT_DOUBLE_EQ(loaded.opacity, 0.4);
  EXPECT_DOUBLE_EQ(loaded.smoothing_sigma, 1.5);
  EXPECT_DOUBLE_EQ(loaded.gray_t_min, 5.0);
  EXPECT_DOUBLE_EQ(loaded.gray_t_max, 40.0);
  EXPECT_EQ(loaded.temperature_dir, "/tmp/thermal");
  EXPECT_DOUBLE_EQ(loaded.snap_radius, 6.0);
  EXPECT_DOUBLE_EQ(loaded.livewire_epsilon, 0.1);
  EXPECT_DOUBLE_EQ(loaded.livewire_length_penalty, 0.2);
  EXPECT_DOUBLE_EQ(loaded.livewire_margin, 12.0);
  EXPECT_DOUBLE_EQ(loaded.simplify_tolerance, 0.75);
  EXPECT_DOUBLE_EQ(loaded.fit_max_offset, 8.0);
  EXPECT_FALSE(loaded.scale_with_image);
  EXPECT_EQ(loaded.reference_width, 640);

  QSettings("PolySeg", "PolySeg").remove("EdgeAssist");
}

TEST_F(EdgeAssistTest, PixelParametersScaleWithImageWidth)
{
  settings_.snap_radius = 4.0;
  settings_.livewire_margin = 10.0;
  settings_.fit_max_offset = 6.0;
  settings_.smoothing_sigma = 1.0;
  settings_.reference_width = 20;
  assist_.SetSettings(settings_);
  assist_.SetImage(PositionImage(), QString());  // 40 px wide: factor 2
  EXPECT_FLOAT_EQ(assist_.SnapRadius(), 8.0f);
  EXPECT_FLOAT_EQ(assist_.LiveWireMargin(), 20.0f);
  EXPECT_FLOAT_EQ(assist_.FitMaxOffset(), 12.0f);
  EXPECT_FLOAT_EQ(assist_.SmoothingSigma(), 2.0f);

  settings_.reference_width = 4000;  // tiny factor: lower bounds apply
  assist_.SetSettings(settings_);
  EXPECT_FLOAT_EQ(assist_.SnapRadius(), 1.0f);
  EXPECT_FLOAT_EQ(assist_.LiveWireMargin(), 2.0f);
  EXPECT_FLOAT_EQ(assist_.FitMaxOffset(), 1.0f);
  EXPECT_FLOAT_EQ(assist_.SmoothingSigma(), 0.5f);

  settings_.smoothing_sigma = 0.0;
  assist_.SetSettings(settings_);
  EXPECT_FLOAT_EQ(assist_.SmoothingSigma(), 0.0f);
}

TEST_F(EdgeAssistTest, ToolsWithoutImageReturnInput)
{
  EXPECT_EQ(assist_.Snap(QPoint(3, 4), std::nullopt), QPointF(3, 4));
  const QVector<QPointF> path = assist_.LiveWire(QPoint(1, 2), QPoint(5, 6));
  ASSERT_EQ(path.size(), 2);
  EXPECT_EQ(path[0], QPoint(1, 2));
  EXPECT_EQ(path[1], QPoint(5, 6));
  const std::vector<segcore::Point2D> polygon{{1, 1}, {5, 1}, {5, 5}};
  const auto fitted = assist_.FitPolygon(polygon, true);
  ASSERT_EQ(fitted.size(), polygon.size());
  EXPECT_EQ(fitted[1].x, 5);
}

TEST_F(EdgeAssistIsothermTest, SnapMovesToTemperatureStep)
{
  settings_.snap_radius = 4.0;
  assist_.SetSettings(settings_);
  const QPointF snapped = assist_.Snap(QPoint(kBoundaryX - 3, 15), std::nullopt);
  EXPECT_LE(std::abs(snapped.x() - kBoundaryX), 1);
  // Found edges lie on pixel centres (pixel-edge convention): row 15 is at y = 15.5
  EXPECT_EQ(snapped.y(), 15.5);

  const QPointF along_normal = assist_.Snap(QPoint(kBoundaryX + 3, 15), QPointF(1.0, 0.0));
  EXPECT_LE(std::abs(along_normal.x() - kBoundaryX), 1);
}

TEST_F(EdgeAssistIsothermTest, LiveWireFollowsTemperatureStep)
{
  const QPoint a(kBoundaryX, 3);
  const QPoint b(kBoundaryX, kHeight - 4);
  const QVector<QPointF> path = assist_.LiveWire(a, b);
  ASSERT_GE(path.size(), 2);
  EXPECT_EQ(path.front(), a);
  EXPECT_EQ(path.back(), b);
  for (const QPointF& p : path)
    EXPECT_LE(std::abs(p.x() - kBoundaryX), 1);
}

TEST_F(EdgeAssistIsothermTest, FitPolygonMovesEdgeToStep)
{
  // Rectangle whose left side lies 3 px left of the step; the other sides lie on flat regions.
  const std::vector<segcore::Point2D> polygon{
      {kBoundaryX - 3, 5}, {kBoundaryX + 10, 5}, {kBoundaryX + 10, 25}, {kBoundaryX - 3, 25}};
  const auto fitted = assist_.FitPolygon(polygon, true);
  ASSERT_GE(fitted.size(), 3u);
  bool on_step = false;
  for (const auto& p : fitted)
    if (std::abs(p.x - kBoundaryX) <= 1)
      on_step = true;
  EXPECT_TRUE(on_step);
}

}  // namespace

namespace
{

// 40 x 30 values: 100.5 left of kBoundaryX, 300.25 from it on, one NoData pixel at (3, 4).
std::shared_ptr<PixelValues> StepValues()
{
  auto values = std::make_shared<PixelValues>();
  values->width = kWidth;
  values->height = kHeight;
  values->unit = "mm";
  values->isoline_step = 50.0;
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      values->values.push_back(x < kBoundaryX ? 100.5f : 300.25f);
  values->values[static_cast<size_t>(4) * kWidth + 3] = std::numeric_limits<float>::quiet_NaN();
  return values;
}

}  // namespace

// The 8-bit image and a temperature file next to it say something else: only the values count.
TEST(EdgeAssistPixelValuesTest, ValuesAreTheOnlySource)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(WriteTemperature(dir.filePath("a.txt"), kWidth, kHeight, PositionTemperature));
  EdgeAssist assist;
  EdgeAssistSettings settings;
  settings.scale_with_image = false;  // the image is small: keep the snap radius of 4 px
  assist.SetSettings(settings);
  assist.SetImage(MakeGray(kWidth, kHeight, PositionGray), dir.filePath("a.tif"), std::nullopt,
                  StepValues());
  ASSERT_NE(assist.ImagePixelValues(), nullptr);
  // The value under the cursor needs no edge field
  EXPECT_EQ(assist.TemperatureAt(QPointF(0.5, 0.5)), 100.5f);
  EXPECT_EQ(assist.TemperatureAt(QPointF(39.9, 29.9)), 300.25f);
  EXPECT_FALSE(assist.TemperatureAt(QPointF(3.5, 4.5)).has_value());  // NoData
  for (const QPointF& outside :
       {QPointF(-0.1, 5), QPointF(5, -3), QPointF(40, 5), QPointF(5, 1e12)})
    EXPECT_FALSE(assist.TemperatureAt(outside).has_value());

  EXPECT_EQ(assist.Source(), EdgeAssist::TemperatureSource::kFile);
  EXPECT_EQ(assist.TemperatureFilePath(), dir.filePath("a.tif"));
  EXPECT_EQ(assist.FieldSourceDescription(), "pixel values: a.tif");
  ASSERT_NE(assist.FileTemperatures(), nullptr);
  EXPECT_EQ((*assist.FileTemperatures())[1], 100.5f);

  // Snapping finds the step of the values
  ASSERT_TRUE(assist.EnsureField());
  const QPointF snapped = assist.Snap(QPointF(17.5, 15.5), QPointF(1.0, 0.0));
  EXPECT_NEAR(snapped.x(), kBoundaryX, 1.0);

  // The next image has no values
  assist.SetImage(MakeGray(kWidth, kHeight, PositionGray), dir.filePath("b.png"));
  EXPECT_EQ(assist.ImagePixelValues(), nullptr);
}

TEST(EdgeAssistPixelValuesTest, IsolinesUseTheStepOfTheValues)
{
  EdgeAssist assist;
  EdgeAssistSettings settings;
  settings.isotherm_step = 0.5;
  assist.SetSettings(settings);
  const QImage image = MakeGray(kWidth, kHeight, PositionGray);
  assist.SetImage(image, "/p/a.tif", std::nullopt, StepValues());
  EXPECT_EQ(assist.IsolineStep(), 50.0);
  EXPECT_FALSE(assist.IsothermOverlay(1.0f).isNull());
  EXPECT_TRUE(assist.TakeIsothermWarning().isEmpty());

  auto fine = StepValues();
  fine->isoline_step = 0.0001;  // far too many levels per cell
  assist.SetImage(image, "/p/a.tif", std::nullopt, fine);
  assist.IsothermOverlay(1.0f);
  EXPECT_TRUE(assist.TakeIsothermWarning().contains("isoline step"));
  assist.SetImage(image, "/p/a.png");
  EXPECT_EQ(assist.IsolineStep(), 0.5);
}

TEST(EdgeAssistPixelValuesTest, StatisticsLeaveNoDataOutAndNameTheUnit)
{
  EdgeAssist assist;
  assist.SetImage(MakeGray(kWidth, kHeight, PositionGray), "/p/a.tif", std::nullopt, StepValues());
  segcore::Segment segment;
  segment.id = 7;
  segment.points = {{2, 3}, {6, 3}, {6, 7}, {2, 7}};
  const auto rows = assist.PolygonStats({segment});
  ASSERT_TRUE(rows.has_value());
  ASSERT_EQ(rows->size(), 1u);
  EXPECT_EQ(rows->front().stats.covered_pixels, 16);
  EXPECT_EQ(rows->front().stats.inside.count, 15);
  EXPECT_EQ(rows->front().stats.inside.min, 100.5f);
  EXPECT_EQ(rows->front().stats.inside.max, 100.5f);
  const QString csv = assist.StatsCsv(*rows);
  EXPECT_TRUE(csv.contains("value_mean")) << csv.toStdString();
  EXPECT_FALSE(csv.contains("t_mean"));
  EXPECT_TRUE(csv.trimmed().endsWith(",mm"));
  EXPECT_EQ(EdgeAssist::ManualStatsCsvPath("/p/labels/a.txt", true), "/p/labels/a.value_stats.csv");
}

TEST(EdgeAssistPixelValuesTest, ValuesOfAnotherSizeAreIgnored)
{
  EdgeAssist assist;
  assist.SetImage(MakeGray(10, 10, PositionGray), "/p/a.tif", std::nullopt, StepValues());
  EXPECT_EQ(assist.ImagePixelValues(), nullptr);
  EXPECT_EQ(assist.Source(), EdgeAssist::TemperatureSource::kGreyLevels);
}
