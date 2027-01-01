#ifndef POLYSEG_EDGEFIT_TEMPERATURE_FILE_H
#define POLYSEG_EDGEFIT_TEMPERATURE_FILE_H

#include <cstddef>
#include <string>
#include <vector>

namespace edgefit
{

// NODATA rule: a parsed value v is treated as missing when v == kNoDataValue (the ESRI
// ASCII grid default) or v <= kNoDataThreshold (e.g. -3.4028235e+38, the float minimum
// some exporters write). Each missing cell takes the value of the nearest valid cell
// (4-neighbour distance; ties go to the valid cell first in row-major order) and is
// counted in TemperatureMatrix::missing_count; a matrix with no valid value is rejected.
constexpr double kNoDataValue = -9999.0;
constexpr double kNoDataThreshold = -1.0e30;

struct TemperatureMatrix
{
  int width = 0;
  int height = 0;
  std::vector<float> values;  // row-major, degrees Celsius
  size_t missing_count = 0;   // NODATA cells replaced while parsing
  bool IsValid() const
  {
    return width > 0 && height > 0 && values.size() == static_cast<size_t>(width) * height;
  }
};

// Parses a plain-text temperature matrix (camera TXT / ASC exports).
// Tolerated: a UTF-8 byte order mark, free-text header lines (e.g. "[Settings]"
// blocks), an optional "width height" header row (whole numbers up to 1e6), separators
// space / tab / ';' / ',', decimal comma, and a leading row-index column (dropped only
// when it counts 0..H-1 or 1..H and the remaining width equals expected_width).
// Whether ',' is a decimal separator is decided once for the whole file: a '.'
// anywhere makes ',' a separator; otherwise a ';' or tab, or commas that only ever
// appear inside single numbers (e.g. one value per line), make it decimal. Lines that
// are all "<integer>,<integer>" (e.g. "20,21") are ambiguous: when the decimal reading
// fails, the two-column reading is used only if it matches expected_width/height;
// without a matching size the file is rejected with an "ambiguous comma" error (give
// the image size or use ';' / tab). Non-finite values (nan, inf) and values outside
// the float range reject the file. The largest block of consecutive numeric rows is
// used. Rows of equal length keep their own shape (a transposed file is not
// reshaped). If expected_width/height are given (> 0) and the block holds exactly
// width*height numbers as irregular rows, a flat list, or equal rows shorter than
// expected_width (wrapped rows, other than the exact transpose), it is reshaped to
// the expected size. Lines that hold the columns of the image are turned into rows: that is so
// when the header row says "W H", the block has exactly W lines of H values, W != H, and no other
// size is expected.
TemperatureMatrix ParseTemperatureText(const std::string& text, int expected_width = 0,
                                       int expected_height = 0, std::string* error = nullptr);

TemperatureMatrix LoadTemperatureFile(const std::string& path, int expected_width = 0,
                                      int expected_height = 0, std::string* error = nullptr);

// Copies the width x height window whose top-left corner is (x, y) out of m into *out.
// Returns false and leaves *out untouched if the window does not fit inside m.
bool CropTemperature(const TemperatureMatrix& m, int x, int y, int width, int height,
                     std::vector<float>* out);

// Linear grey -> temperature mapping (inverse of the export mapping
// T in [t_min, t_max] -> [0, 255]).
std::vector<float> GrayToTemperature(const std::vector<unsigned char>& gray, float t_min,
                                     float t_max);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_TEMPERATURE_FILE_H
