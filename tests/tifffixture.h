#ifndef TIFFFIXTURE_H
#define TIFFFIXTURE_H

#include <QByteArray>

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <vector>

// Writes small TIFF files for the tests, with full control over the tags. QImageWriter cannot
// write int16, float32 grey, NoData tags or damaged files.
namespace tifffixture
{

struct Options
{
  int width = 4;
  int height = 3;
  int bits = 16;
  int samples = 1;
  int format = 1;       // 1 unsigned, 2 signed, 3 floating point, 4 undefined
  int photometric = 1;  // 0 MinIsWhite, 1 MinIsBlack, 2 RGB
  int extra_sample = -1;
  int compression = 1;  // 1 none, 8 Deflate; other codes are only written into the tag
  int tile = 0;         // tile side in pixels, a multiple of 16; 0 = one strip
  QByteArray nodata;    // text of the GDAL_NODATA tag
  bool big_endian = false;
  bool big_tiff = false;
};

class Writer
{
 public:
  explicit Writer(const Options& options) : options_(options) {}

  // `pixels`: samples in the byte order of this machine, row by row.
  QByteArray File(const QByteArray& pixels)
  {
    const int sample_bytes = options_.bits / 8;
    const int pixel_bytes = sample_bytes * options_.samples;
    const int row_bytes = options_.width * pixel_bytes;
    std::vector<QByteArray> blocks;
    if (options_.tile == 0)
      blocks.push_back(pixels);
    for (int y0 = 0; options_.tile > 0 && y0 < options_.height; y0 += options_.tile)
    {
      for (int x0 = 0; x0 < options_.width; x0 += options_.tile)
      {
        QByteArray tile(static_cast<qsizetype>(options_.tile) * options_.tile * pixel_bytes, '\0');
        const int columns = std::min(options_.tile, options_.width - x0);
        for (int y = 0; y < std::min(options_.tile, options_.height - y0); ++y)
          std::memcpy(tile.data() + static_cast<qsizetype>(y) * options_.tile * pixel_bytes,
                      pixels.constData() + static_cast<qsizetype>(y0 + y) * row_bytes +
                          static_cast<qsizetype>(x0) * pixel_bytes,
                      static_cast<size_t>(columns) * pixel_bytes);
        blocks.push_back(tile);
      }
    }

    QByteArray out(options_.big_endian ? "MM" : "II");
    if (options_.big_tiff)
      out += Number(43, 2) + Number(8, 2) + Number(0, 2);
    else
      out += Number(42, 2);
    const int offset_size = options_.big_tiff ? 8 : 4;
    const qsizetype directory_field = out.size();
    out += Number(0, offset_size);

    QByteArray offsets;
    QByteArray sizes;
    for (QByteArray block : blocks)
    {
      if (options_.big_endian)
      {
        for (qsizetype i = 0; i + sample_bytes <= block.size(); i += sample_bytes)
          std::reverse(block.begin() + i, block.begin() + i + sample_bytes);
      }
      if (options_.compression == 8)
        block = qCompress(block).mid(4);  // without the length Qt puts in front
      offsets += Number(static_cast<quint64>(out.size()), 4);
      sizes += Number(static_cast<quint64>(block.size()), 4);
      out += block;
      if (out.size() % 2 != 0)
        out += '\0';
    }

    const auto shorts = [this](int value, int count)
    {
      QByteArray bytes;
      for (int i = 0; i < count; ++i)
        bytes += Number(static_cast<quint64>(value), 2);
      return bytes;
    };
    AddTag(256, 4, Number(static_cast<quint64>(options_.width), 4));
    AddTag(257, 4, Number(static_cast<quint64>(options_.height), 4));
    AddTag(258, 3, shorts(options_.bits, options_.samples));
    AddTag(259, 3, shorts(options_.compression, 1));
    AddTag(262, 3, shorts(options_.photometric, 1));
    if (options_.tile == 0)
      AddTag(273, 4, offsets);
    AddTag(277, 3, shorts(options_.samples, 1));
    if (options_.tile == 0)
    {
      AddTag(278, 4, Number(static_cast<quint64>(options_.height), 4));
      AddTag(279, 4, sizes);
    }
    else
    {
      AddTag(322, 4, Number(static_cast<quint64>(options_.tile), 4));
      AddTag(323, 4, Number(static_cast<quint64>(options_.tile), 4));
      AddTag(324, 4, offsets);
      AddTag(325, 4, sizes);
    }
    if (options_.extra_sample >= 0)
      AddTag(338, 3, shorts(options_.extra_sample, 1));
    AddTag(339, 3, shorts(options_.format, options_.samples));
    if (!options_.nodata.isEmpty())
      AddTag(42113, 2, options_.nodata + '\0');

    // Values that do not fit into their entry go in front of the directory
    QByteArray directory = Number(tags_.size(), options_.big_tiff ? 8 : 2);
    for (Tag& tag : tags_)
    {
      static constexpr int kTypeBytes[] = {0, 1, 1, 2, 4};
      directory +=
          Number(static_cast<quint64>(tag.id), 2) + Number(static_cast<quint64>(tag.type), 2) +
          Number(static_cast<quint64>(tag.value.size() / kTypeBytes[tag.type]), offset_size);
      if (tag.value.size() > offset_size)
      {
        directory += Number(static_cast<quint64>(out.size()), offset_size);
        out += tag.value;
        if (out.size() % 2 != 0)
          out += '\0';
      }
      else
      {
        directory += tag.value.leftJustified(offset_size, '\0');
      }
    }
    directory += Number(0, offset_size);
    out.replace(directory_field, offset_size,
                Number(static_cast<quint64>(out.size()), offset_size));
    return out + directory;
  }

 private:
  struct Tag
  {
    int id;
    int type;  // 2 ASCII, 3 SHORT, 4 LONG
    QByteArray value;
  };

  void AddTag(int id, int type, const QByteArray& value) { tags_.push_back({id, type, value}); }

  QByteArray Number(quint64 value, int size) const
  {
    QByteArray bytes;
    for (int i = 0; i < size; ++i)
      bytes += static_cast<char>((value >> (8 * i)) & 0xff);
    if (options_.big_endian)
      std::reverse(bytes.begin(), bytes.end());
    return bytes;
  }

  Options options_;
  std::vector<Tag> tags_;
};

// TIFF file with the given values; T is quint8, quint16, qint16, float or double and decides
// `bits` and `format`.
template <typename T>
QByteArray Tiff(const std::vector<T>& values, Options options)
{
  options.bits = static_cast<int>(sizeof(T)) * 8;
  options.format = std::is_floating_point_v<T> ? 3 : (std::is_signed_v<T> ? 2 : 1);
  return Writer(options).File(QByteArray(reinterpret_cast<const char*>(values.data()),
                                         static_cast<qsizetype>(values.size() * sizeof(T))));
}

template <typename T>
QByteArray Tiff(const std::vector<T>& values, int width, int height,
                const QByteArray& nodata = QByteArray())
{
  Options options;
  options.width = width;
  options.height = height;
  options.nodata = nodata;
  return Tiff(values, options);
}

}  // namespace tifffixture

#endif  // TIFFFIXTURE_H
