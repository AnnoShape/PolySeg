#include "numericpng.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QtEndian>

#include <algorithm>
#include <optional>

namespace numericpng
{

namespace
{

// Signature, then the chunk IHDR: length, type, width, height, bit depth, colour type,
// compression, filter, interlacing, checksum.
constexpr char kStart[] = "\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR";
constexpr qsizetype kStartSize = sizeof(kStart) - 1;
constexpr qsizetype kHeaderSize = kStartSize + 10;  // up to the colour type
constexpr qsizetype kFirstChunkEnd = 33;
constexpr char kEnd[] = "\0\0\0\0IEND\xae\x42\x60\x82";
constexpr int kMaxSide = 32767;  // largest side of a QPixmap

quint32 Number(const QByteArray& bytes, qsizetype offset)
{
  return qFromBigEndian<quint32>(bytes.constData() + offset);
}

// The file reduced to the chunks that hold the pixels, so nothing else in it can change them:
// with a tRNS chunk Qt converts to 8 bits. That chunk is returned as `nodata`. Empty when a
// chunk reaches past the end of the file.
QByteArray PixelChunks(QIODevice* device, qint64 max_size, std::optional<double>* nodata)
{
  QByteArray png = device->read(kFirstChunkEnd);
  while (true)
  {
    const QByteArray head = device->read(8);
    if (head.size() < 8 || head.endsWith("IEND"))
      break;
    const qint64 size = qint64{Number(head, 0)} + 4;  // with the checksum
    if (size > device->size() - device->pos())
      return {};
    if (head.endsWith("IDAT"))
    {
      if (png.size() + size > max_size)
        return {};
      png += head;
      png += device->read(size);
    }
    else if (head.endsWith("tRNS") && size == 6)
    {
      const QByteArray value = device->read(size);
      if (value.size() == size)
        *nodata = qFromBigEndian<quint16>(value.constData());
    }
    else if (device->skip(size) != size)
    {
      return {};
    }
  }
  return png + QByteArray(kEnd, sizeof(kEnd) - 1);
}

}  // namespace

bool HasPngSuffix(const QString& file)
{
  return QFileInfo(file).suffix().compare("png", Qt::CaseInsensitive) == 0;
}

numerictiff::Header ReadHeader(const QString& path)
{
  numerictiff::Header header;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return header;
  const QByteArray start = file.read(kHeaderSize);
  constexpr char kGrey16[] = {16, 0};  // bit depth, colour type
  if (start.size() < kHeaderSize || !start.startsWith(QByteArray(kStart, kStartSize)) ||
      !start.endsWith(QByteArray(kGrey16, sizeof(kGrey16))))
    return header;

  const quint32 width = Number(start, kStartSize);
  const quint32 height = Number(start, kStartSize + 4);
  header.kind = numerictiff::Kind::kUnsupported;
  const QString size = QString("The image is %1 x %2 pixels").arg(width).arg(height);
  if (width == 0 || height == 0)
    header.problem = "The PNG file has no image size";
  else if (width > kMaxSide || height > kMaxSide)
    header.problem = size + QString("; the largest supported side is %1").arg(kMaxSide);
  else if (qint64{width} * height > numerictiff::kMaxPixels)
    header.problem =
        size + QString("; 16-bit PNG files may have up to %1 pixels").arg(numerictiff::kMaxPixels);
  else
  {
    header.kind = numerictiff::Kind::kNumeric;
    header.size = QSize(static_cast<int>(width), static_cast<int>(height));
  }
  return header;
}

std::vector<float> ReadValues(const QString& path, numerictiff::Header* header, QString* error)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    *error = "Cannot open file: " + file.errorString();
    return {};
  }
  // Twice the size of the uncompressed pixels is more than any encoder needs
  const qint64 max_size =
      qint64{4} * header->size.width() * header->size.height() + (qint64{1} << 20);
  const QImage image = QImage::fromData(PixelChunks(&file, max_size, &header->nodata), "PNG");
  // Another size means a file replaced in the meantime
  if (image.format() != QImage::Format_Grayscale16 || image.size() != header->size)
  {
    *error = "The PNG pixels cannot be decoded: the file is truncated or damaged";
    return {};
  }
  const auto width = static_cast<size_t>(image.width());
  std::vector<float> values(width * static_cast<size_t>(image.height()));
  auto out = values.begin();
  for (int y = 0; y < image.height(); ++y)
  {
    const auto* row = reinterpret_cast<const quint16*>(image.constScanLine(y));
    out = std::copy(row, row + width, out);
  }
  return values;
}

}  // namespace numericpng
