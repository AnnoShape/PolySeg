#ifndef NUMERICTIFF_H
#define NUMERICTIFF_H

#include <QSize>
#include <QString>

#include <optional>
#include <vector>

// Single-channel TIFF files whose pixels are measurements: uint16, int16 and float32.
//
// Qt's TIFF plugin returns the samples of these three types unmodified, but it reports neither
// the sample format (int16 looks like uint16) nor the GDAL NoData tag. ReadHeader() reads these
// from the first image directory; the pixels are decoded by the plugin.
namespace numerictiff
{

enum class Kind
{
  kOther,        // not a TIFF file, or an ordinary picture (8-bit, palette, RGB, RGBA, ...)
  kNumeric,      // can be read with ReadValues()
  kUnsupported,  // measurements in a layout that is refused, see Header::problem
};

enum class SampleType
{
  kUInt16,
  kInt16,
  kFloat32,
};

struct Header
{
  Kind kind = Kind::kOther;
  QSize size;
  SampleType type = SampleType::kUInt16;
  std::optional<double> nodata;  // GDAL_NODATA tag (42113), in stored values
  QString problem;               // why the file is refused; only with kUnsupported
  QString description;           // sample layout for messages; empty when it is not a TIFF file
  QString decode_hint;           // likely reason when the plugin cannot decode the pixels
};

// Most pixels of a numeric TIFF. Edge assist keeps several values per pixel, so larger images
// would need gigabytes. A float32 file is also bound by QImageReader::allocationLimit().
constexpr qint64 kMaxPixels = qint64{1} << 25;

// True for the suffixes tif and tiff, ignoring case.
bool HasTiffSuffix(const QString& file);

// Reads the first image directory only, so it is cheap enough for every file of a scan. The
// file is not trusted: nothing is allocated from a size it claims.
Header ReadHeader(const QString& path);

// The stored values, row by row, without NoData handling or scaling. Empty with `error` set
// when the pixels cannot be decoded. `header` is the kNumeric result of ReadHeader(path).
std::vector<float> ReadValues(const QString& path, const Header& header, QString* error);

}  // namespace numerictiff

#endif  // NUMERICTIFF_H
