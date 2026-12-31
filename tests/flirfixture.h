#ifndef FLIRFIXTURE_H
#define FLIRFIXTURE_H

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QtEndian>

#include <vector>

// Writes JPEG files with the sensor data of a FLIR camera for the tests.
namespace flirfixture
{

struct Options
{
  int width = 4;
  int height = 3;
  bool png = false;
  bool swap_png = true;           // bytes of a pixel exchanged, as most cameras write them
  bool big_endian = false;        // the records
  bool big_endian_header = true;  // the FFF directory
  int part_size = 65000;          // of the FFF record in each APP1 segment
  int skip_part = -1;             // leaves out one segment
  float emissivity = 0.95f;
  float distance = 1.0f;
  float r1 = 21106.77f;
};

template <typename T>
void Put(QByteArray* bytes, int offset, T value, bool big_endian)
{
  char* at = bytes->data() + offset;
  big_endian ? qToBigEndian(value, at) : qToLittleEndian(value, at);
}

inline QByteArray CameraRecord(const Options& o)
{
  QByteArray record(0x400, '\0');
  const auto real = [&](int offset, float value) { Put(&record, offset, value, o.big_endian); };
  Put<quint16>(&record, 0, 2, o.big_endian);
  real(0x20, o.emissivity);
  real(0x24, o.distance);
  real(0x28, 293.15f);  // reflected
  real(0x2c, 293.15f);  // air
  real(0x30, 293.15f);  // window
  real(0x34, 1.0f);     // window transmission
  real(0x3c, 0.5f);     // humidity
  real(0x58, o.r1);
  real(0x5c, 1501.0f);  // B
  real(0x60, 1.0f);     // F
  real(0x70, 0.006569f);
  real(0x74, 0.01262f);
  real(0x78, -0.002276f);
  real(0x7c, -0.00667f);
  real(0x80, 1.9f);
  Put<qint32>(&record, 0x308, -7340, o.big_endian);
  real(0x30c, 0.012545258f);  // R2
  return record;
}

inline QByteArray RawRecord(const Options& o, const std::vector<quint16>& counts)
{
  QByteArray record(32, '\0');
  Put<quint16>(&record, 0, 2, o.big_endian);
  Put<quint16>(&record, 2, static_cast<quint16>(o.width), o.big_endian);
  Put<quint16>(&record, 4, static_cast<quint16>(o.height), o.big_endian);
  if (!o.png)
  {
    QByteArray pixels(static_cast<qsizetype>(counts.size()) * 2, '\0');
    for (size_t i = 0; i < counts.size(); ++i)
      Put(&pixels, static_cast<int>(i) * 2, counts[i], o.big_endian);
    return record + pixels;
  }
  QImage image(o.width, o.height, QImage::Format_Grayscale16);
  for (int y = 0; y < o.height; ++y)
  {
    auto* line = reinterpret_cast<quint16*>(image.scanLine(y));
    for (int x = 0; x < o.width; ++x)
    {
      const quint16 count = counts[static_cast<size_t>(y) * o.width + x];
      line[x] = o.swap_png ? qbswap(count) : count;
    }
  }
  QBuffer png;
  png.open(QIODevice::WriteOnly);
  image.save(&png, "PNG");
  return record + png.data();
}

// The FFF record: header, directory with two entries, camera data, raw data.
inline QByteArray Fff(const Options& o, const std::vector<quint16>& counts)
{
  const bool big = o.big_endian_header;
  const QByteArray camera = CameraRecord(o);
  const QByteArray raw = RawRecord(o, counts);
  QByteArray fff(0x40 + 2 * 32, '\0');
  fff.replace(0, 3, "FFF");
  Put<quint32>(&fff, 0x14, 100, big);
  Put<quint32>(&fff, 0x18, 0x40, big);
  Put<quint32>(&fff, 0x1c, 2, big);
  const auto entry = [&](int at, quint16 type, qsizetype offset, qsizetype length)
  {
    Put<quint16>(&fff, at, type, big);
    Put<quint32>(&fff, at + 12, static_cast<quint32>(offset), big);
    Put<quint32>(&fff, at + 16, static_cast<quint32>(length), big);
  };
  entry(0x40, 32, fff.size(), camera.size());
  entry(0x60, 1, fff.size() + camera.size(), raw.size());
  return fff + camera + raw;
}

// An ordinary JPEG picture, twice as large as the sensor.
inline QByteArray Picture(const Options& o)
{
  QImage image(o.width * 2, o.height * 2, QImage::Format_RGB32);
  image.fill(Qt::magenta);
  QBuffer jpeg;
  jpeg.open(QIODevice::WriteOnly);
  image.save(&jpeg, "JPG");
  return jpeg.data();
}

// The picture with `fff` in APP1 segments after the start marker.
inline QByteArray Embed(const Options& o, const QByteArray& fff)
{
  const auto parts = static_cast<int>((fff.size() + o.part_size - 1) / o.part_size);
  QByteArray segments;
  for (int i = 0; i < parts; ++i)
  {
    if (i == o.skip_part)
      continue;
    const QByteArray part = fff.mid(static_cast<qsizetype>(i) * o.part_size, o.part_size);
    QByteArray head("\xff\xe1\0\0FLIR\0\1\0\0", 12);
    Put<quint16>(&head, 2, static_cast<quint16>(part.size() + 10), true);
    head[10] = static_cast<char>(i);
    head[11] = static_cast<char>(parts - 1);
    segments += head + part;
  }
  return Picture(o).insert(2, segments);
}

inline QByteArray Jpeg(const Options& o, const std::vector<quint16>& counts)
{
  return Embed(o, Fff(o, counts));
}

}  // namespace flirfixture

#endif  // FLIRFIXTURE_H
