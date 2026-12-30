#include "numerictiff.h"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>

#include <algorithm>

namespace numerictiff
{

namespace
{

// TIFF tags read here (TIFF 6.0; GDAL_NODATA is registered by GDAL).
enum Tag : quint16
{
  kImageWidth = 256,
  kImageLength = 257,
  kBitsPerSample = 258,
  kCompression = 259,
  kPhotometric = 262,
  kSamplesPerPixel = 277,
  kTileWidth = 322,
  kTileLength = 323,
  kExtraSamples = 338,
  kSampleFormat = 339,
  kGdalNoData = 42113,
};

constexpr quint64 kMinIsWhite = 0;
constexpr quint64 kMinIsBlack = 1;
constexpr quint64 kFormatUInt = 1;
constexpr quint64 kFormatInt = 2;
constexpr quint64 kFormatFloat = 3;
constexpr quint64 kFormatVoid = 4;  // "undefined": read as unsigned integers, like libtiff

constexpr quint64 kMaxEntries = 65535;   // classic TIFF cannot have more
constexpr quint64 kMaxNoDataText = 128;  // GDAL writes a number of about 25 characters
constexpr int kMaxSide = 32767;          // largest side of a QPixmap
constexpr int kFloatPixelBytes = 16;     // the plugin decodes float32 into RGBX32FPx4

// The tags of the first image directory. Values are the first element of a tag.
struct Tags
{
  quint64 width = 0;
  quint64 height = 0;
  quint64 bits = 1;
  quint64 compression = 1;
  quint64 photometric = kMinIsBlack;
  quint64 samples = 1;
  quint64 tile_width = 0;
  quint64 tile_height = 0;
  std::optional<quint64> extra_sample;
  quint64 format = kFormatUInt;
  std::optional<double> nodata;
};

enum class DirectoryStatus
{
  kNotTiff,
  kDamaged,
  kOk,
};

class DirectoryReader
{
 public:
  explicit DirectoryReader(QIODevice* device) : device_(device) {}

  DirectoryStatus Read(Tags* tags)
  {
    const QByteArray start = device_->read(16);
    if (start.startsWith("MM"))
      big_endian_ = true;
    else if (!start.startsWith("II"))
      return DirectoryStatus::kNotTiff;
    if (start.size() < 4)
      return DirectoryStatus::kNotTiff;
    const quint64 magic = Number(start, 2, 2);
    if (magic != 42 && magic != 43)
      return DirectoryStatus::kNotTiff;
    big_tiff_ = magic == 43;
    if (start.size() < (big_tiff_ ? 16 : 8))
      return DirectoryStatus::kDamaged;

    const quint64 directory = big_tiff_ ? Number(start, 8, 8) : Number(start, 4, 4);
    const int count_size = big_tiff_ ? 8 : 2;
    const QByteArray count_bytes = ReadAt(directory, static_cast<quint64>(count_size));
    if (count_bytes.isEmpty())
      return DirectoryStatus::kDamaged;
    const quint64 count = Number(count_bytes, 0, count_size);
    const int entry_size = big_tiff_ ? 20 : 12;
    if (count == 0 || count > kMaxEntries)
      return DirectoryStatus::kDamaged;
    const QByteArray entries = ReadAt(directory + static_cast<quint64>(count_size),
                                      count * static_cast<quint64>(entry_size));
    if (entries.isEmpty())
      return DirectoryStatus::kDamaged;
    for (int i = 0; i < static_cast<int>(count); ++i)
      ReadEntry(entries.mid(i * entry_size, entry_size), tags);
    return DirectoryStatus::kOk;
  }

 private:
  // Unsigned number of `size` (1, 2, 4 or 8) bytes in the byte order of the file.
  quint64 Number(const QByteArray& bytes, int offset, int size) const
  {
    quint64 number = 0;
    for (int i = 0; i < size; ++i)
    {
      const int at = big_endian_ ? offset + i : offset + size - 1 - i;
      number = (number << 8) | static_cast<quint8>(bytes[at]);
    }
    return number;
  }

  // Exactly `size` bytes at `offset`; empty when the file does not have them.
  QByteArray ReadAt(quint64 offset, quint64 size)
  {
    const auto file_size = static_cast<quint64>(device_->size());
    if (offset > file_size || size > file_size - offset ||
        !device_->seek(static_cast<qint64>(offset)))
      return {};
    const QByteArray bytes = device_->read(static_cast<qint64>(size));
    return bytes.size() == static_cast<qsizetype>(size) ? bytes : QByteArray();
  }

  // The first `size` bytes of the value of an entry that holds `total` bytes: in the entry
  // itself when it fits, otherwise at the offset the entry names.
  QByteArray ValueBytes(const QByteArray& entry, quint64 total, quint64 size)
  {
    const int field = big_tiff_ ? 12 : 8;
    const int field_size = big_tiff_ ? 8 : 4;
    if (total <= static_cast<quint64>(field_size))
      return entry.mid(field, static_cast<qsizetype>(size));
    return ReadAt(Number(entry, field, field_size), size);
  }

  void ReadEntry(const QByteArray& entry, Tags* tags)
  {
    const auto tag = static_cast<quint16>(Number(entry, 0, 2));
    const quint64 type = Number(entry, 2, 2);
    const quint64 count = big_tiff_ ? Number(entry, 4, 8) : Number(entry, 4, 4);
    if (tag == kGdalNoData)
    {
      if (type != 2 || count == 0 || count > kMaxNoDataText)
        return;
      // The text ends at the first NUL
      const QByteArray text(ValueBytes(entry, count, count).constData());
      bool ok = false;
      const double nodata = text.trimmed().toDouble(&ok);
      if (ok)
        tags->nodata = nodata;
      return;
    }
    quint64 size = 0;
    switch (type)
    {
      case 1:  // BYTE
        size = 1;
        break;
      case 3:  // SHORT
        size = 2;
        break;
      case 4:  // LONG
        size = 4;
        break;
      case 16:  // LONG8
        size = 8;
        break;
      default:
        return;
    }
    if (count == 0 || count > kMaxEntries)
      return;
    const QByteArray bytes = ValueBytes(entry, count * size, size);
    if (bytes.isEmpty())
      return;
    const quint64 value = Number(bytes, 0, static_cast<int>(size));
    switch (tag)
    {
      case kImageWidth:
        tags->width = value;
        break;
      case kImageLength:
        tags->height = value;
        break;
      case kBitsPerSample:
        tags->bits = value;
        break;
      case kCompression:
        tags->compression = value;
        break;
      case kPhotometric:
        tags->photometric = value;
        break;
      case kSamplesPerPixel:
        tags->samples = value;
        break;
      case kTileWidth:
        tags->tile_width = value;
        break;
      case kTileLength:
        tags->tile_height = value;
        break;
      case kExtraSamples:
        tags->extra_sample = value;
        break;
      case kSampleFormat:
        tags->format = value;
        break;
      default:
        break;
    }
  }

  QIODevice* device_;
  bool big_endian_ = false;
  bool big_tiff_ = false;
};

QString DescribeLayout(const Tags& tags)
{
  QString type = "integer";
  if (tags.format == kFormatUInt || tags.format == kFormatVoid)
    type = "unsigned integer";
  else if (tags.format == kFormatFloat)
    type = "floating point";
  else if (tags.format != kFormatInt)
    type = "complex";
  return QString("%1 band%2 of %3-bit %4 samples")
      .arg(tags.samples)
      .arg(tags.samples == 1 ? "" : "s")
      .arg(tags.bits)
      .arg(type);
}

// Compressions that the libtiff of the Qt plugin can always decode for 16 and 32-bit samples.
QString UncommonCompression(quint64 compression)
{
  switch (compression)
  {
    case 1:      // none
    case 5:      // LZW
    case 8:      // Deflate
    case 32773:  // PackBits
    case 32946:  // Deflate, old code
      return {};
    case 34887:
      return "LERC";
    case 34925:
      return "LZMA";
    case 50000:
      return "ZSTD";
    default:
      return QString("type %1").arg(compression);
  }
}

QString DecodeHint(const Tags& tags)
{
  const QString compression = UncommonCompression(tags.compression);
  if (!compression.isEmpty())
    return QString(
               "its compression (%1) is not supported; save it uncompressed or with LZW or "
               "Deflate compression")
        .arg(compression);
  if (tags.tile_width > tags.width || tags.tile_height > tags.height)
    return "its tiles are larger than the image; save it in strips or with smaller tiles";
  return "the file is truncated or damaged";
}

// Why the size cannot be shown; empty when it can. No multiplication here can overflow: both
// sides are checked first.
QString SizeProblem(const Tags& tags)
{
  if (tags.width == 0 || tags.height == 0)
    return "The TIFF file has no image size";
  const QString size = QString("The image is %1 x %2 pixels").arg(tags.width).arg(tags.height);
  if (tags.width > kMaxSide || tags.height > kMaxSide)
    return size + QString("; the largest supported side is %1").arg(kMaxSide);
  const auto pixels = static_cast<qint64>(tags.width * tags.height);
  if (pixels > kMaxPixels)
    return size + QString("; numeric TIFF files may have up to %1 pixels").arg(kMaxPixels);
  const qint64 limit_mb = QImageReader::allocationLimit();
  if (tags.format == kFormatFloat && limit_mb > 0 && pixels > (limit_mb << 20) / kFloatPixelBytes)
    return size + QString("; float32 TIFF files may have up to %1 pixels")
                      .arg((limit_mb << 20) / kFloatPixelBytes);
  return {};
}

// Decides between an ordinary picture, readable measurements and refused ones.
void Classify(const Tags& tags, Header* header)
{
  const auto refuse = [header](const QString& problem)
  {
    header->kind = Kind::kUnsupported;
    header->problem = problem;
  };
  const bool grey = tags.photometric == kMinIsBlack || tags.photometric == kMinIsWhite;
  if (!grey || tags.bits <= 8)
    return;
  if (tags.samples != 1)
  {
    // 3 or 4 bands are shown as RGB(A) and 2 bands with an alpha channel as grey, as before
    const bool grey_alpha = tags.samples == 2 && tags.bits == 16 && tags.format != kFormatFloat &&
                            (tags.extra_sample == 1 || tags.extra_sample == 2);
    if (!grey_alpha && tags.samples != 3 && tags.samples != 4)
      refuse(QString("The TIFF file has %1; only files with one band can be annotated as numbers")
                 .arg(header->description));
    return;
  }
  if (tags.bits == 16 && (tags.format == kFormatUInt || tags.format == kFormatVoid))
    header->type = SampleType::kUInt16;
  else if (tags.bits == 16 && tags.format == kFormatInt)
    header->type = SampleType::kInt16;
  else if (tags.bits == 32 && tags.format == kFormatFloat)
    header->type = SampleType::kFloat32;
  else
    return refuse(QString("The TIFF file has %1; supported are uint16, int16 and float32")
                      .arg(header->description));
  if (tags.photometric == kMinIsWhite)
    return refuse(
        "The TIFF file stores inverted grey levels (photometric MinIsWhite); save it as "
        "MinIsBlack");
  const QString size_problem = SizeProblem(tags);
  if (!size_problem.isEmpty())
    return refuse(size_problem);
  header->kind = Kind::kNumeric;
}

}  // namespace

bool HasTiffSuffix(const QString& file)
{
  const QString suffix = QFileInfo(file).suffix().toLower();
  return suffix == "tif" || suffix == "tiff";
}

Header ReadHeader(const QString& path)
{
  Header header;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return header;
  Tags tags;
  switch (DirectoryReader(&file).Read(&tags))
  {
    case DirectoryStatus::kNotTiff:
      return header;
    case DirectoryStatus::kDamaged:
      header.kind = Kind::kUnsupported;
      header.problem = "The TIFF header cannot be read: the file is truncated or damaged";
      return header;
    case DirectoryStatus::kOk:
      break;
  }
  header.description = DescribeLayout(tags);
  header.decode_hint = DecodeHint(tags);
  header.nodata = tags.nodata;
  if (tags.width <= kMaxSide && tags.height <= kMaxSide)
    header.size = QSize(static_cast<int>(tags.width), static_cast<int>(tags.height));
  Classify(tags, &header);
  return header;
}

std::vector<float> ReadValues(const QString& path, const Header& header, QString* error)
{
  QImageReader reader(path, "tiff");
  if (!QImageReader::supportedImageFormats().contains("tiff"))
  {
    *error = "Qt has no TIFF plugin on this system (package Qt Image Formats)";
    return {};
  }
  const QImage image = reader.read();
  if (image.isNull())
  {
    *error = "The TIFF pixels cannot be decoded: " + header.decode_hint;
    return {};
  }
  const bool is_float = header.type == SampleType::kFloat32;
  const QImage::Format expected = is_float ? QImage::Format_RGBX32FPx4 : QImage::Format_Grayscale16;
  // Another format would mean converted values, another size a file replaced in the meantime
  if (image.format() != expected || image.size() != header.size)
  {
    *error = "The TIFF pixels were not decoded as numbers";
    return {};
  }
  const int width = image.width();
  std::vector<float> values(static_cast<size_t>(width) * image.height());
  float* out = values.data();
  for (int y = 0; y < image.height(); ++y)
  {
    const uchar* line = image.constScanLine(y);
    if (is_float)
    {
      const auto* row = reinterpret_cast<const float*>(line);
      for (int x = 0; x < width; ++x)
        *out++ = row[4 * x];  // R of RGBX; G and B are equal
    }
    else if (header.type == SampleType::kInt16)
    {
      const auto* row = reinterpret_cast<const qint16*>(line);
      out = std::copy(row, row + width, out);
    }
    else
    {
      const auto* row = reinterpret_cast<const quint16*>(line);
      out = std::copy(row, row + width, out);
    }
  }
  return values;
}

}  // namespace numerictiff
