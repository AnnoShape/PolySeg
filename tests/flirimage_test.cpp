#include "flirimage.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include <cmath>

#include "flirfixture.h"

namespace
{

using flirfixture::Options;

const std::vector<quint16> kCounts = {16000, 16100, 16200, 16300, 18000, 18100,
                                      18200, 18300, 19034, 19100, 19200, 25000};

class FlirImageTest : public ::testing::Test
{
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.isValid()); }

  QString Write(const QByteArray& bytes, const QString& name = "a.jpg")
  {
    const QString path = dir_.filePath(name);
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
    return path;
  }

  bool IsFlir(const QByteArray& bytes) { return flirimage::ReadFrame(Write(bytes)).has_value(); }

  // The expected numbers come from a separate implementation of the Thermimage formula.
  void ExpectTemperatures(const Options& options)
  {
    const auto frame = flirimage::ReadFrame(Write(flirfixture::Jpeg(options, kCounts)));
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->size, QSize(4, 3));
    EXPECT_EQ(frame->is_png, options.png);
    QString error;
    const std::vector<float> values = flirimage::Temperatures(*frame, &error);
    ASSERT_EQ(values.size(), kCounts.size()) << error.toStdString();
    EXPECT_NEAR(values[0], 10.8735, 0.001);
    EXPECT_NEAR(values[4], 23.2163, 0.001);
    EXPECT_NEAR(values[8], 29.0077, 0.001);
    EXPECT_NEAR(values[11], 57.3653, 0.001);
  }

  QTemporaryDir dir_;
};

}  // namespace

TEST_F(FlirImageTest, RawCountsBecomeTemperatures)
{
  Options options;
  ExpectTemperatures(options);
  options.big_endian = true;
  options.big_endian_header = false;
  ExpectTemperatures(options);
}

TEST_F(FlirImageTest, PngCountsInEitherByteOrder)
{
  Options options;
  options.png = true;
  ExpectTemperatures(options);
  options.swap_png = false;
  ExpectTemperatures(options);
}

TEST_F(FlirImageTest, SensorDataSplitOverSegments)
{
  Options options;
  options.part_size = 100;
  ExpectTemperatures(options);
  options.skip_part = 3;
  EXPECT_FALSE(IsFlir(flirfixture::Jpeg(options, kCounts)));
}

TEST_F(FlirImageTest, ObjectParametersAreUsed)
{
  flirimage::Camera camera;
  camera.emissivity = 0.7;
  camera.distance = 20.0;
  camera.reflected = 298.15;
  camera.atmosphere = 283.15;
  camera.window = 303.15;
  camera.window_transmission = 0.8;
  camera.humidity = 0.5;
  camera.r1 = 21106.77;
  camera.r2 = 0.012545258;
  camera.b = 1501.0;
  camera.f = 1.0;
  camera.o = -7340.0;
  camera.alpha1 = 0.006569;
  camera.alpha2 = 0.01262;
  camera.beta1 = -0.002276;
  camera.beta2 = -0.00667;
  camera.x = 1.9;
  EXPECT_NEAR(flirimage::Temperature(camera, 19034), 30.2489, 0.001);
  EXPECT_TRUE(std::isnan(flirimage::Temperature(camera, 0)));  // colder than the coldest signal
}

TEST_F(FlirImageTest, OtherFilesAreNotFlirImages)
{
  const QByteArray jpeg = flirfixture::Jpeg({}, kCounts);
  EXPECT_FALSE(flirimage::ReadFrame(dir_.filePath("missing.jpg")).has_value());
  EXPECT_FALSE(flirimage::ReadFrame(Write(jpeg, "a.png")).has_value());
  EXPECT_TRUE(flirimage::ReadFrame(Write(jpeg, "a.JPEG")).has_value());
  EXPECT_FALSE(IsFlir(flirfixture::Picture({})));
  EXPECT_FALSE(IsFlir({}));
  EXPECT_FALSE(IsFlir("\xff\xd8\xff\xff\xff"));

  Options options;
  options.r1 = 0.0f;  // no calibration
  EXPECT_FALSE(IsFlir(flirfixture::Jpeg(options, kCounts)));
  options = {};
  options.emissivity = 0.0f;
  EXPECT_FALSE(IsFlir(flirfixture::Jpeg(options, kCounts)));
  options = {};
  options.distance = std::nanf("");
  EXPECT_FALSE(IsFlir(flirfixture::Jpeg(options, kCounts)));
  options = {};
  options.width = 1;
  options.height = 12;
  EXPECT_FALSE(IsFlir(flirfixture::Jpeg(options, kCounts)));
  options.width = 400;  // claims more pixels than there are
  options.height = 300;
  EXPECT_FALSE(IsFlir(flirfixture::Jpeg(options, kCounts)));
}

TEST_F(FlirImageTest, DamagedPngIsReported)
{
  Options options;
  options.png = true;
  QByteArray fff = flirfixture::Fff(options, kCounts);
  const qsizetype data = fff.indexOf("IDAT");
  ASSERT_GT(data, 0);
  fff.replace(data, 12, QByteArray(12, '\0'));
  const auto frame = flirimage::ReadFrame(Write(flirfixture::Embed(options, fff)));
  ASSERT_TRUE(frame.has_value());
  QString error;
  EXPECT_TRUE(flirimage::Temperatures(*frame, &error).empty());
  EXPECT_FALSE(error.isEmpty());
}

// Under the sanitizers this finds reads outside the data.
TEST_F(FlirImageTest, AnyDamageIsHandled)
{
  const Options options;
  const QByteArray fff = flirfixture::Fff(options, kCounts);
  const auto read = [&](const QByteArray& bytes)
  {
    if (const auto frame = flirimage::ReadFrame(Write(bytes)))
    {
      QString error;
      flirimage::Temperatures(*frame, &error);
    }
  };
  for (qsizetype size = 0; size < fff.size(); size += 7)
    read(flirfixture::Embed(options, fff.left(size)));
  for (qsizetype at = 0; at < 0x90; ++at)  // header, directory, start of the camera data
  {
    QByteArray damaged = fff;
    damaged[at] = '\xff';
    read(flirfixture::Embed(options, damaged));
  }
  const QByteArray jpeg = flirfixture::Embed(options, fff);
  for (qsizetype size = 0; size < jpeg.size(); size += 11)
    read(jpeg.left(size));
}
