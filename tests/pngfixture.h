#ifndef PNGFIXTURE_H
#define PNGFIXTURE_H

#include <QByteArray>
#include <QtEndian>

#include <algorithm>
#include <initializer_list>
#include <vector>

// Writes small PNG files for the tests byte by byte. QImageWriter cannot write interlaced or
// damaged files, and its files would only show that Qt reads what Qt writes.
namespace pngfixture
{

struct Options
{
  int width = 3;
  int height = 2;
  int bits = 16;
  int colour_type = 0;  // 0 grey, 2 RGB, 3 palette, 4 grey + alpha, 6 RGBA
  bool interlaced = false;
  QByteArray before_pixels;  // whole chunks
  int part_size = 0;         // of the pixel data in each IDAT chunk; 0 = one chunk
};

inline QByteArray BigEndian32(quint32 value)
{
  QByteArray bytes(4, '\0');
  qToBigEndian(value, bytes.data());
  return bytes;
}

inline QByteArray Chunk(const QByteArray& type, const QByteArray& data)
{
  const QByteArray body = type + data;
  quint32 crc = 0xffffffff;
  for (const char byte : body)
  {
    crc ^= static_cast<quint8>(byte);
    for (int bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xedb88320 : 0);
  }
  return BigEndian32(static_cast<quint32>(data.size())) + body + BigEndian32(~crc);
}

// 16-bit samples as they are stored: the high byte first.
inline QByteArray Samples(const std::vector<quint16>& values)
{
  QByteArray bytes;
  for (const quint16 value : values)
  {
    bytes += static_cast<char>(value >> 8);
    bytes += static_cast<char>(value & 0xff);
  }
  return bytes;
}

// The scanlines of the image, or of the seven passes of an interlaced one, unfiltered.
// Interlacing is for 2 bytes per pixel only.
inline QByteArray Scanlines(const QByteArray& pixels, const Options& o)
{
  QByteArray lines;
  if (!o.interlaced)
  {
    const qsizetype row = pixels.size() / std::max(o.height, 1);
    for (int y = 0; y < o.height; ++y)
      lines += '\0' + pixels.mid(y * row, row);
    return lines;
  }
  struct Pass
  {
    int x, y, dx, dy;
  };
  for (const Pass& pass : std::initializer_list<Pass>{{0, 0, 8, 8},
                                                      {4, 0, 8, 8},
                                                      {0, 4, 4, 8},
                                                      {2, 0, 4, 4},
                                                      {0, 2, 2, 4},
                                                      {1, 0, 2, 2},
                                                      {0, 1, 1, 2}})
  {
    for (int y = pass.y; y < o.height && pass.x < o.width; y += pass.dy)
    {
      lines += '\0';
      for (int x = pass.x; x < o.width; x += pass.dx)
        lines += pixels.mid(2 * (static_cast<qsizetype>(y) * o.width + x), 2);
    }
  }
  return lines;
}

inline QByteArray Png(const QByteArray& pixels, const Options& o)
{
  QByteArray header =
      BigEndian32(static_cast<quint32>(o.width)) + BigEndian32(static_cast<quint32>(o.height));
  for (const int value : {o.bits, o.colour_type, 0, 0, o.interlaced ? 1 : 0})
    header += static_cast<char>(value);
  QByteArray file = QByteArray("\x89PNG\r\n\x1a\n", 8) + Chunk("IHDR", header) + o.before_pixels;
  const QByteArray data = qCompress(Scanlines(pixels, o)).mid(4);  // without the size Qt adds
  const qsizetype part = o.part_size > 0 ? o.part_size : data.size();
  for (qsizetype at = 0; at < data.size(); at += part)
    file += Chunk("IDAT", data.mid(at, part));
  return file + Chunk("IEND", {});
}

inline QByteArray Grey16(const std::vector<quint16>& values, int width, int height)
{
  Options options;
  options.width = width;
  options.height = height;
  return Png(Samples(values), options);
}

}  // namespace pngfixture

#endif  // PNGFIXTURE_H
