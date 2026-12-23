#ifndef POLYSEG_EDGEFIT_TEMPERATURE_FILE_H
#define POLYSEG_EDGEFIT_TEMPERATURE_FILE_H

#include <string>
#include <vector>

namespace edgefit
{

struct TemperatureMatrix
{
  int width = 0;
  int height = 0;
  std::vector<float> values;  // row-major, degrees Celsius
  bool IsValid() const
  {
    return width > 0 && height > 0 && values.size() == static_cast<size_t>(width) * height;
  }
};

// Parses a plain-text temperature matrix (camera TXT / ASC exports).
// Tolerated: free-text header lines (e.g. "[Settings]" blocks), an optional
// "width height" header row, separators space / tab / ';' / ',', decimal comma,
// and a leading row-index column. The largest block of consecutive numeric rows
// is used. If expected_width/height are given (> 0) and the block is a flat list
// of exactly width*height numbers, it is reshaped accordingly.
TemperatureMatrix ParseTemperatureText(const std::string& text, int expected_width = 0,
                                       int expected_height = 0, std::string* error = nullptr);

TemperatureMatrix LoadTemperatureFile(const std::string& path, int expected_width = 0,
                                      int expected_height = 0, std::string* error = nullptr);

// Linear grey -> temperature mapping (inverse of the export mapping
// T in [t_min, t_max] -> [0, 255]).
std::vector<float> GrayToTemperature(const std::vector<unsigned char>& gray, float t_min,
                                     float t_max);

}  // namespace edgefit

#endif  // POLYSEG_EDGEFIT_TEMPERATURE_FILE_H
