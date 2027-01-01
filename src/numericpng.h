#ifndef NUMERICPNG_H
#define NUMERICPNG_H

#include <QString>

#include <vector>

#include "numerictiff.h"

// Greyscale PNG files with 16 bits per pixel whose pixels are measurements (thermal and depth
// datasets). They share the header type and the size limit with numeric TIFF files.
//
// Files are not trusted: every length is checked against the bytes that are there.
namespace numericpng
{

// True for the suffix png, ignoring case.
bool HasPngSuffix(const QString& file);

// Reads the first 26 bytes only. kNumeric for one channel of 16 bits, kUnsupported when such a
// file is too large, kOther for every other file (8-bit, palette, RGB, with an alpha channel).
numerictiff::Header ReadHeader(const QString& path);

// The stored values, row by row. Empty with `error` set when the pixels cannot be decoded.
// `header` is the kNumeric result of ReadHeader(path); its `nodata` receives the value the file
// declares transparent (tRNS chunk), which marks pixels without data in files written by GDAL.
std::vector<float> ReadValues(const QString& path, numerictiff::Header* header, QString* error);

}  // namespace numericpng

#endif  // NUMERICPNG_H
