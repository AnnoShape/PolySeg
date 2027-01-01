#ifndef NPYFILE_H
#define NPYFILE_H

#include <QSize>
#include <QString>

#include <optional>
#include <vector>

// NumPy arrays (numpy.save, .npy format 1.0, 2.0 and 3.0) whose elements are measurements: one
// two-dimensional array of uint8, uint16, int16, int32, float32 or float64.
//
// The file is not trusted. Its header is the text of a Python dict; it is read by a small parser
// that knows the three keys of the format and nothing else, and it is never evaluated. Object
// arrays hold a pickle, which can run code when it is loaded: they are refused unread.
namespace npyfile
{

enum class SampleType
{
  kUInt8,
  kUInt16,
  kInt16,
  kInt32,
  kFloat32,
  kFloat64,
};

struct Header
{
  QSize size;  // shape (height, width) as width x height
  SampleType type = SampleType::kFloat32;
  bool big_endian = false;
  bool fortran_order = false;  // column by column instead of row by row
  qint64 data_offset = 0;
  QString problem;  // why the file is refused; empty when ReadValues() can read it
};

// Largest width and height, the largest side of a QPixmap. The pixel limit is
// numerictiff::kMaxPixels.
constexpr int kMaxSide = 32767;

// True for the suffix npy, ignoring case.
bool HasNpySuffix(const QString& file);

// Reads the header only, so it is cheap enough for every file of a scan. The array must fill the
// rest of the file exactly; nothing is allocated from a size the file claims.
Header ReadHeader(const QString& path);

// The values row by row as float32. NaN: NaN, infinity, a stored value equal to `nodata`, and a
// float64 number outside the float32 range. Empty with `error` set when the file cannot be read.
// `header` is the result of ReadHeader(path), without a problem.
std::vector<float> ReadValues(const QString& path, const Header& header,
                              const std::optional<double>& nodata, QString* error);

}  // namespace npyfile

#endif  // NPYFILE_H
