#include "numericpng.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <algorithm>

#include "pngfixture.h"

namespace
{

using numerictiff::Header;
using numerictiff::Kind;

class NumericPngTest : public ::testing::Test
{
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.isValid()); }

  QString Path() const { return dir_.filePath("a.png"); }

  void Write(const QByteArray& bytes)
  {
    QFile file(Path());
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
  }

  // The values of the file; the header and the error are kept.
  std::vector<float> Read(const QByteArray& bytes)
  {
    Write(bytes);
    header_ = numericpng::ReadHeader(Path());
    EXPECT_EQ(header_.kind, Kind::kNumeric) << header_.problem.toStdString();
    error_.clear();
    return numericpng::ReadValues(Path(), &header_, &error_);
  }

  QTemporaryDir dir_;
  Header header_;
  QString error_;
};

// Values whose two bytes differ, over the whole range.
std::vector<quint16> Ramp(int count)
{
  std::vector<quint16> values;
  for (int i = 0; i < count; ++i)
    values.push_back(static_cast<quint16>((i * 2477 + 258) % 65536));
  values.front() = 0;
  values.back() = 65535;
  return values;
}

std::vector<float> Floats(const std::vector<quint16>& values)
{
  return {values.begin(), values.end()};
}

}  // namespace

TEST_F(NumericPngTest, OnlySingleChannel16BitFilesAreNumeric)
{
  struct Case
  {
    int bits, colour_type;
    Kind kind;
  };
  for (const Case& c :
       {Case{16, 0, Kind::kNumeric}, Case{8, 0, Kind::kOther}, Case{1, 0, Kind::kOther},
        Case{8, 3, Kind::kOther}, Case{16, 2, Kind::kOther}, Case{16, 4, Kind::kOther},
        Case{16, 6, Kind::kOther}, Case{8, 6, Kind::kOther}})
  {
    pngfixture::Options options;
    options.bits = c.bits;
    options.colour_type = c.colour_type;
    Write(pngfixture::Png(QByteArray(48, '\0'), options));
    EXPECT_EQ(numericpng::ReadHeader(Path()).kind, c.kind) << c.bits << "/" << c.colour_type;
  }
  const QByteArray numeric = pngfixture::Grey16(Ramp(6), 3, 2);
  for (const QByteArray& bytes :
       {QByteArray(), QByteArray("x"), numeric.left(25),
        QByteArray(numeric).replace("IHDR", "CgBI"), QByteArray(numeric).replace("PNG", "MNG")})
  {
    Write(bytes);
    EXPECT_EQ(numericpng::ReadHeader(Path()).kind, Kind::kOther);
  }
  EXPECT_EQ(numericpng::ReadHeader(dir_.filePath("missing.png")).kind, Kind::kOther);

  Write(numeric.left(26));  // the header is enough, whatever follows
  EXPECT_EQ(numericpng::ReadHeader(Path()).size, QSize(3, 2));

  EXPECT_TRUE(numericpng::HasPngSuffix("/a/b.PNG"));
  EXPECT_FALSE(numericpng::HasPngSuffix("/a/png.txt"));
}

TEST_F(NumericPngTest, ValuesAreExact)
{
  EXPECT_EQ(Read(pngfixture::Grey16({0x0102, 0x0201, 0, 65535, 255, 256}, 3, 2)),
            (std::vector<float>{258, 513, 0, 65535, 255, 256}))
      << error_.toStdString();
  EXPECT_FALSE(header_.nodata.has_value());

  const std::vector<quint16> ramp = Ramp(13 * 11);
  pngfixture::Options options;
  options.width = 13;
  options.height = 11;
  options.interlaced = true;
  EXPECT_EQ(Read(pngfixture::Png(pngfixture::Samples(ramp), options)), Floats(ramp));
  options.interlaced = false;
  options.part_size = 7;
  EXPECT_EQ(Read(pngfixture::Png(pngfixture::Samples(ramp), options)), Floats(ramp));

  // With the row filters an encoder chooses
  QImage image(13, 11, QImage::Format_Grayscale16);
  for (int y = 0; y < 11; ++y)
    std::copy_n(ramp.begin() + y * 13, 13, reinterpret_cast<quint16*>(image.scanLine(y)));
  ASSERT_TRUE(image.save(Path()));
  QFile saved(Path());
  ASSERT_TRUE(saved.open(QIODevice::ReadOnly));
  EXPECT_EQ(Read(saved.readAll()), Floats(ramp));
}

// Chunks that describe colours must not change the numbers.
TEST_F(NumericPngTest, ColourChunksDoNotChangeValues)
{
  const std::vector<quint16> ramp = Ramp(6);
  const QByteArray gamma = pngfixture::Chunk("gAMA", pngfixture::BigEndian32(100000));
  const QByteArray profile("name\0\0junk", 10);
  const QByteArray transparent = pngfixture::Chunk("tRNS", QByteArray("\x01\x02", 2));
  for (const QByteArray& chunks :
       {gamma, pngfixture::Chunk("sRGB", QByteArray(1, '\0')), pngfixture::Chunk("iCCP", profile),
        pngfixture::Chunk("sBIT", QByteArray(1, '\x0c')),
        pngfixture::Chunk("bKGD", QByteArray(2, '\x01')), transparent, gamma + transparent})
  {
    pngfixture::Options options;
    options.before_pixels = chunks;
    EXPECT_EQ(Read(pngfixture::Png(pngfixture::Samples(ramp), options)), Floats(ramp))
        << chunks.mid(4, 4).toStdString() << error_.toStdString();
    EXPECT_EQ(header_.nodata.has_value(), chunks.endsWith(transparent));
  }
  EXPECT_EQ(header_.nodata, 258.0);
}

TEST_F(NumericPngTest, SizeLimits)
{
  struct Case
  {
    int width, height;
    const char* problem;  // empty = fine
  };
  for (const Case& c : {Case{32767, 1024, ""}, Case{8192, 4096, ""}, Case{8192, 4097, "33554432"},
                        Case{32768, 1, "32767"}, Case{1, -1, "32767"}, Case{0, 5, "no image size"},
                        Case{5, 0, "no image size"}})
  {
    pngfixture::Options options;
    options.width = c.width;
    options.height = c.height;
    Write(pngfixture::Png({}, options).left(33));
    const Header header = numericpng::ReadHeader(Path());
    const QString problem = c.problem;
    EXPECT_EQ(header.kind, problem.isEmpty() ? Kind::kNumeric : Kind::kUnsupported) << c.width;
    EXPECT_TRUE(header.problem.contains(problem)) << header.problem.toStdString();
    EXPECT_EQ(header.problem.isEmpty(), problem.isEmpty());
  }
}

TEST_F(NumericPngTest, DamagedFilesAreReported)
{
  const std::vector<quint16> ramp = Ramp(6);
  const QByteArray png = pngfixture::Grey16(ramp, 3, 2);
  const qsizetype pixels = png.indexOf("IDAT");
  QByteArray wrong_pixel = png;
  wrong_pixel[pixels + 8] = static_cast<char>(wrong_pixel[pixels + 8] ^ 0x55);
  QByteArray huge_chunk = png;
  huge_chunk[pixels - 4] = '\x7f';
  QByteArray cut_text = png.left(33) + pngfixture::Chunk("tEXt", QByteArray(50, 'a'));
  pngfixture::Options options;
  const QByteArray no_rows = pngfixture::Png(pngfixture::Samples({1, 2}), options);
  options.before_pixels = pngfixture::Chunk("IDAT", QByteArray((1 << 20) + 100, '\0'));
  const QByteArray flooded = pngfixture::Png(pngfixture::Samples(ramp), options);
  for (const QByteArray& bytes : {png.left(33), png.left(pixels + 10), wrong_pixel, huge_chunk,
                                  cut_text, cut_text.left(60), no_rows, flooded})
  {
    EXPECT_TRUE(Read(bytes).empty());
    EXPECT_TRUE(error_.contains("damaged")) << error_.toStdString();
  }

  // Only the end marker is missing: every pixel is there
  EXPECT_EQ(Read(png.left(png.size() - 12)), Floats(ramp));

  // Replaced or removed after the header was read
  Write(pngfixture::Grey16(ramp, 2, 3));
  EXPECT_TRUE(numericpng::ReadValues(Path(), &header_, &error_).empty());
  ASSERT_TRUE(QFile::remove(Path()));
  EXPECT_TRUE(numericpng::ReadValues(Path(), &header_, &error_).empty());
  EXPECT_TRUE(error_.startsWith("Cannot open file")) << error_.toStdString();
}
