#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTextStream>

#include <cmath>

#include "edgeassist.h"
#include "importedimagename.h"
#include "skiponwindows.h"

namespace
{

// Writes a width x height matrix with value 10 * y + x to path
void WriteMatrix(const QString& path, int width, int height)
{
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Text));
  QTextStream out(&file);
  for (int y = 0; y < height; ++y)
  {
    for (int x = 0; x < width; ++x) out << (x > 0 ? " " : "") << (10 * y + x);
    out << "\n";
  }
}

QImage GreyImage(int width, int height, uchar value)
{
  QImage image(width, height, QImage::Format_Grayscale8);
  image.fill(value);
  return image;
}

}  // namespace

TEST(ImportedImageNameTest, RoundTripsTheSourceBaseName)
{
  const QString name = ImportedImageFileName("FLIR_0001", 640, 480);
  EXPECT_EQ(name, "metadata_FLIR_0001_640x480.png");
  EXPECT_EQ(ImportedSourceBaseName(name.chopped(4)), "FLIR_0001");
}

TEST(ImportedImageNameTest, RejectsOtherNames)
{
  EXPECT_TRUE(ImportedSourceBaseName("FLIR_0001").isEmpty());
  EXPECT_TRUE(ImportedSourceBaseName("metadata_FLIR_0001").isEmpty());
}

TEST(EdgeAssistLookupTest, ProjectDirectoriesComeBeforeExtraDir)
{
  SKIP_ON_WINDOWS("uses absolute paths without a drive");
  const QStringList c =
      EdgeAssist::TemperatureFileCandidates("/p/images/metadata_cam_4x3.png", "/shared");
  ASSERT_FALSE(c.isEmpty());
  EXPECT_EQ(c.first(), "/p/images/metadata_cam_4x3.txt");
  EXPECT_TRUE(c.contains("/p/images/cam.txt"));
  EXPECT_TRUE(c.contains("/p/thermal/cam.asc"));
  EXPECT_TRUE(c.last().startsWith("/shared/"));
  const qsizetype first_shared = c.indexOf(QRegularExpression("^/shared/.*"));
  for (qsizetype i = first_shared; i < c.size(); ++i) EXPECT_TRUE(c[i].startsWith("/shared/"));
}

TEST(EdgeAssistLookupTest, CropOffsetSelectsMatrixWindow)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  WriteMatrix(dir.filePath("frame.txt"), 6, 5);

  EdgeAssist assist;
  assist.SetImage(GreyImage(3, 2, 0), dir.filePath("frame.png"), QPoint(2, 1));
  ASSERT_TRUE(assist.TemperatureAt(QPoint(0, 0)).has_value());
  EXPECT_TRUE(assist.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist.TemperatureAt(QPoint(0, 0)), 12.0f);
  EXPECT_FLOAT_EQ(*assist.TemperatureAt(QPoint(2, 1)), 24.0f);
  EXPECT_FALSE(assist.TemperatureAt(QPoint(3, 0)).has_value());
}

TEST(EdgeAssistLookupTest, CropOutsideMatrixFallsBackToGrey)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  WriteMatrix(dir.filePath("frame.txt"), 6, 5);

  EdgeAssist assist;
  assist.SetImage(GreyImage(3, 2, 0), dir.filePath("frame.png"), QPoint(4, 1));
  ASSERT_TRUE(assist.TemperatureAt(QPoint(0, 0)).has_value());
  EXPECT_FALSE(assist.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist.TemperatureAt(QPoint(0, 0)),
                  static_cast<float>(assist.Settings().gray_t_min));
}

TEST(EdgeAssistLookupTest, SizeMismatchWithoutCropFallsBackToGrey)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  WriteMatrix(dir.filePath("frame.txt"), 6, 5);

  EdgeAssist assist;
  assist.SetImage(GreyImage(3, 2, 0), dir.filePath("frame.png"));
  ASSERT_TRUE(assist.EnsureField());
  EXPECT_FALSE(assist.UsesTemperatureFile());
}

TEST(EdgeAssistLookupTest, MatchingMatrixIsUsedAsIs)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  WriteMatrix(dir.filePath("frame.txt"), 3, 2);

  EdgeAssist assist;
  assist.SetImage(GreyImage(3, 2, 0), dir.filePath("frame.png"));
  ASSERT_TRUE(assist.TemperatureAt(QPoint(2, 1)).has_value());
  EXPECT_TRUE(assist.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist.TemperatureAt(QPoint(2, 1)), 12.0f);
}

TEST(EdgeAssistSettingsTest, GreyMappingChangeRebuildsFallback)
{
  EdgeAssist assist;
  assist.SetImage(GreyImage(4, 4, 0), QString());
  ASSERT_TRUE(assist.TemperatureAt(QPoint(1, 1)).has_value());

  EdgeAssistSettings s = assist.Settings();
  s.gray_t_min = 20.0;
  s.gray_t_max = 40.0;
  assist.SetSettings(s);
  EXPECT_FLOAT_EQ(*assist.TemperatureAt(QPoint(1, 1)), 20.0f);
}

TEST(EdgeAssistSettingsTest, SigmaChangeRebuildsField)
{
  QImage image = GreyImage(16, 16, 0);
  for (int y = 0; y < 16; ++y)
    for (int x = 8; x < 16; ++x) image.scanLine(y)[x] = 255;

  EdgeAssist assist;
  EdgeAssistSettings s;
  s.scale_with_image = false;
  s.smoothing_sigma = 0.0;
  assist.SetSettings(s);
  assist.SetImage(image, QString());
  ASSERT_TRUE(assist.EnsureField());
  const float sharp = assist.Field().value[8 * 16 + 8];

  s.smoothing_sigma = 3.0;
  assist.SetSettings(s);
  ASSERT_TRUE(assist.EnsureField());
  EXPECT_LT(assist.Field().value[8 * 16 + 8], sharp);
}

TEST(EdgeAssistSettingsTest, ClampedFixesOutOfRangeValues)
{
  EdgeAssistSettings s;
  s.isotherm_step = 0.0;
  s.smoothing_sigma = std::nan("");
  s.gray_t_min = 50.0;
  s.gray_t_max = 10.0;
  s.reference_width = 0;
  s.bold_every = -3;

  const EdgeAssistSettings c = s.Clamped();
  const EdgeAssistSettings d;
  EXPECT_DOUBLE_EQ(c.isotherm_step, 0.05);
  EXPECT_DOUBLE_EQ(c.smoothing_sigma, d.smoothing_sigma);
  EXPECT_DOUBLE_EQ(c.gray_t_min, d.gray_t_min);
  EXPECT_DOUBLE_EQ(c.gray_t_max, d.gray_t_max);
  EXPECT_EQ(c.reference_width, 16);
  EXPECT_EQ(c.bold_every, 1);
}

TEST(EdgeAssistSettingsTest, EffectiveSigmaIsCappedOnLargeImages)
{
  EdgeAssist assist;
  EdgeAssistSettings s;
  s.smoothing_sigma = 10.0;
  s.reference_width = 16;
  assist.SetSettings(s);
  assist.SetImage(GreyImage(4000, 1, 0), QString());
  EXPECT_FLOAT_EQ(assist.SmoothingSigma(), static_cast<float>(EdgeAssist::MAX_EFFECTIVE_SIGMA));
}
