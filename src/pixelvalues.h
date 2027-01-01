#ifndef PIXELVALUES_H
#define PIXELVALUES_H

#include <QString>

#include <cstddef>
#include <vector>

// The numbers behind an image rendered from a numeric TIFF, a 16-bit PNG, a NumPy array or a FLIR
// JPEG (rawdata.h). Edge assist, statistics and the cursor readout use them instead of the 8-bit
// image on the screen.
struct PixelValues
{
  int width = 0;
  int height = 0;
  std::vector<float> values;  // row-major, scale and offset applied; NaN = NoData
  QString unit;               // free text, may be empty
  double isoline_step = 1.0;  // distance between isolines, in `unit`

  bool Contains(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
  float At(int x, int y) const { return values[static_cast<size_t>(y) * width + x]; }

  // Text of a value: up to 7 significant digits, which is what a float holds.
  static QString Number(double value) { return QString::number(value, 'g', 7); }
  // " K", or nothing without a unit; to append to a number.
  QString UnitSuffix() const { return unit.isEmpty() ? QString() : " " + unit; }
};

#endif  // PIXELVALUES_H
