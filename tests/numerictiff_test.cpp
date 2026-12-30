#include "numerictiff.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QImageReader>
#include <QTemporaryDir>

#include <cmath>
#include <limits>

#include "tifffixture.h"

namespace
{

using numerictiff::Kind;
using numerictiff::SampleType;
using tifffixture::Options;
using tifffixture::Tiff;

class NumericTiffTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    ASSERT_TRUE(QImageReader::supportedImageFormats().contains("tiff"))
        << "the Qt Image Formats module is not installed";
  }

  QString Write(const QByteArray& bytes)
  {
    const QString path = dir_.filePath("a.tif");
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
    return path;
  }

  std::vector<float> Read(const QByteArray& bytes)
  {
    const QString path = Write(bytes);
    header_ = numerictiff::ReadHeader(path);
    EXPECT_EQ(header_.kind, Kind::kNumeric) << header_.problem.toStdString();
    error_.clear();
    return numerictiff::ReadValues(path, header_, &error_);
  }

  // The reason a file is refused without decoding it.
  QString Problem(const QByteArray& bytes)
  {
    header_ = numerictiff::ReadHeader(Write(bytes));
    EXPECT_EQ(header_.kind, Kind::kUnsupported);
    return header_.problem;
  }

  QTemporaryDir dir_;
  numerictiff::Header header_;
  QString error_;
};

const std::vector<quint16> kUnsigned = {0, 1, 255, 256, 32767, 32768, 65534, 65535};
const std::vector<qint16> kSigned = {-32768, -32767, -300, -1, 0, 1, 300, 32767};

}  // namespace

TEST_F(NumericTiffTest, ValuesComeBackUnmodified)
{
  EXPECT_EQ(Read(Tiff(kUnsigned, 4, 2)), std::vector<float>(kUnsigned.begin(), kUnsigned.end()));
  EXPECT_EQ(header_.type, SampleType::kUInt16);
  EXPECT_EQ(header_.size, QSize(4, 2));
  EXPECT_FALSE(header_.nodata.has_value());

  EXPECT_EQ(Read(Tiff(kSigned, 4, 2)), std::vector<float>(kSigned.begin(), kSigned.end()));
  EXPECT_EQ(header_.type, SampleType::kInt16);

  const std::vector<float> reals = {-1e30f, -0.036f, 0.0f, 1e-20f, 0.893f, 54.45f, 3.4e38f, 2.0f};
  EXPECT_EQ(Read(Tiff(reals, 4, 2)), reals);
  EXPECT_EQ(header_.type, SampleType::kFloat32);
}

TEST_F(NumericTiffTest, NonFiniteValuesAreKept)
{
  constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
  constexpr float kInf = std::numeric_limits<float>::infinity();
  const auto values = Read(Tiff(std::vector<float>{kNan, kInf, -kInf, 1.0f}, 2, 2));
  ASSERT_EQ(values.size(), 4u) << error_.toStdString();
  EXPECT_TRUE(std::isnan(values[0]));
  EXPECT_EQ(values[1], kInf);
  EXPECT_EQ(values[2], -kInf);
}

TEST_F(NumericTiffTest, ByteOrderCompressionTilesAndBigTiff)
{
  std::vector<qint16> values(40 * 24);
  for (size_t i = 0; i < values.size(); ++i)
    values[i] = static_cast<qint16>(static_cast<int>(i) * 37 - 17000);
  const std::vector<float> expected(values.begin(), values.end());
  Options options;
  options.width = 40;
  options.height = 24;
  for (const bool big_endian : {false, true})
  {
    for (const bool big_tiff : {false, true})
    {
      for (const int compression : {1, 8})
      {
        for (const int tile : {0, 16})
        {
          options.big_endian = big_endian;
          options.big_tiff = big_tiff;
          options.compression = compression;
          options.tile = tile;
          options.nodata = "-32768";
          EXPECT_EQ(Read(Tiff(values, options)), expected)
              << big_endian << big_tiff << compression << tile << error_.toStdString();
          EXPECT_EQ(header_.nodata, -32768.0);
        }
      }
    }
  }
}

TEST_F(NumericTiffTest, NoDataTag)
{
  const std::vector<float> reals = {1.0f, 2.0f};
  const auto nodata = [&](const QByteArray& text)
  {
    Read(Tiff(reals, 2, 1, text));
    return header_.nodata;
  };
  EXPECT_EQ(nodata("0"), 0.0);
  EXPECT_EQ(nodata("7 "), 7.0);  // short enough for the entry itself
  EXPECT_EQ(nodata("-3.4028234663852886e+38"), -3.4028234663852886e+38);
  ASSERT_TRUE(nodata("nan").has_value());
  EXPECT_TRUE(std::isnan(*nodata("nan")));
  EXPECT_FALSE(nodata("none").has_value());
  EXPECT_FALSE(nodata(QByteArray(1000, '1')).has_value());
}

TEST_F(NumericTiffTest, OrdinaryPicturesAreNotNumeric)
{
  const auto kind = [this](const QByteArray& bytes)
  { return numerictiff::ReadHeader(Write(bytes)).kind; };
  Options options;
  options.width = 2;
  options.height = 1;
  EXPECT_EQ(kind(Tiff(std::vector<quint8>{1, 2}, options)), Kind::kOther);
  options.samples = 2;
  options.extra_sample = 2;  // grey with alpha
  EXPECT_EQ(kind(Tiff(std::vector<quint16>(4), options)), Kind::kOther);
  options.extra_sample = -1;
  for (const int samples : {3, 4})
  {
    options.samples = samples;
    options.photometric = 2;
    EXPECT_EQ(kind(Tiff(std::vector<quint8>(2 * samples), options)), Kind::kOther);
    EXPECT_EQ(kind(Tiff(std::vector<quint16>(2 * samples), options)), Kind::kOther);
    options.photometric = 1;  // GDAL's default for 16-bit RGB; Qt shows it as RGB
    EXPECT_EQ(kind(Tiff(std::vector<quint16>(2 * samples), options)), Kind::kOther);
  }
  EXPECT_EQ(kind("II"), Kind::kOther);
  EXPECT_EQ(kind("\x89PNG and more bytes"), Kind::kOther);
  EXPECT_EQ(kind(QByteArray("II\x2b\x01 not a TIFF", 16)), Kind::kOther);
  EXPECT_EQ(numerictiff::ReadHeader(dir_.filePath("missing.tif")).kind, Kind::kOther);
}

TEST_F(NumericTiffTest, UnsupportedLayoutsAreRefusedWithAReason)
{
  EXPECT_TRUE(Problem(Tiff(std::vector<double>(4), 2, 2)).contains("64-bit floating point"));
  EXPECT_TRUE(Problem(Tiff(std::vector<qint32>(4), 2, 2)).contains("32-bit integer"));
  EXPECT_TRUE(Problem(Tiff(std::vector<quint32>(4), 2, 2)).contains("32-bit unsigned"));

  Options options;
  options.width = 2;
  options.height = 1;
  options.samples = 2;
  EXPECT_TRUE(Problem(Tiff(std::vector<quint16>(4), options)).contains("2 bands"));
  options.samples = 13;
  EXPECT_TRUE(Problem(Tiff(std::vector<quint16>(26), options)).contains("13 bands"));
  options.samples = 1;
  options.photometric = 0;
  EXPECT_TRUE(Problem(Tiff(std::vector<quint16>(2), options)).contains("MinIsWhite"));
  options.photometric = 1;
  options.bits = 32;
  options.format = 5;  // complex int
  EXPECT_TRUE(Problem(tifffixture::Writer(options).File(QByteArray(8, '\0'))).contains("complex"));
}

// The claimed size is checked before anything is allocated or decoded.
TEST_F(NumericTiffTest, SizeLimits)
{
  Options options;
  const auto problem = [&](int width, int height, int bits, int format)
  {
    options.width = width;
    options.height = height;
    options.bits = bits;
    options.format = format;
    return Problem(tifffixture::Writer(options).File(QByteArray(16, '\0')));
  };
  EXPECT_TRUE(problem(0, 5, 16, 1).contains("no image size"));
  EXPECT_TRUE(problem(40000, 2, 16, 1).contains("32767"));
  EXPECT_TRUE(problem(2, 2000000000, 16, 1).contains("32767"));
  EXPECT_TRUE(problem(-1, -1, 16, 2).contains("32767"));  // 4294967295 as unsigned
  EXPECT_TRUE(problem(10980, 10980, 16, 1).contains("33554432 pixels"));
  // 16 bytes per pixel in the plugin: 256 MB hold 4096 x 4096 pixels
  ASSERT_EQ(QImageReader::allocationLimit(), 256);
  EXPECT_TRUE(problem(4097, 4096, 32, 3).contains("16777216 pixels"));
  options.width = 4096;
  EXPECT_EQ(
      numerictiff::ReadHeader(Write(tifffixture::Writer(options).File(QByteArray(16, '\0')))).kind,
      Kind::kNumeric);
}

TEST_F(NumericTiffTest, EveryTruncationIsReported)
{
  std::vector<float> values(20 * 10, 1.5f);
  Options options;
  options.width = 20;
  options.height = 10;
  options.nodata = "-9999";
  for (const bool big_tiff : {false, true})
  {
    options.big_tiff = big_tiff;
    const QByteArray whole = Tiff(values, options);
    // Without the last 4 (8) bytes, the offset of a next directory, the file is still readable
    for (qsizetype size = 4; size < whole.size() - 8; size += 3)
    {
      const QString path = Write(whole.left(size));
      const numerictiff::Header header = numerictiff::ReadHeader(path);
      EXPECT_EQ(header.kind, Kind::kUnsupported) << size;
      EXPECT_FALSE(header.problem.isEmpty()) << size;
    }
  }
}

// The directory is complete, the pixels behind it are not.
TEST_F(NumericTiffTest, PixelsThatCannotBeDecodedGiveAReason)
{
  // Strip offset beyond the end of the file
  QByteArray bytes = Tiff(std::vector<quint16>(12, 5), 4, 3);
  const qsizetype entry = bytes.indexOf(QByteArray("\x11\x01\x04\x00", 4));
  ASSERT_GT(entry, 0);
  bytes.replace(entry + 8, 4, QByteArray("\x00\x00\x10\x00", 4));
  EXPECT_TRUE(Read(bytes).empty());
  EXPECT_TRUE(error_.contains("truncated or damaged")) << error_.toStdString();

  Options options;
  options.compression = 50000;
  EXPECT_TRUE(Read(Tiff(std::vector<quint16>(12, 5), options)).empty());
  EXPECT_TRUE(error_.contains("ZSTD")) << error_.toStdString();
  options.compression = 34887;
  Read(Tiff(std::vector<quint16>(12, 5), options));
  EXPECT_TRUE(error_.contains("LERC")) << error_.toStdString();
  options.compression = 34925;
  Read(Tiff(std::vector<quint16>(12, 5), options));
  EXPECT_TRUE(error_.contains("LZMA")) << error_.toStdString();
  options.compression = 12345;
  Read(Tiff(std::vector<quint16>(12, 5), options));
  EXPECT_TRUE(error_.contains("type 12345")) << error_.toStdString();

  // The Qt plugin does not read tiles that are larger than the whole image
  options.compression = 1;
  options.tile = 32;
  const auto values = Read(Tiff(std::vector<quint16>(12, 5), options));
  if (values.empty())
    EXPECT_TRUE(error_.contains("tiles are larger")) << error_.toStdString();
}

// The file on disk is not the one the header was read from.
TEST_F(NumericTiffTest, ReplacedFileIsNoticed)
{
  Read(Tiff(kUnsigned, 4, 2));
  const numerictiff::Header header = header_;
  const QString path = Write(Tiff(kUnsigned, 2, 4));
  EXPECT_TRUE(numerictiff::ReadValues(path, header, &error_).empty());
  EXPECT_FALSE(error_.isEmpty());
  error_.clear();
  Write(Tiff(std::vector<quint8>(8), 4, 2));
  EXPECT_TRUE(numerictiff::ReadValues(path, header, &error_).empty());
  EXPECT_FALSE(error_.isEmpty());
}

TEST_F(NumericTiffTest, Suffix)
{
  EXPECT_TRUE(numerictiff::HasTiffSuffix("/p/images/a.b.TIF"));
  EXPECT_TRUE(numerictiff::HasTiffSuffix("a.tiff"));
  EXPECT_FALSE(numerictiff::HasTiffSuffix("tiff"));
  EXPECT_FALSE(numerictiff::HasTiffSuffix("a.tif.png"));
}
