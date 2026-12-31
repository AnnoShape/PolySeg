#ifndef FLIRIMAGE_H
#define FLIRIMAGE_H

#include <QByteArray>
#include <QSize>
#include <QString>

#include <optional>
#include <vector>

// JPEG files of FLIR cameras that carry the sensor values next to the picture ("radiometric
// JPEG"). The APP1 segments of such a file hold an FFF record with the raw counts and the
// calibration of the camera, from which the temperatures are computed.
//
// The layout is not published by FLIR; it follows the description of ExifTool, and the formula
// that of the R package Thermimage (raw2temp). Files are not trusted: every offset and size is
// checked against the bytes that are there.
namespace flirimage
{

// Calibration and object parameters stored by the camera. Temperatures in kelvin.
struct Camera
{
  double emissivity = 1.0;
  double distance = 0.0;  // metres
  double reflected = 293.15;
  double atmosphere = 293.15;
  double window = 293.15;
  double window_transmission = 1.0;
  double humidity = 0.0;  // relative, 0..1
  double r1 = 0.0;
  double r2 = 0.0;
  double b = 0.0;
  double f = 0.0;
  double o = 0.0;
  double alpha1 = 0.0;
  double alpha2 = 0.0;
  double beta1 = 0.0;
  double beta2 = 0.0;
  double x = 0.0;
};

struct Frame
{
  QSize size;
  QByteArray raw;  // two bytes per pixel, or a 16-bit grey PNG
  bool is_png = false;
  bool big_endian = false;  // byte order of `raw`; a PNG shows its own, see Temperatures()
  Camera camera;
};

// True for the suffixes jpg and jpeg, ignoring case.
bool HasJpegSuffix(const QString& file);

// The sensor data of a FLIR JPEG; nullopt for every other file and when the data is incomplete
// or its calibration is unusable. Stops at the compressed picture, so an ordinary JPEG costs
// reading its first segments.
std::optional<Frame> ReadFrame(const QString& path);

// Temperature of a raw count in degrees Celsius; NaN when the calibration gives none.
double Temperature(const Camera& camera, double raw);

// Temperatures in degrees Celsius, row by row. Empty with `error` set when the sensor data
// cannot be decoded.
std::vector<float> Temperatures(const Frame& frame, QString* error);

}  // namespace flirimage

#endif  // FLIRIMAGE_H
